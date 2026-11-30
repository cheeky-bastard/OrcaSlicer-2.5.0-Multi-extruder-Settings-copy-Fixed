#include "HeadMesh.hpp"

#include "libslic3r/Exception.hpp"
#include "libslic3r/Geometry.hpp"
#include "libslic3r/I18N.hpp"
#include "libslic3r/TriangleMesh.hpp"

#include <Eigen/Geometry>
#include <boost/filesystem/operations.hpp>
#include <boost/filesystem/path.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace Slic3r::Nonplanar {
namespace {

Matrix3d rotation_matrix(const HeadMesh &mesh)
{
    return (Eigen::AngleAxisd(Geometry::deg2rad(mesh.rotation.z()), Vec3d::UnitZ()) *
            Eigen::AngleAxisd(Geometry::deg2rad(mesh.rotation.y()), Vec3d::UnitY()) *
            Eigen::AngleAxisd(Geometry::deg2rad(mesh.rotation.x()), Vec3d::UnitX())).toRotationMatrix();
}

// Clip in XY while interpolating Z. The minimum of the clipped surface bounds
// every triangle over this cell, including vertical and disconnected surfaces.
std::vector<Vec3d> clip(const std::vector<Vec3d> &polygon, int axis, double edge, bool greater)
{
    std::vector<Vec3d> out;
    if (polygon.empty()) return out;
    Vec3d a = polygon.back();
    bool a_in = greater ? a[axis] >= edge : a[axis] <= edge;
    for (const Vec3d &b : polygon) {
        const bool b_in = greater ? b[axis] >= edge : b[axis] <= edge;
        if (a_in != b_in) {
            const double t = std::clamp((edge - a[axis]) / (b[axis] - a[axis]), 0., 1.);
            out.push_back(a + t * (b - a));
        }
        if (b_in) out.push_back(b);
        a = b; a_in = b_in;
    }
    return out;
}

std::vector<HeadBox> make_cells(const HeadMesh &mesh, const std::vector<Vec3d> &vertices)
{
    const double step = mesh.resolution;
    const double nx_f = std::max(1., std::ceil((mesh.max.x() - mesh.min.x()) / step));
    const double ny_f = std::max(1., std::ceil((mesh.max.y() - mesh.min.y()) / step));
    if (nx_f * ny_f > 262144.)
        throw RuntimeError(_u8L("The clearance grid is too large. Increase the collision cell size or reduce the model scale."));
    const size_t nx = size_t(nx_f), ny = size_t(ny_f);
    const double infinity = std::numeric_limits<double>::infinity();
    std::vector<double> floor(nx * ny, infinity);
    size_t work = 0;
    const auto cell = [step](double p, double origin, size_t count) {
        return std::min(count - 1, size_t(std::max(0., std::floor((p - origin) / step))));
    };
    for (const Vec3i32 &triangle : mesh.geometry->triangles) {
        const Vec3d &a = vertices[size_t(triangle[0])], &b = vertices[size_t(triangle[1])], &c = vertices[size_t(triangle[2])];
        const Vec3d low = a.cwiseMin(b).cwiseMin(c), high = a.cwiseMax(b).cwiseMax(c);
        // Include cells on both sides of a grid boundary, so edge contacts remain conservative.
        const size_t x0 = cell(low.x() - 1e-8, mesh.min.x(), nx), x1 = cell(high.x() + 1e-8, mesh.min.x(), nx);
        const size_t y0 = cell(low.y() - 1e-8, mesh.min.y(), ny), y1 = cell(high.y() + 1e-8, mesh.min.y(), ny);
        work += (x1 - x0 + 1) * (y1 - y0 + 1);
        if (work > 8000000)
            throw RuntimeError(_u8L("The mesh needs too much clearance processing. Increase the collision cell size or simplify the STL."));
        for (size_t y = y0; y <= y1; ++y)
            for (size_t x = x0; x <= x1; ++x) {
                const double left = mesh.min.x() + x * step, bottom = mesh.min.y() + y * step;
                std::vector<Vec3d> polygon{a, b, c};
                polygon = clip(polygon, 0, left, true);
                polygon = clip(polygon, 0, left + step, false);
                polygon = clip(polygon, 1, bottom, true);
                polygon = clip(polygon, 1, bottom + step, false);
                for (const Vec3d &p : polygon)
                    floor[y * nx + x] = std::min(floor[y * nx + x], p.z());
            }
    }
    std::vector<HeadBox> boxes;
    // Merge horizontal runs, then equal runs on successive rows. Filling from the
    // lowest surface to the component top conservatively encloses internal cavities.
    std::map<std::array<size_t, 2>, size_t> previous;
    for (size_t y = 0; y < ny; ++y) {
        std::map<std::array<size_t, 2>, size_t> current;
        for (size_t x = 0; x < nx;) {
            if (!std::isfinite(floor[y * nx + x])) { ++x; continue; }
            const double z = std::floor(floor[y * nx + x] / step) * step;
            const size_t first = x++;
            while (x < nx && std::isfinite(floor[y * nx + x]) && std::floor(floor[y * nx + x] / step) * step == z) ++x;
            const std::array<size_t, 2> key{first, x};
            const auto old = previous.find(key);
            if (old != previous.end() && boxes[old->second].min.z() == z) {
                boxes[old->second].max.y() = std::min(mesh.max.y(), mesh.min.y() + (y + 1) * step);
                current[key] = old->second;
            } else {
                HeadBox box;
                box.min = Vec3d(mesh.min.x() + first * step, mesh.min.y() + y * step, z);
                box.max = Vec3d(std::min(mesh.max.x(), mesh.min.x() + x * step),
                                std::min(mesh.max.y(), mesh.min.y() + (y + 1) * step), mesh.max.z());
                current[key] = boxes.size();
                boxes.push_back(std::move(box));
                if (boxes.size() > 32768)
                    throw RuntimeError(_u8L("The mesh produces too many clearance cells. Increase the collision cell size or simplify the STL."));
            }
        }
        previous = std::move(current);
    }
    if (boxes.empty()) throw RuntimeError(_u8L("The STL has no usable clearance surfaces."));
    return boxes;
}

}

bool operator==(const HeadMesh &a, const HeadMesh &b)
{
    return a.offset == b.offset && a.rotation == b.rotation && a.local_origin == b.local_origin && a.scale == b.scale && a.resolution == b.resolution &&
        (a.geometry == b.geometry || (a.geometry && b.geometry && a.geometry->vertices == b.geometry->vertices &&
                                     a.geometry->triangles == b.geometry->triangles));
}

void update_head_mesh(HeadBox &component, const HeadMesh &settings)
{
    if (!settings.geometry || settings.geometry->vertices.empty() || settings.geometry->triangles.empty() ||
        settings.geometry->triangles.size() > HeadMeshMaxFaces || settings.geometry->vertices.size() > 1000000)
        throw RuntimeError(_u8L("A component mesh must contain triangles and fit within the 500000-triangle limit."));
    if (!settings.offset.allFinite() || !settings.rotation.allFinite() || settings.offset.cwiseAbs().maxCoeff() > 10000. ||
        settings.rotation.cwiseAbs().maxCoeff() > 10000. || !std::isfinite(settings.scale) || settings.scale < 0.0001 || settings.scale > 10000. ||
        !std::isfinite(settings.resolution) || settings.resolution < 0.05 || settings.resolution > 5.)
        throw RuntimeError(_u8L("Use finite offsets and rotations, a positive scale between 0.0001 and 10000, and a collision cell size between 0.05 and 5 mm."));
    if (component.infinite_x || component.infinite_y)
        throw RuntimeError(_u8L("STL components cannot be infinite gantry volumes. Use a box component for a gantry."));
    HeadMesh mesh = settings;
    const HeadMesh *old = component.mesh.get();
    if (!old || old->geometry != mesh.geometry || old->rotation != mesh.rotation || old->scale != mesh.scale || old->local_origin != mesh.local_origin ||
        old->resolution != mesh.resolution || !old->cells) {
        std::vector<Vec3d> vertices;
        vertices.reserve(mesh.geometry->vertices.size());
        mesh.min = Vec3d::Constant(std::numeric_limits<double>::infinity());
        mesh.max = -mesh.min;
        const Matrix3d rotation = rotation_matrix(mesh);
        Vec3d origin = Vec3d::Zero();
        if (mesh.local_origin) {
            Vec3d low = mesh.min, high = mesh.max;
            for (const Vec3f &v : mesh.geometry->vertices) {
                if (!v.allFinite()) throw RuntimeError(_u8L("The STL contains non-finite coordinates."));
                low = low.cwiseMin(v.cast<double>()); high = high.cwiseMax(v.cast<double>());
            }
            origin = Vec3d(0.5 * (low.x() + high.x()), 0.5 * (low.y() + high.y()), low.z());
        }
        for (const Vec3f &v : mesh.geometry->vertices) {
            const Vec3d p = rotation * ((v.cast<double>() - origin) * mesh.scale);
            if (!p.allFinite() || p.cwiseAbs().maxCoeff() > 10000.)
                throw RuntimeError(_u8L("Transformed STL dimensions exceed the 10000 mm limit."));
            vertices.push_back(p);
            mesh.min = mesh.min.cwiseMin(p); mesh.max = mesh.max.cwiseMax(p);
        }
        for (const Vec3i32 &t : mesh.geometry->triangles)
            for (int i = 0; i < 3; ++i)
                if (t[i] < 0 || size_t(t[i]) >= vertices.size())
                    throw RuntimeError(_u8L("The STL contains an invalid triangle vertex index."));
        if ((mesh.max - mesh.min).minCoeff() < 1e-7)
            throw RuntimeError(_u8L("The STL must describe a three-dimensional component."));
        mesh.cells = std::make_shared<const std::vector<HeadBox>>(make_cells(mesh, vertices));
        std::vector<Vec3f> display_vertices;
        display_vertices.reserve(vertices.size());
        for (const Vec3d &v : vertices) display_vertices.push_back(v.cast<float>());
        mesh.vertices = std::make_shared<const std::vector<Vec3f>>(std::move(display_vertices));
        if (old && old->geometry == mesh.geometry && old->rotation == mesh.rotation && old->scale == mesh.scale && old->local_origin == mesh.local_origin && old->outline)
            mesh.outline = old->outline;
        else {
            std::set<std::array<int, 2>> edges;
            for (const Vec3i32 &triangle : mesh.geometry->triangles)
                for (int i = 0; i < 3; ++i) {
                    int a = triangle[i], b = triangle[(i + 1) % 3];
                    if (a > b) std::swap(a, b);
                    edges.insert({a, b});
                }
            const size_t stride = std::max<size_t>(1, (edges.size() + 7999) / 8000);
            std::vector<Vec3f> outline;
            size_t i = 0;
            for (const auto &edge : edges)
                if (i++ % stride == 0)
                    for (int v : edge) outline.push_back(vertices[size_t(v)].cast<float>());
            mesh.outline = std::make_shared<const std::vector<Vec3f>>(std::move(outline));
        }
    } else {
        mesh.cells = old->cells; mesh.vertices = old->vertices; mesh.outline = old->outline; mesh.min = old->min; mesh.max = old->max;
    }
    const Vec3d low = mesh.min + mesh.offset, high = mesh.max + mesh.offset;
    if (low.cwiseAbs().maxCoeff() > 10000. || high.cwiseAbs().maxCoeff() > 10000. || (high - low).maxCoeff() > 10000.)
        throw RuntimeError(_u8L("Positioned STL dimensions exceed the 10000 mm limit."));
    component.min = low; component.max = high;
    component.mesh = std::make_shared<const HeadMesh>(std::move(mesh));
}

HeadBox import_head_stl(const std::string &filename)
{
    if (boost::filesystem::file_size(boost::filesystem::path(filename)) > HeadProfileMaxBytes)
        throw RuntimeError(_u8L("The STL exceeds the 64 MB import limit. Export a simplified component model."));
    TriangleMesh source;
    if (!source.ReadSTLFile(filename.c_str(), false))
        throw RuntimeError(_u8L("Could not read the STL component."));
    auto geometry = std::make_shared<HeadMeshGeometry>();
    geometry->vertices = std::move(source.its.vertices);
    geometry->triangles = std::move(source.its.indices);
    HeadMesh mesh;
    mesh.geometry = std::move(geometry);
    HeadBox component;
    component.name = boost::filesystem::path(filename).stem().string();
    update_head_mesh(component, mesh);
    return component;
}

bool has_head_meshes(const HeadEnvelope &head)
{
    return std::any_of(head.boxes.begin(), head.boxes.end(), [](const HeadBox &box) { return bool(box.mesh); });
}

HeadEnvelope collision_head_envelope(const HeadEnvelope &head, std::vector<size_t> *source_indices)
{
    HeadEnvelope out = head;
    out.boxes.clear();
    if (source_indices) source_indices->clear();
    for (size_t index = 0; index < head.boxes.size(); ++index) {
        const HeadBox &component = head.boxes[index];
        if (!component.mesh) {
            out.boxes.push_back(component);
            if (source_indices) source_indices->push_back(index);
            continue;
        }
        if (!component.mesh->cells) throw RuntimeError(_u8L("The STL component has no prepared clearance geometry."));
        for (const HeadBox &cell : *component.mesh->cells) {
            HeadBox box = component;
            box.mesh.reset();
            box.min = cell.min + component.mesh->offset;
            box.max = cell.max + component.mesh->offset;
            out.boxes.push_back(std::move(box));
            if (source_indices) source_indices->push_back(index);
        }
    }
    return out;
}

std::vector<Vec3f> head_mesh_outline(const HeadBox &component, size_t max_segments)
{
    std::vector<Vec3f> out;
    if (!component.mesh || !component.mesh->geometry || max_segments == 0) return out;
    const HeadMesh &mesh = *component.mesh;
    if (!mesh.outline) return out;
    const size_t count = mesh.outline->size() / 2;
    const size_t stride = std::max<size_t>(1, (count + max_segments - 1) / max_segments);
    for (size_t i = 0; i < count; i += stride)
        for (size_t endpoint = 0; endpoint < 2; ++endpoint)
            out.push_back(((*mesh.outline)[2 * i + endpoint].cast<double>() + mesh.offset).cast<float>());
    return out;
}

}
