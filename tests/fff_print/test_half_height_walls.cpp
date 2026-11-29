#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include "libslic3r/Config.hpp"
#include "libslic3r/ExtrusionEntity.hpp"
#include "libslic3r/ExtrusionEntityCollection.hpp"
#include "libslic3r/Flow.hpp"
#include "libslic3r/GCodeReader.hpp"
#include "libslic3r/Layer.hpp"
#include "libslic3r/Model.hpp"
#include "libslic3r/Print.hpp"
#include "libslic3r/PrintConfig.hpp"
#include "libslic3r/TriangleMesh.hpp"
#include "libslic3r/libslic3r.h"
#include "test_helpers.hpp"

#include <cmath>
#include <cstddef>
#include <set>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

using namespace Slic3r;
using namespace Slic3r::Test;
using Catch::Matchers::WithinAbs;

namespace {
DynamicPrintConfig wall_config(bool enabled = true)
{
    DynamicPrintConfig config = multifilament_config(4);
    config.set_deserialize_strict({
        {"nonplanar_enabled", "0"}, {"half_height_outer_walls", enabled ? "1" : "0"},
        {"enable_mixed_color_sublayer", "0"}, {"layer_height", "0.16"}, {"initial_layer_print_height", "0.16"},
        {"min_layer_height", "0.04"}, {"wall_loops", "3"}, {"wall_generator", "classic"},
        {"outer_wall_line_width", "0.45"}, {"inner_wall_line_width", "0.45"},
        {"sparse_infill_density", "15%"}, {"top_shell_layers", "2"}, {"bottom_shell_layers", "2"},
        {"outer_wall_filament_id", "1"}, {"inner_wall_filament_id", "2"},
        {"sparse_infill_filament_id", "3"}, {"internal_solid_filament_id", "4"},
        {"top_surface_filament_id", "4"}, {"bottom_surface_filament_id", "4"},
        {"use_relative_e_distances", "1"}, {"enable_prime_tower", "0"}, {"skirt_loops", "0"},
        {"enable_arc_fitting", "disabled"}, {"seam_slope_type", "none"}, {"seam_gap", "0%"},
    });
    return config;
}

struct WallPaths {
    std::vector<const ExtrusionPath *> regular;
    std::vector<const ExtrusionPath *> raised;
};
void gather(const ExtrusionEntity &entity, WallPaths &paths)
{
    if (const auto *collection = dynamic_cast<const ExtrusionEntityCollection *>(&entity))
        for (const ExtrusionEntity *child : collection->entities)
            gather(*child, paths);
    else if (const auto *loop = dynamic_cast<const ExtrusionLoop *>(&entity)) {
        for (const ExtrusionPath &p : loop->paths) paths.regular.push_back(&p);
        for (const ExtrusionPath &p : loop->raised) paths.raised.push_back(&p);
    } else if (const auto *multi = dynamic_cast<const ExtrusionMultiPath *>(&entity))
        for (const ExtrusionPath &p : multi->paths) paths.regular.push_back(&p);
    else if (const auto *p = dynamic_cast<const ExtrusionPath *>(&entity))
        paths.regular.push_back(p);
}
WallPaths paths_in(const Layer &layer)
{
    WallPaths paths;
    for (const LayerRegion *region : layer.regions()) {
        gather(region->perimeters, paths);
        gather(region->fills, paths);
    }
    return paths;
}
std::string commands(const std::string &gc)
{
    std::istringstream stream(gc);
    std::string line, result;
    while (std::getline(stream, line))
        if (!line.empty() && (line.front() == 'G' || line.front() == 'T')) {
            line.erase(line.find(';') == std::string::npos ? line.size() : line.find(';'));
            const size_t last = line.find_last_not_of(" \t\r");
            result += line.substr(0, last == std::string::npos ? 0 : last + 1) + '\n';
        }
    return result;
}
}

TEST_CASE("Planar half-height walls retain normal inner walls and feature tools", "[HalfHeightWalls]")
{
    const bool enabled = GENERATE(false, true);
    DynamicPrintConfig config = wall_config(enabled);
    Print print;
    Model model;
    init_print({cube(8)}, print, model, config);
    print.process();
    const PrintObject &object = *print.objects().front();
    REQUIRE(object.sublayer_walls_active() == enabled);
    REQUIRE(object.layers().size() > 4);
    size_t half = 0, raised = 0, inner = 0, infill = 0;
    for (const Layer *layer : object.layers()) {
        const WallPaths paths = paths_in(*layer);
        raised += paths.raised.size();
        for (const ExtrusionPath *p : paths.regular) {
            if (p->role() == erExternalPerimeter && p->height < layer->height - EPSILON) {
                CHECK_THAT(p->height, WithinAbs(0.08, 1e-6));
                ++half;
            } else if (p->role() == erPerimeter) {
                CHECK_THAT(p->height, WithinAbs(layer->height, 1e-6));
                ++inner;
            } else if (p->role() == erInternalInfill || p->role() == erSolidInfill || p->role() == erTopSolidInfill) {
                CHECK_THAT(p->height, WithinAbs(layer->height, 1e-6));
                ++infill;
            }
        }
        for (const ExtrusionPath *p : paths.raised) {
            CHECK(p->role() == erExternalPerimeter);
            CHECK_THAT(p->height, WithinAbs(0.08, 1e-6));
            const double area = p->width * 0.08 - 0.08 * 0.08 * (1. - PI / 4.);
            CHECK_THAT(p->mm3_per_mm, WithinAbs(area, 1e-6));
            CHECK(p->z_contoured);
        }
    }
    CHECK(inner > 0);
    CHECK(infill > 0);
    if (enabled) { CHECK(half > 0); CHECK(raised > 0); }
    else { CHECK(half == 0); CHECK(raised == 0); }
    for (const ExtrusionPath *p : paths_in(*object.layers().front()).regular)
        CHECK_THAT(p->height, WithinAbs(0.16, 1e-6));
    CHECK(paths_in(*object.layers().front()).raised.empty());
    for (const ExtrusionPath *p : paths_in(*object.layers()[1]).regular)
        CHECK_THAT(p->height, WithinAbs(0.16, 1e-6));
    for (const ExtrusionPath *p : paths_in(*object.layers().back()).regular)
        CHECK_THAT(p->height, WithinAbs(0.16, 1e-6));
    const std::string gc = gcode(print);
    CHECK(tools_for_feature(gc, "Outer wall") == std::set<int>{0});
    CHECK(tools_for_feature(gc, "Inner wall") == std::set<int>{1});
    CHECK(tools_for_feature(gc, "Sparse infill") == std::set<int>{2});
    CHECK(tools_for_feature(gc, "Top surface") == std::set<int>{3});
    if (enabled) CHECK(gc.find("sub-layer wall") != std::string::npos);
}

TEST_CASE("Full Spectrum owns heights without stacking half-height walls", "[HalfHeightWalls][MixedFilament][Regression]")
{
    const bool sublayers = GENERATE(false, true);
    DynamicPrintConfig config = wall_config(false);
    config.set_deserialize_strict({
        {"filament_is_mixed", "0,0,0,1"}, {"filament_mixed_components", ";;;1,2"},
        {"filament_mixed_sublayer_ratios", ";;;0.6,0.4"}, {"filament_mixed_gradient", "0,0,0,0"},
        {"filament_mixed_gradient_range", ";;;"}, {"filament_mixed_gradient_curve", ";;;"},
        {"filament_mixed_gradient_per_part", "0,0,0,0"},
        {"enable_mixed_color_sublayer", sublayers ? "1" : "0"},
        {"outer_wall_filament_id", "4"}, {"inner_wall_filament_id", "4"}, {"sparse_infill_filament_id", "4"},
        {"layer_height", "0.2"}, {"initial_layer_print_height", "0.2"},
    });
    const std::string baseline = slice({cube(6)}, config);
    config.set_deserialize_strict("half_height_outer_walls", "1");
    Print print;
    Model model;
    init_print({cube(6)}, print, model, config);
    print.process();
    CHECK(print.objects().front()->printing_region(0).config().half_height_outer_walls.value);
    CHECK_FALSE(print.objects().front()->sublayer_walls_active());
    CHECK(commands(gcode(print)) == commands(baseline));
    if (sublayers) {
        CHECK(baseline.find(";HEIGHT:0.12") != std::string::npos);
        CHECK(baseline.find(";HEIGHT:0.08") != std::string::npos);
    }
}

TEST_CASE("Toggling Full Spectrum rebuilds walls and restores the saved half-height choice", "[HalfHeightWalls][Regression]")
{
    DynamicPrintConfig config = wall_config();
    Print print;
    Model model;
    init_print({cube(6)}, print, model, config);
    print.process();
    REQUIRE(print.objects().front()->sublayer_walls_active());
    config.set_deserialize_strict("enable_mixed_color_sublayer", "1");
    print.apply(model, config);
    CHECK_FALSE(print.objects().front()->is_step_done(posPerimeters));
    print.process();
    CHECK_FALSE(print.objects().front()->sublayer_walls_active());
    config.set_deserialize_strict("enable_mixed_color_sublayer", "0");
    print.apply(model, config);
    print.process();
    CHECK(print.objects().front()->sublayer_walls_active());
}

TEST_CASE("Half-height walls follow the mapped outer nozzle and percentage width", "[HalfHeightWalls]")
{
    const int filament = GENERATE(1, 2, 3, 4);
    DynamicPrintConfig config = wall_config();
    config.set_deserialize_strict({
        {"single_extruder_multi_material", "0"}, {"nozzle_diameter", "0.2,0.4,0.6,0.8"},
        {"min_layer_height", "0.04,0.04,0.06,0.08"}, {"max_layer_height", "0.16,0.32,0.48,0.64"},
        {"filament_map", "4,1,3,2"}, {"filament_map_mode", "Manual"},
        {"outer_wall_filament_id", std::to_string(filament)}, {"outer_wall_line_width", "125%"},
    });
    size_flush_to_nozzles(config);
    Print print;
    Model model;
    init_print({cube(8)}, print, model, config);
    print.process();
    const PrintObject &object = *print.objects().front();
    REQUIRE(object.sublayer_walls_active());
    const double diameters[] = {0.8, 0.2, 0.6, 0.4};
    size_t raised = 0;
    for (const Layer *layer : object.layers())
        for (const ExtrusionPath *p : paths_in(*layer).raised) {
            CHECK_THAT(p->width, WithinAbs(1.25 * diameters[filament - 1], 1e-5));
            CHECK_THAT(p->height, WithinAbs(0.08, 1e-6));
            ++raised;
        }
    CHECK(raised > 0);
    const std::string gc = gcode(print);
    CHECK(tools_for_feature(gc, "Outer wall") == std::set<int>{filament - 1});
}

TEST_CASE("Half-height walls respect the selected nozzle minimum height", "[HalfHeightWalls]")
{
    DynamicPrintConfig config = wall_config();
    const bool mapped = GENERATE(false, true);
    config.set_deserialize_strict({{"min_layer_height", "0.1"}});
    if (mapped) {
        config.set_deserialize_strict({
            {"single_extruder_multi_material", "0"}, {"nozzle_diameter", "0.2,0.4,0.6,0.8"},
            {"min_layer_height", "0.04,0.04,0.04,0.1"}, {"filament_map", "4,1,3,2"},
            {"filament_map_mode", "Manual"},
        });
        size_flush_to_nozzles(config);
    }
    Print print;
    Model model;
    init_print({cube(6)}, print, model, config);
    print.process();
    CHECK_FALSE(print.objects().front()->sublayer_walls_active());
    for (const Layer *layer : print.objects().front()->layers())
        CHECK(paths_in(*layer).raised.empty());
}

TEST_CASE("Half-height passes restore nominal Z before printing other feature tools", "[HalfHeightWalls][Regression]")
{
    DynamicPrintConfig config = wall_config();
    config.set_deserialize_strict({
        {"filament_flow_ratio", "1,1,1,1"}, {"print_flow_ratio", "1"},
        {"set_other_flow_ratios", "1"}, {"first_layer_flow_ratio", "1.2"}, {"outer_wall_flow_ratio", "1"},
    });
    const std::string gc = slice({cube(8)}, config);
    GCodeReader reader;
    reader.apply_config(config);
    std::string role;
    double nominal_z = 0., height = 0., width = 0., raised_e = 0., raised_length = 0.;
    size_t other_moves = 0, raised_moves = 0;
    bool wiping = false;
    reader.parse_buffer(gc, [&](GCodeReader &self, const GCodeReader::GCodeLine &line) {
        const std::string comment(line.comment());
        if (comment.rfind("TYPE:", 0) == 0) role = comment.substr(5);
        if (comment.rfind("Z:", 0) == 0) nominal_z = std::stod(comment.substr(2));
        if (comment.rfind("HEIGHT:", 0) == 0) height = std::stod(comment.substr(7));
        if (comment.rfind("WIDTH:", 0) == 0) width = std::stod(comment.substr(6));
        if (comment == "WIPE_START") wiping = true;
        if (comment == "WIPE_END") wiping = false;
        if (wiping || !line.extruding(self) || line.dist_XY(self) <= 0.) return;
        if (role == "Inner wall" || role == "Sparse infill" || role == "Top surface" || role == "Internal solid infill") {
            CHECK_THAT(line.new_Z(self), WithinAbs(nominal_z, 0.0006));
            CHECK_THAT(height, WithinAbs(0.16, 1e-6));
            ++other_moves;
        }
        if (role == "Outer wall" && height < 0.12 && line.new_Z(self) > nominal_z + 0.04) {
            CHECK_THAT(line.new_Z(self), WithinAbs(nominal_z + 0.08, 0.0006));
            CHECK_THAT(line.dist_Z(self), WithinAbs(0., 0.0006));
            CHECK_THAT(width, WithinAbs(0.45, 1e-5));
            raised_e += line.dist_E(self);
            raised_length += line.dist_XY(self);
            ++raised_moves;
        }
    });
    CHECK(other_moves > 0);
    REQUIRE(raised_moves > 0);
    const double bead_area = 0.45 * 0.08 - 0.08 * 0.08 * (1. - PI / 4.);
    const double filament_area = PI * 1.75 * 1.75 / 4.;
    CHECK_THAT(raised_e * filament_area / raised_length, WithinAbs(bead_area, 0.0005));
}

TEST_CASE("Old non-planar half-wall presets stay planar with non-planar mode disabled", "[HalfHeightWalls][Regression]")
{
    DynamicPrintConfig config = wall_config(false);
    const std::string baseline = slice({cube(6)}, config);
    config.set_deserialize_strict("nonplanar_sublayer_walls", "1");
    CHECK(commands(slice({cube(6)}, config)) == commands(baseline));
}

TEST_CASE("Half-height walls keep full-height beads at a region tool transition", "[HalfHeightWalls][Regression]")
{
    DynamicPrintConfig config = wall_config();
    Print print;
    Model model;
    init_print({cube(6)}, print, model, config);
    DynamicPrintConfig range;
    // Height ranges require an explicit layer height, even for a tool-only override.
    range.set_deserialize_strict({{"outer_wall_filament_id", "2"}, {"layer_height", "0.16"}});
    model.objects.front()->layer_config_ranges[{3.2, 6.}].assign_config(std::move(range));
    print.apply(model, config);
    print.process();
    REQUIRE(print.objects().front()->sublayer_walls_active());
    const auto outer_tool = [](const Layer &layer) {
        for (const LayerRegion *region : layer.regions()) {
            WallPaths paths;
            gather(region->perimeters, paths);
            for (const ExtrusionPath *p : paths.regular)
                if (p->role() == erExternalPerimeter)
                    return region->region().extruder(frExternalPerimeter);
        }
        return 0u;
    };
    size_t transitions = 0, half_above = 0;
    for (const Layer *layer : print.objects().front()->layers()) {
        if (!layer->lower_layer || layer->regions().empty() || layer->lower_layer->regions().empty()) continue;
        const int current = outer_tool(*layer), below = outer_tool(*layer->lower_layer);
        if (current == 0 || below == 0) continue;
        if (current != below) {
            ++transitions;
            for (const ExtrusionPath *p : paths_in(*layer).regular)
                if (p->role() == erExternalPerimeter)
                    CHECK_THAT(p->height, WithinAbs(layer->height, 1e-6));
        } else if (current == 2)
            half_above += paths_in(*layer).raised.size();
    }
    CHECK(transitions > 0);
    CHECK(half_above > 0);
}

TEST_CASE("Planar half-height walls stay inactive when non-planar slicing is enabled", "[HalfHeightWalls]")
{
    DynamicPrintConfig config = wall_config();
    config.set_deserialize_strict({{"nonplanar_enabled", "1"}, {"nonplanar_mode", "off"}});
    Print print;
    Model model;
    init_print({cube(6)}, print, model, config);
    print.process();
    CHECK_FALSE(print.objects().front()->sublayer_walls_active());
}

TEST_CASE("Changing infill does not split half-height walls a second time", "[HalfHeightWalls][Regression]")
{
    DynamicPrintConfig config = wall_config();
    Print print;
    Model model;
    init_print({cube(6)}, print, model, config);
    print.process();
    REQUIRE(print.objects().front()->sublayer_walls_active());
    config.set_deserialize_strict("infill_direction", "15");
    print.apply(model, config);
    CHECK_FALSE(print.objects().front()->is_step_done(posPerimeters));
    print.process();
    CHECK(print.objects().front()->sublayer_walls_active());
    CHECK(commands(gcode(print)) == commands(slice({cube(6)}, config)));
}

TEST_CASE("A zero nozzle minimum retains Orca's default minimum for half-height walls", "[HalfHeightWalls]")
{
    DynamicPrintConfig config = wall_config();
    config.set_deserialize_strict({{"min_layer_height", "0"}, {"layer_height", "0.1"}, {"initial_layer_print_height", "0.1"}});
    Print print;
    Model model;
    init_print({cube(6)}, print, model, config);
    print.process();
    CHECK_FALSE(print.objects().front()->sublayer_walls_active());
}

TEST_CASE("A fine outer nozzle can print half-height walls below the legacy nominal-height cutoff", "[HalfHeightWalls]")
{
    DynamicPrintConfig config = wall_config();
    config.set_deserialize_strict({
        {"nozzle_diameter", "0.2"}, {"min_layer_height", "0.04"}, {"max_layer_height", "0.16"},
        {"layer_height", "0.1"}, {"initial_layer_print_height", "0.1"},
        {"line_width", "125%"}, {"outer_wall_line_width", "125%"}, {"inner_wall_line_width", "125%"},
    });
    Print print;
    Model model;
    init_print({cube(6)}, print, model, config);
    print.process();
    REQUIRE(print.objects().front()->sublayer_walls_active());
    size_t raised = 0;
    for (const Layer *layer : print.objects().front()->layers())
        for (const ExtrusionPath *p : paths_in(*layer).raised) {
            CHECK_THAT(p->height, WithinAbs(0.05, 1e-6));
            CHECK_THAT(p->width, WithinAbs(0.25, 1e-6));
            ++raised;
        }
    CHECK(raised > 0);
}
