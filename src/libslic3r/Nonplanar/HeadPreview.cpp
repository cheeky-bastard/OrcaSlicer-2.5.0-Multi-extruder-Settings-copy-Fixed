#include "HeadPreview.hpp"
#include "HeadEnvelope.hpp"
#include "HeadMesh.hpp"
#include "libslic3r/ClipperUtils.hpp"
#include "libslic3r/Point.hpp"
#include "libslic3r/Polygon.hpp"
#include "libslic3r/libslic3r.h"

#include <algorithm>
#include <array>
#include <set>
#include <utility>
#include <vector>

namespace Slic3r::Nonplanar {

std::vector<Vec3f> head_preview_outline(const HeadEnvelope &head)
{
    std::vector<const HeadBox *> boxes;
    std::vector<double> levels;
    for (const HeadBox &box : head.boxes) {
        if (box.mesh || box.infinite_x || box.infinite_y || !box.min.allFinite() || !box.max.allFinite() ||
            (box.max - box.min).minCoeff() <= 0.)
            continue;
        boxes.push_back(&box);
        levels.push_back(box.min.z());
        levels.push_back(box.max.z());
    }
    std::sort(levels.begin(), levels.end());
    levels.erase(std::unique(levels.begin(), levels.end()), levels.end());
    struct Slab { double bottom, top; Polygons contours; };
    std::vector<Slab> slabs;
    for (size_t i = 1; i < levels.size(); ++i) {
        Polygons rectangles;
        for (const HeadBox *box : boxes)
            if (box->min.z() < levels[i] && box->max.z() > levels[i - 1])
                rectangles.emplace_back(Points {
                    Point::new_scale(box->min.x(), box->min.y()), Point::new_scale(box->max.x(), box->min.y()),
                    Point::new_scale(box->max.x(), box->max.y()), Point::new_scale(box->min.x(), box->max.y()) });
        // Draw only the outside of the union, not the edges of every overlapping
        // collision box. Identical adjacent slabs share one uninterrupted side.
        Polygons contours = union_(rectangles);
        if (!slabs.empty() && slabs.back().top == levels[i - 1] && slabs.back().contours == contours)
            slabs.back().top = levels[i];
        else if (!contours.empty())
            slabs.push_back({levels[i - 1], levels[i], std::move(contours)});
    }
    std::set<std::array<float, 6>> segments;
    auto add = [&](Vec3f a, Vec3f b) {
        if (std::array<float, 3>{b.x(), b.y(), b.z()} < std::array<float, 3>{a.x(), a.y(), a.z()})
            std::swap(a, b);
        segments.insert({a.x(), a.y(), a.z(), b.x(), b.y(), b.z()});
    };
    for (const Slab &slab : slabs)
        for (const Polygon &polygon : slab.contours)
            for (size_t i = 0; i < polygon.points.size(); ++i) {
                const Point &p = polygon.points[i], &q = polygon.points[(i + 1) % polygon.points.size()];
                const Vec3f a(unscale<float>(p.x()), unscale<float>(p.y()), float(slab.bottom));
                const Vec3f b(unscale<float>(q.x()), unscale<float>(q.y()), float(slab.bottom));
                const Vec3f c(a.x(), a.y(), float(slab.top)), d(b.x(), b.y(), float(slab.top));
                add(a, b);
                add(c, d);
                add(a, c);
            }
    std::vector<Vec3f> out;
    out.reserve(2 * segments.size());
    for (const auto &s : segments) {
        out.emplace_back(s[0], s[1], s[2]);
        out.emplace_back(s[3], s[4], s[5]);
    }
    for (const HeadBox &box : head.boxes)
        if (box.mesh) {
            auto mesh_lines = head_mesh_outline(box);
            out.insert(out.end(), mesh_lines.begin(), mesh_lines.end());
        }
    return out;
}

}
