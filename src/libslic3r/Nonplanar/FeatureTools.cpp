#include "FeatureTools.hpp"
#include "ConformalBottom.hpp"
#include "ConformalShells.hpp"
#include "libslic3r/Config.hpp"
#include "libslic3r/BoundingBox.hpp"
#include "libslic3r/ExPolygon.hpp"
#include "libslic3r/ExtrusionEntity.hpp"
#include "libslic3r/ExtrusionEntityCollection.hpp"
#include "libslic3r/Layer.hpp"
#include "libslic3r/Model.hpp"
#include "libslic3r/Print.hpp"
#include "libslic3r/PrintConfig.hpp"
#include "libslic3r/Surface.hpp"
#include "libslic3r/libslic3r.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <set>
#include <utility>
#include <vector>

namespace Slic3r::Nonplanar {

bool has_feature_filaments(const PrintObject &object)
{
    for (size_t r = 0; r < object.num_printing_regions(); ++r) {
        const auto &cfg = object.printing_region(r).config();
        const std::set<int> filaments {cfg.outer_wall_filament_id.value, cfg.inner_wall_filament_id.value,
            cfg.sparse_infill_filament_id.value, cfg.internal_solid_filament_id.value,
            cfg.top_surface_filament_id.value, cfg.bottom_surface_filament_id.value};
        if (filaments.size() > 1) return true;
    }
    return false;
}

bool feature_tools_requested(const PrintObject &object)
{
    const PrintConfig &print = object.print()->config();
    if (print.nonplanar_kinematics.value != RotaryLayout::None || print.single_extruder_multi_material.value ||
        print.nozzle_diameter.size() < 2 || print.spiral_mode.value || print.belt_printer.value ||
        object.num_printing_regions() != 1 || object.model_object()->is_mm_painted() || object.has_support_material())
        return false;
    switch (object.config().nonplanar_mode.value) {
    case NonplanarMode::Auto: case NonplanarMode::Manual: case NonplanarMode::NonplanarTop:
    case NonplanarMode::SmoothMorph: case NonplanarMode::Slant: case NonplanarMode::ConformalLayers: break;
    default: return false;
    }
    return has_feature_filaments(object);
}

}

namespace Slic3r {

void PrintObject::schedule_nonplanar_feature_tools()
{
    if (!m_conformal || !m_nonplanar_feature_base_layers.empty() || !Nonplanar::feature_tools_requested(*this))
        return;
    auto &result = *m_conformal;
    const LayerPtrs original = m_layers;
    std::vector<Layer *> hosts;
    for (const auto &patch : result.patches)
        hosts.push_back(patch.host_layer < original.size() ? original[patch.host_layer] : nullptr);
    for (size_t p = 0; p < result.patches.size(); ++p) {
        auto &patch = result.patches[p];
        if (!hosts[p] || patch.kind == Nonplanar::PatchKind::Chunk || patch.kind == Nonplanar::PatchKind::SupportInterface)
            continue;
        const double old_z = hosts[p]->print_z;
        double previous_z = -std::numeric_limits<double>::infinity();
        size_t pass_index = 0;
        auto schedule = [&](ExtrusionEntityCollection &pass) {
            if (!Nonplanar::pass_prints(pass))
                return;
            double top = -std::numeric_limits<double>::infinity();
            for (const auto *ee : pass.entities) {
                const auto *path = dynamic_cast<const ExtrusionPathConformal *>(ee);
                if (!path)
                    return; // Imported/non-conformal collections retain their original scheduler.
                for (const auto &point : path->polyline.points)
                    top = std::max(top, old_z + unscale<double>(point.z()));
            }
            if (!std::isfinite(top))
                return;
            // Separate logical passes even when their geometric top heights coincide.
            // The path coordinates are rebased below, so these scheduling offsets do
            // not change the model or bead geometry. Native tower planning can join
            // a short scheduling step to the preceding tower layer.
            double z = std::max(top + 0.001, previous_z + 0.001);
            while (std::any_of(m_layers.begin(), m_layers.end(), [z](const Layer *layer) {
                return std::abs(layer->print_z - z) < 0.00075;
            }))
                z += 0.001;
            previous_z = z;
            if (m_nonplanar_feature_base_layers.empty())
                m_nonplanar_feature_base_layers = original;
            const double h = patch.shell_height > 0. ? patch.shell_height : hosts[p]->height;
            Layer *layer = add_layer(int(m_layers.size()), h, z, z - 0.5 * h);
            m_nonplanar_feature_layers.push_back(layer);
            for (size_t r = 0; r < num_printing_regions(); ++r)
                layer->add_region(&printing_region(r));
            LayerRegion *region = layer->get_region(patch.region_id);
            const ExPolygons &footprint = pass_index < patch.shell_internal.size() && !patch.shell_internal[pass_index].empty() ?
                patch.shell_internal[pass_index] : patch.footprint.empty() ? hosts[p]->lslices : patch.footprint;
            region->slices.set(footprint, stInternal);
            const coord_t dz = scaled<coord_t>(old_z - z);
            for (ExtrusionEntity *ee : pass.entities) {
                auto *path = static_cast<ExtrusionPathConformal *>(ee);
                for (auto &point : path->polyline.points)
                    point.z() += dz;
                for (auto &point : path->entry_travel.points)
                    point.z() += dz;
                path->nonplanar_source = true;
                path->z_contoured = true;
                path->source_surface_id = patch.id;
                path->distance_to_top = -1.f;
                auto *island = new ExtrusionEntityCollection;
                island->no_sort = !is_perimeter(path->role());
                island->inset_idx = path->inset_idx;
                island->entities.push_back(path);
                (is_perimeter(path->role()) ? region->perimeters : region->fills).entities.push_back(island);
            }
            pass.entities.clear(); // Ownership moved into ordinary feature collections.
            layer->make_slices();
            layer->lslices_extrudable = layer->lslices;
            for (const auto &slice : layer->lslices)
                layer->lslices_bboxes.push_back(get_extents(slice));
            layer->conformal_covered = true;
        };
        for (auto &pass : patch.shell_paths) {
            schedule(pass);
            ++pass_index;
        }
        schedule(patch.ironing);
    }
    if (m_nonplanar_feature_layers.empty())
        return;
    std::stable_sort(m_layers.begin(), m_layers.end(), [](const Layer *a, const Layer *b) { return a->print_z < b->print_z; });
    const size_t first_id = original.front()->id();
    std::map<Layer *, size_t> index;
    for (size_t i = 0; i < m_layers.size(); ++i) {
        Layer *layer = m_layers[i];
        index[layer] = i;
        layer->set_id(first_id + i);
        layer->lower_layer = i > 0 ? m_layers[i - 1] : nullptr;
        layer->upper_layer = i + 1 < m_layers.size() ? m_layers[i + 1] : nullptr;
        auto remove_empty = [&](std::vector<int> &ids) {
            ids.erase(std::remove_if(ids.begin(), ids.end(), [&](int p) {
                return !Nonplanar::patch_has_extrusions(result.patches[size_t(p)]);
            }), ids.end());
        };
        remove_empty(layer->conformal_patches_before);
        remove_empty(layer->conformal_patches_after);
    }
    for (size_t p = 0; p < result.patches.size(); ++p)
        if (hosts[p])
            result.patches[p].host_layer = index.at(hosts[p]);
    auto reindex = [&](std::vector<ExPolygons> &values) {
        if (values.empty()) return;
        auto previous = std::move(values);
        values.resize(m_layers.size());
        for (size_t i = 0; i < original.size() && i < previous.size(); ++i)
            values[index.at(original[i])] = std::move(previous[i]);
    };
    reindex(result.planar_exclusion);
    reindex(result.bridged);
    reindex(result.self_supported);
    reindex(result.flat_printed);
    reindex(result.shells_refused);
}

void PrintObject::restore_nonplanar_feature_layers()
{
    if (m_nonplanar_feature_base_layers.empty())
        return;
    for (Layer *layer : m_nonplanar_feature_layers)
        delete layer;
    m_nonplanar_feature_layers.clear();
    m_layers = std::move(m_nonplanar_feature_base_layers);
    m_nonplanar_feature_base_layers.clear();
    const size_t first_id = m_layers.front()->id();
    for (size_t i = 0; i < m_layers.size(); ++i) {
        m_layers[i]->set_id(first_id + i);
        m_layers[i]->lower_layer = i > 0 ? m_layers[i - 1] : nullptr;
        m_layers[i]->upper_layer = i + 1 < m_layers.size() ? m_layers[i + 1] : nullptr;
    }
    m_conformal.reset();
}

}
