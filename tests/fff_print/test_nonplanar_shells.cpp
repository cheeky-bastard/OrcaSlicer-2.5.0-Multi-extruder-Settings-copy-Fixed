#include <catch2/catch_all.hpp>

#include "libslic3r/ClipperUtils.hpp"
#include "libslic3r/BackgroundCancellation.hpp"
#include "libslic3r/Thread.hpp"
#include "libslic3r/Config.hpp"
#include "libslic3r/ExPolygon.hpp"
#include "libslic3r/ExtrusionEntity.hpp"
#include "libslic3r/ExtrusionEntityCollection.hpp"
#include "libslic3r/Geometry.hpp"
#include "libslic3r/Format/bbs_3mf.hpp"
#include "libslic3r/Preset.hpp"
#include "libslic3r/Semver.hpp"
#include "libslic3r/Flow.hpp"
#include "libslic3r/GCode/GCodeProcessor.hpp"
#include "libslic3r/GCode/ClearanceVerifier.hpp"
#include "libslic3r/GCode/ToolKinematics.hpp"
#include "libslic3r/Layer.hpp"
#include "libslic3r/Model.hpp"
#include "libslic3r/Nonplanar/ConformalBottom.hpp"
#include "libslic3r/Nonplanar/ConformalShells.hpp"
#include "libslic3r/Nonplanar/CurvedTopsFacet.hpp"
#include "libslic3r/Nonplanar/CurvedTopsSurface.hpp"
#include "libslic3r/Nonplanar/HeadEnvelope.hpp"
#include "libslic3r/Nonplanar/SlantChoice.hpp"
#include "libslic3r/Print.hpp"
#include "libslic3r/Point.hpp"
#include "libslic3r/Polygon.hpp"
#include "libslic3r/PrintConfig.hpp"
#include "libslic3r/TriangleMesh.hpp"
#include "libslic3r/Utils.hpp"

#include "test_helpers.hpp"
#include "test_nonplanar_heads.hpp"
#include "test_utils.hpp"

#include <boost/filesystem/operations.hpp>
#include <boost/filesystem/path.hpp>
#include <tbb/global_control.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <fstream>
#include <exception>
#include <functional>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <cmath>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <sstream>
#include <string>
#include <vector>

using namespace Slic3r;
using namespace Slic3r::Test;
using namespace Slic3r::Nonplanar;
using Catch::Matchers::WithinAbs;

namespace {

constexpr double DomeSphere = 60.;
constexpr double DomeRadius = 30.;
constexpr double DomeBase   = 10.;

double dome_z(double r)
{
    return DomeBase + std::sqrt(DomeSphere * DomeSphere - r * r) - std::sqrt(DomeSphere * DomeSphere - DomeRadius * DomeRadius);
}

TriangleMesh make_dome(int rings = 90, int segments = 256)
{
    indexed_triangle_set its;
    auto ring_vertex = [segments](int ring, int seg) { return 1 + (ring - 1) * segments + (seg % segments); };
    its.vertices.emplace_back(0.f, 0.f, float(dome_z(0.)));
    for (int i = 1; i <= rings; ++i)
        for (int j = 0; j < segments; ++j) {
            const double r = DomeRadius * i / rings, a = 2. * PI * j / segments;
            its.vertices.emplace_back(float(r * std::cos(a)), float(r * std::sin(a)), float(dome_z(r)));
        }
    const int bottom_center = int(its.vertices.size());
    its.vertices.emplace_back(0.f, 0.f, 0.f);
    const int bottom_ring = int(its.vertices.size());
    for (int j = 0; j < segments; ++j) {
        const double a = 2. * PI * j / segments;
        its.vertices.emplace_back(float(DomeRadius * std::cos(a)), float(DomeRadius * std::sin(a)), 0.f);
    }
    for (int j = 0; j < segments; ++j) {
        its.indices.emplace_back(0, ring_vertex(1, j), ring_vertex(1, j + 1));
        for (int i = 1; i < rings; ++i) {
            its.indices.emplace_back(ring_vertex(i, j), ring_vertex(i + 1, j), ring_vertex(i + 1, j + 1));
            its.indices.emplace_back(ring_vertex(i, j), ring_vertex(i + 1, j + 1), ring_vertex(i, j + 1));
        }
        const int top0 = ring_vertex(rings, j), top1 = ring_vertex(rings, j + 1);
        const int bot0 = bottom_ring + j, bot1 = bottom_ring + (j + 1) % segments;
        its.indices.emplace_back(top0, bot0, bot1);
        its.indices.emplace_back(top0, bot1, top1);
        its.indices.emplace_back(bottom_center, bot1, bot0);
    }
    return TriangleMesh(std::move(its));
}

constexpr double PillarX = DomeRadius + 4. + 3.;

TriangleMesh make_dome_pillar()
{
    TriangleMesh mesh   = make_dome();
    TriangleMesh pillar(its_make_cylinder(3., 40.));
    pillar.translate(float(PillarX), 0.f, 0.f);
    mesh.merge(pillar);
    return mesh;
}

DynamicPrintConfig mk4_config(int top_shells, const std::string &head = {}, const std::string &fallback = "zaa")
{
    DynamicPrintConfig config = DynamicPrintConfig::full_print_config();
    config.set_key_value("nonplanar_enabled", new ConfigOptionBool(true));
    config.set_deserialize_strict({
        { "nozzle_diameter", "0.4" },
        { "layer_height", "0.2" },
        { "initial_layer_print_height", "0.2" },
        { "line_width", "0.45" },
        { "wall_loops", "2" },
        { "top_shell_layers", "5" },
        { "bottom_shell_layers", "4" },
        { "sparse_infill_density", "15%" },
        { "skirt_loops", "0" },
        { "brim_type", "no_brim" },
        { "enable_support", "0" },
        { "nonplanar_mode", "manual" },
        { "nonplanar_top_shells", std::to_string(top_shells) },
        { "nonplanar_fallback", fallback },
        { "nonplanar_head", head },
        { "machine_end_gcode", ";MAX_LAYER_Z {max_layer_z}\n" },
        { "layer_change_gcode", "G92 E0\n" },
    });
    return config;
}

std::string commands_only(const std::string &gcode)
{
    std::istringstream in(gcode);
    std::string        line, out;
    while (std::getline(in, line)) {
        line = line.substr(0, line.find(';'));
        if (!line.empty())
            out += line + "\n";
    }
    return out;
}

Vec2d dome_center(const PrintObject &object) { return -unscale(object.center_offset()); }

bool inside(const ExPolygons &area, const Point &pt)
{
    return std::any_of(area.begin(), area.end(), [&pt](const ExPolygon &expoly) { return expoly.contains(pt); });
}

double footprint_area(const ConformalResult &result)
{
    double a = 0.;
    for (const ConformalPatch &patch : result.patches)
        a += area(patch.footprint);
    return a * SCALING_FACTOR * SCALING_FACTOR;
}

}

TEST_CASE("Curved top shells off leave the G-code unchanged whatever the other non-planar settings", "[Nonplanar][ConformalShells]")
{
    const std::string reference = slice({ make_dome() }, mk4_config(0));
    DynamicPrintConfig config = mk4_config(0);
    config.set_deserialize_strict({
        { "nonplanar_max_slope", "20" },
        { "nonplanar_surface_resolution", "0.3" },
        { "nonplanar_min_patch_area", "4" },
        { "nonplanar_shell_layer_height", "0.15" },
    });
    const std::string other = slice({ make_dome() }, config);
    CHECK(commands_only(other) == commands_only(reference));
    CHECK(reference.find(";_NONPLANAR_BEGIN") == std::string::npos);
}

TEST_CASE("Three curved top shells follow the dome", "[Nonplanar][ConformalShells]")
{
    Print  print;
    Model  model;
    DynamicPrintConfig config = mk4_config(3, {}, "none");
    config.set_deserialize_strict({ { "nonplanar_infill_depth", "0" } });
    init_print({ make_dome() }, print, model, config);
    const auto        t0    = std::chrono::steady_clock::now();
    const std::string gcode = Test::gcode(print);
    WARN("Dome slice + export: " << std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count() << " s");

    const PrintObject     &object = *print.objects().front();
    const ConformalResult &result = object.conformal();
    REQUIRE_FALSE(result.patches.empty());
    for (const PatchDiagnostics &diag : result.diagnostics)
        WARN("patch " << diag.patch_id << ": max error " << diag.max_surface_error << " mm, rms " << diag.rms_surface_error
                      << " mm, max slope " << diag.max_slope_deg << " deg, fallback " << diag.fallback_area << " mm^2");
    WARN("Footprint " << footprint_area(result) << " mm^2 of " << PI * DomeRadius * DomeRadius << " mm^2");

    {
        std::map<int, std::multiset<int>> blocks;
        std::istringstream                in(gcode);
        std::string                       line;
        while (std::getline(in, line))
            if (line.rfind(";_NONPLANAR_BEGIN", 0) == 0) {
                int patch = -1, shell = -1;
                REQUIRE(std::sscanf(line.c_str(), ";_NONPLANAR_BEGIN patch=%d shell=%d", &patch, &shell) == 2);
                blocks[patch].insert(shell);
            }
        REQUIRE(blocks.size() == size_t(std::count_if(result.patches.begin(), result.patches.end(), patch_has_extrusions)));
        for (const auto &[patch, shells] : blocks) {
            std::multiset<int> printed;
            for (size_t k = 0; k < result.patches[size_t(patch)].shell_paths.size(); ++k)
                if (pass_prints(result.patches[size_t(patch)].shell_paths[k]))
                    printed.insert(int(k));
            CHECK(shells == printed);
        }
    }

    {
        const double tolerance = config.opt_float("nonplanar_max_surface_error") + 0.01;
        const Vec2d  center    = dome_center(object);
        size_t       checked   = 0;
        ExPolygons footprints;
        for (const ConformalPatch &patch : result.patches)
            append(footprints, patch.footprint);
        const ExPolygons inner = offset_ex(union_ex(footprints), -float(scale_(2. * config.opt_float("nonplanar_surface_resolution"))));
        for (const ConformalPatch &patch : result.patches) {
            REQUIRE(patch.shell_paths.size() == 3);
            const double host_z = object.layers()[patch.host_layer]->print_z;
            for (const ExtrusionEntity *ee : patch.shell_paths.back().entities) {
                const auto *path = dynamic_cast<const ExtrusionPathConformal *>(ee);
                REQUIRE(path != nullptr);
                CHECK(path->role() == erTopSolidInfill);
                for (size_t i = 0; i < path->polyline.points.size(); ++i) {
                    const Point3 &pt = path->polyline.points[i];
                    if (path->bead_height[i] == 0.f || !inside(inner, pt.to_point()))
                        continue;
                    const double r = (unscale(pt.to_point()) - center).norm();
                    CHECK_THAT(host_z + unscale<double>(pt.z()), WithinAbs(dome_z(r), tolerance));
                    ++checked;
                }
            }
        }
        CHECK(checked > 10);
    }

    {
        const double h_min = 0.5 * config.opt_float("layer_height");
        for (const ConformalPatch &patch : result.patches) {
            const ExPolygons shell_area = offset_ex(diff_ex(patch.footprint, patch.wall_band), -float(scale_(0.05 + 0.5 * 0.45)));
            for (size_t i = 0; i <= patch.host_layer; ++i) {
                const Layer *layer = object.layers()[i];
                Polylines    polylines;
                for (const LayerRegion *layerm : layer->regions()) {
                    layerm->fills.collect_polylines(polylines);
                    layerm->perimeters.collect_polylines(polylines);
                }
                for (const Polyline &pl : polylines)
                    for (const Point &pt : pl.points) {
                        if (!inside(shell_area, pt))
                            continue;
                        const float base = patch.base.sample(unscale(pt));
                        if (std::isnan(base))
                            continue;
                        CHECK(layer->print_z <= base + config.opt_float("layer_height") - h_min + 0.1);
                    }
            }
        }
    }

    {
        double conformal_top = 0.;
        for (const ConformalPatch &patch : result.patches)
            conformal_top = std::max(conformal_top, patch.z_max);
        const size_t pos = gcode.find(";MAX_LAYER_Z ");
        REQUIRE(pos != std::string::npos);
        CHECK(std::stod(gcode.substr(pos + 13)) >= conformal_top - 1e-3);

        std::istringstream in(gcode);
        std::string        line;
        bool               inside = false;
        double             top_z  = 0.;
        while (std::getline(in, line)) {
            if (line.rfind(";_NONPLANAR_BEGIN", 0) == 0)
                inside = true;
            else if (line.rfind(";_NONPLANAR_END", 0) == 0)
                inside = false;
            else if (inside && line.rfind("G1 ", 0) == 0)
                if (const size_t z = line.find(" Z"); z != std::string::npos && line.find(" E") != std::string::npos)
                    top_z = std::max(top_z, std::stod(line.substr(z + 2)));
        }
        CHECK(top_z > 0.);
        CHECK(top_z <= std::stod(gcode.substr(pos + 13)) + 1e-3);
    }
}

TEST_CASE("Curved shells on a real head cover most of the dome", "[Nonplanar][ConformalShells]")
{
    BundledHeads heads;
    REQUIRE(HeadLibrary::instance().find("prusa-mk4-nextruder") != nullptr);
    Print print;
    Model model;
    init_print({ make_dome() }, print, model, mk4_config(3, "prusa-mk4-nextruder"));
    print.process();
    const ConformalResult &result = print.objects().front()->conformal();
    REQUIRE_FALSE(result.patches.empty());
    for (const PatchDiagnostics &diag : result.diagnostics)
        WARN("MK4 head, patch " << diag.patch_id << ": max error " << diag.max_surface_error << " mm, max slope " << diag.max_slope_deg
                                << " deg, fallback " << diag.fallback_area << " mm^2");
    const std::vector<double> limits    = HeadLibrary::instance().find("prusa-mk4-nextruder")->slope_map(72, 0.2);
    const double              alpha     = *std::min_element(limits.begin(), limits.end());
    const double              reachable = PI * std::pow(DomeSphere * std::sin(alpha), 2);
    WARN("MK4 head: plane limit " << Geometry::rad2deg(alpha) << " to "
                                  << Geometry::rad2deg(*std::max_element(limits.begin(), limits.end())) << " deg, footprint "
                                  << footprint_area(result) << " mm^2, slope-reachable " << reachable << " mm^2");
    CHECK(footprint_area(result) >= 0.9 * reachable);
}

TEST_CASE("Patch nodes the head would push into a neighbouring pillar are excluded", "[Nonplanar][ConformalShells]")
{
    BundledHeads heads;
    const std::string head_id = "prusa-mk4-nextruder";
    const HeadEnvelope *head = HeadLibrary::instance().find(head_id);
    REQUIRE(head != nullptr);

    Print alone_print, pillar_print;
    Model alone_model, pillar_model;
    init_print({ make_dome() }, alone_print, alone_model, mk4_config(3, head_id));
    alone_print.process();
    init_print({ make_dome_pillar() }, pillar_print, pillar_model, mk4_config(3, head_id));
    pillar_print.process();

    const PrintObject     &object = *pillar_print.objects().front();
    const ConformalResult &result = object.conformal();
    REQUIRE_FALSE(result.patches.empty());
    CHECK(footprint_area(result) <= footprint_area(alone_print.objects().front()->conformal()) + 1e-3);

    double z_top = 0.;
    for (const ConformalPatch &patch : result.patches)
        z_top = std::max(z_top, patch.z_max);
    const Vec2d pillar = dome_center(object) + Vec2d(PillarX, 0.);
    std::vector<Vec2d> pillar_points;
    for (double x = -3.; x <= 3.; x += 0.5)
        for (double y = -3.; y <= 3.; y += 0.5)
            if (x * x + y * y <= 9.)
                pillar_points.emplace_back(pillar + Vec2d(x, y));
    size_t checked = 0;
    for (const ConformalPatch &patch : result.patches) {
        const ExPolygons shell_area = diff_ex(patch.footprint, patch.wall_band);
        const HeightField &S1 = patch.surface;
        for (int iy = 0; iy < S1.ny(); ++iy)
            for (int ix = 0; ix < S1.nx(); ix += 2) {
                const Vec2d p = S1.node(ix, iy);
                if (std::isnan(S1.at(ix, iy)) || !inside(shell_area, Point::new_scale(p.x(), p.y())))
                    continue;
                double clearance = std::numeric_limits<double>::infinity();
                for (const Vec2d &q : pillar_points)
                    clearance = std::min(clearance, S1.at(ix, iy) + head->underside_height(q - p) - head->margin - z_top);
                CHECK(clearance >= -0.06);
                ++checked;
            }
    }
    CHECK(checked > 0);
}

TEST_CASE("Curved top shells follow the saddle", "[Nonplanar][ConformalShells]")
{
    BundledHeads heads;
    REQUIRE(HeadLibrary::instance().find("test-cone30") != nullptr);
    Print        print;
    Model        model;
    const DynamicPrintConfig config = mk4_config(3, "test-cone30", "none");
    init_print({ load_model("nonplanar/saddle.obj") }, print, model, config);
    print.process();
    const PrintObject     &object = *print.objects().front();
    const ConformalResult &result = object.conformal();
    REQUIRE_FALSE(result.patches.empty());
    WARN("Saddle footprint " << footprint_area(result) << " mm^2 of 3600 mm^2");

    const double tolerance = config.opt_float("nonplanar_max_surface_error") + 0.01;
    const Vec2d  origin    = dome_center(object);
    size_t       checked   = 0;
    ExPolygons footprints;
    for (const ConformalPatch &patch : result.patches)
        append(footprints, patch.footprint);
    const ExPolygons inner = offset_ex(union_ex(footprints), -float(scale_(0.4)));
    for (const ConformalPatch &patch : result.patches) {
        const double     host_z = object.layers()[patch.host_layer]->print_z;
        for (const ExtrusionEntity *ee : patch.shell_paths.back().entities) {
            const auto *path = static_cast<const ExtrusionPathConformal *>(ee);
            for (size_t i = 0; i < path->polyline.points.size(); ++i) {
                const Point3 &pt = path->polyline.points[i];
                if (path->bead_height[i] == 0.f || !inside(inner, pt.to_point()))
                    continue;
                const Vec2d p = unscale(pt.to_point()) - origin;
                CHECK_THAT(host_z + unscale<double>(pt.z()), WithinAbs(21.25 + (p.x() * p.x() - p.y() * p.y()) / 80., tolerance));
                ++checked;
            }
        }
    }
    CHECK(checked > 10);
}

TEST_CASE("Benchy patch extraction time", "[.][Nonplanar][ConformalShells][Benchmark]")
{
    const char *path = std::getenv("NONPLANAR_BENCHY");
    if (path == nullptr)
        SKIP("NONPLANAR_BENCHY is not set");
    BundledHeads heads;
    Print        print;
    Model        model;
    TriangleMesh benchy;
    REQUIRE(benchy.ReadSTLFile(path));
    const char *head = std::getenv("NONPLANAR_HEAD");
    init_print({ std::move(benchy) }, print, model, mk4_config(3, head != nullptr ? head : "prusa-mk4-nextruder"));
    const std::string gcode  = Test::gcode(print);
    size_t            blocks = 0;
    for (size_t pos = gcode.find(";_NONPLANAR_BEGIN"); pos != std::string::npos; pos = gcode.find(";_NONPLANAR_BEGIN", pos + 1))
        ++blocks;
    CHECK(blocks == 3 * print.objects().front()->conformal().patches.size());
    PrintObject &object = *const_cast<PrintObject *>(print.objects().front());
    tbb::global_control threads(tbb::global_control::max_allowed_parallelism, 8);
    const auto      t0     = std::chrono::steady_clock::now();
    ConformalResult result = build_conformal_shells(object);
    WARN("Benchy, 8 threads: " << result.patches.size() << " patches, " << footprint_area(result) << " mm^2, patch extraction and shells "
                               << std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count() << " s");
}

TEST_CASE("Fixed-head curved modes export curved moves through the native pipeline", "[Nonplanar][NonplanarModes]")
{
    const auto mode = GENERATE(NonplanarMode::Auto, NonplanarMode::Manual, NonplanarMode::NonplanarTop,
                              NonplanarMode::SmoothMorph, NonplanarMode::Slant, NonplanarMode::ConformalLayers);
    BundledHeads heads;
    DynamicPrintConfig config = mk4_config(3, "test-cone30", "none");
    config.set_key_value("nonplanar_mode", new ConfigOptionEnum<NonplanarMode>(mode));
    config.set_deserialize_strict({ { "nonplanar_min_patch_area", "4" }, { "nonplanar_surface_resolution", "0.3" } });
    CAPTURE(config.opt_serialize("nonplanar_mode"));
    TriangleMesh mesh = make_dome(20, 64);
    mesh.scale(0.4f);
    const std::string gcode = slice({mesh}, config);
    CHECK(gcode.find(";_NONPLANAR") != std::string::npos);
    CHECK(gcode.find("G1 X") != std::string::npos);
}

// Load the actual bundled U1 machine profile. G-code T commands and preview
// colors use logical filament slots; filament_map records their nozzle mapping.
TEST_CASE("Fixed-head non-planar modes preserve feature tool assignments", "[Nonplanar][NonplanarTools][MultiFilament]")
{
    const auto mode = GENERATE(NonplanarMode::Off, NonplanarMode::Slant, NonplanarMode::ConformalLayers,
                              NonplanarMode::Manual, NonplanarMode::SmoothMorph, NonplanarMode::Auto, NonplanarMode::NonplanarTop);
    const bool creator5 = GENERATE(false, true);
    const bool mixed_nozzles = GENERATE(false, true);
    const bool remapped = GENERATE(false, true);
    const bool feature_colors = GENERATE(true, false);
    BundledHeads heads;
    auto config = multifilament_config(4);
    const std::vector<const char *> profiles = creator5 ?
        std::vector<const char *>{"fdm_machine_common", "fdm_flashforge_common", "fdm_adventurer5m_common",
                                  "Flashforge Adventurer 5M Pro 0.4 Nozzle", "Flashforge Creator 5 0.4 nozzle"} :
        std::vector<const char *>{"fdm_klipper", "fdm_toolchanger", "fdm_U1", "Snapmaker U1 (0.4 nozzle)"};
    for (const char *profile : profiles) {
        ConfigSubstitutionContext substitutions(ForwardCompatibilitySubstitutionRule::Enable);
        std::map<std::string, std::string> metadata;
        std::string reason;
        const std::string file = (boost::filesystem::path(PROFILES_DIR) / (creator5 ? "Flashforge" : "Snapmaker") / "machine" / (std::string(profile) + ".json")).string();
        const int result = config.load_from_json(file, substitutions, false, metadata, reason);
        INFO(file);
        INFO(reason);
        REQUIRE(result == 0);
    }
    config.set_deserialize_strict({
        {"nozzle_diameter", "0.4,0.4,0.4,0.4"},
        {"printer_extruder_id", "1,2,3,4"},
        {"printer_extruder_variant", "Direct Drive Standard,Direct Drive Standard,Direct Drive Standard,Direct Drive Standard"},
        {"extruder_printable_height", "0,0,0,0"},
        {"extruder_offset", "0x0,0x0,0x0,0x0"},
        {"single_extruder_multi_material", "0"},
        {"filament_map_mode", "Manual"},
        {"filament_map", remapped ? "4,2,1,3" : "1,2,3,4"},
        {"gcode_flavor", "klipper"},
        {"enable_prime_tower", "0"},
        {"skirt_loops", "0"}, {"brim_type", "no_brim"},
        {"layer_height", "0.2"}, {"initial_layer_print_height", "0.2"},
        {"line_width", "0.45"}, {"wall_loops", "3"},
        {"top_shell_layers", "5"}, {"bottom_shell_layers", "4"},
        {"sparse_infill_density", "15%"},
        {"outer_wall_filament_id", "1"}, {"inner_wall_filament_id", "2"},
        {"sparse_infill_filament_id", "3"}, {"internal_solid_filament_id", "4"},
        {"top_surface_filament_id", "2"}, {"bottom_surface_filament_id", "4"},
        {"nonplanar_enabled", mode != NonplanarMode::Off},
        {"nonplanar_head", "test-cone30"}, {"nonplanar_top_shells", "3"},
        {"nonplanar_fallback", "none"}, {"nonplanar_min_patch_area", "4"},
        {"nonplanar_surface_resolution", "0.3"},
    });
    if (mixed_nozzles) {
        config.set_deserialize_strict({
            {"nozzle_diameter", "0.2,0.4,0.6,0.8"},
            {"min_layer_height", "0.05,0.05,0.05,0.05"}, {"max_layer_height", "0.15,0.3,0.45,0.6"},
            {"layer_height", "0.1"}, {"initial_layer_print_height", "0.1"},
            {"line_width", "110%"}, {"initial_layer_line_width", "120%"},
            {"outer_wall_line_width", "105%"}, {"inner_wall_line_width", "115%"},
            {"sparse_infill_line_width", "120%"}, {"internal_solid_infill_line_width", "110%"},
            {"top_surface_line_width", "100%"}, {"wall_generator", "classic"}
        });
    }
    config.set_key_value("nonplanar_mode", new ConfigOptionEnum<NonplanarMode>(mode));
    if (!feature_colors)
        for (const char *key : {"outer_wall_filament_id", "inner_wall_filament_id", "sparse_infill_filament_id",
                                "internal_solid_filament_id", "top_surface_filament_id", "bottom_surface_filament_id"})
            config.set_deserialize_strict(key, "1");
    size_flush_to_nozzles(config);
    const std::string mode_name = config.opt_serialize("nonplanar_mode");
    CAPTURE(mode_name, creator5, mixed_nozzles, remapped, feature_colors);
    const std::string stem = std::string(creator5 ? "creator5-" : "u1-") + (mixed_nozzles ? "mixed-" : "standard-") + mode_name + (remapped ? "-remapped" : "-identity") + (feature_colors ? "-features" : "-single");
    // A broad flat cap keeps a top-surface witness even with three 0.8 mm walls.
    // The rounded shoulder still requires curved moves, with head clearance
    // available independently of which feature filament prints first.
    TriangleMesh mesh = make_dome(20, 64);
    mesh.scale(Vec3f(0.5f, 0.5f, 0.2f));
    for (auto &vertex : mesh.its.vertices)
        vertex.z() = std::min(vertex.z(), 3.1f);
    mesh = TriangleMesh(std::move(mesh.its));
    Print print;
    Model model;
    GCodeProcessorResult preview;
    std::string gcode;
    REQUIRE_NOTHROW(([&] {
        init_print({mesh}, print, model, config);
        model.objects.front()->instances.front()->set_offset(Vec3d(135., 135., 0.));
        print.apply(model, config);
        gcode = Test::gcode(print, &preview);
    })());
    CHECK(print.config().filament_map.values == config.option<ConfigOptionInts>("filament_map")->values);
    if (const char *output = std::getenv("ORCA_TEST_NONPLANAR_TOOLS_OUTPUT"))
        std::ofstream((boost::filesystem::path(output) / (stem + ".gcode")).string(),
                      std::ios::binary) << gcode;
    if (const char *output = std::getenv("ORCA_TEST_NONPLANAR_TOOLS_OUTPUT")) {
        std::ofstream metrics((boost::filesystem::path(output) / (stem + ".metrics.txt")).string());
        metrics << "clearance_ran=" << preview.clearance_report.ran << "\n"
                << "hit_moves=" << preview.clearance_report.hit_moves << "\n"
                << "machine_hit_moves=" << preview.clearance_report.machine_hit_moves << "\n";
        const auto &object = *print.objects().front();
        if (object.slant_choice())
            metrics << "slant_angle=" << object.slant_choice()->angle_deg << "\n"
                    << "slant_lowered=" << object.slant_choice()->lowered << "\n"
                    << "slant_planar_limit=" << object.slant_choice()->planar_limit << "\n"
                    << "slant_reason=" << object.slant_choice()->reason << "\n";
        metrics << "auto_plain_reason=" << object.auto_plain_reason() << "\n";
    }
    const bool curved_moves = gcode.find(";_NONPLANAR_BEGIN") != std::string::npos;
    const auto &slant = print.objects().front()->slant_choice();
    const bool clearance_fallback = mode == NonplanarMode::Slant && slant && slant->planar_limit == "access" && !slant->reason.empty();
    if (clearance_fallback) {
        CHECK_FALSE(curved_moves);
        const auto checked = verify_clearance(preview, clearance_params(print.config(), mode, true), ThreeAxisKinematics());
        CHECK(checked.ran);
        CHECK(checked.hit_moves == 0);
    } else
        CHECK(curved_moves == (mode != NonplanarMode::Off));
    const std::map<std::string, int> roles {
        {"Outer wall", 1}, {"Inner wall", 2}, {"Sparse infill", 3},
        {"Internal solid infill", 4}, {"Top surface", 2}, {"Bottom surface", 4}
    };
    const std::map<std::string, ExtrusionRole> role_ids {
        {"Outer wall", erExternalPerimeter}, {"Inner wall", erPerimeter}, {"Sparse infill", erInternalInfill},
        {"Internal solid infill", erSolidInfill}, {"Top surface", erTopSolidInfill}, {"Bottom surface", erBottomSurface}
    };
    std::map<ExtrusionRole, std::set<int>> preview_colors;
    for (const auto &move : preview.moves)
        if (move.type == EMoveType::Extrude && move.travel_dist > EPSILON)
            preview_colors[move.extrusion_role].insert(int(move.extruder_id));
    if (mixed_nozzles) {
        const std::map<ExtrusionRole, std::pair<int, double>> expected {
            {erExternalPerimeter, {1, 1.05}}, {erPerimeter, {2, 1.15}}, {erInternalInfill, {3, 1.20}},
            {erSolidInfill, {4, 1.10}}, {erTopSolidInfill, {2, 1.00}}
        };
        std::map<ExtrusionRole, std::vector<double>> widths;
        std::function<void(const ExtrusionEntity &)> collect = [&](const ExtrusionEntity &entity) {
            if (const auto *group = dynamic_cast<const ExtrusionEntityCollection *>(&entity))
                for (const auto *child : group->entities) collect(*child);
            else if (const auto *loop = dynamic_cast<const ExtrusionLoop *>(&entity))
                for (const auto &path : loop->paths) collect(path);
            else if (const auto *multi = dynamic_cast<const ExtrusionMultiPath *>(&entity))
                for (const auto &path : multi->paths) collect(path);
            else if (const auto *path = dynamic_cast<const ExtrusionPath *>(&entity); path && expected.count(path->role()))
                widths[path->role()].push_back(path->width);
        };
        for (const auto *object : print.objects()) {
            for (const auto *layer : object->layers())
                for (const auto *region : layer->regions()) {
                    collect(region->perimeters);
                    collect(region->fills);
                }
            for (const auto &patch : object->conformal().patches)
                for (const auto &pass : patch.shell_paths) collect(pass);
        }
        const auto &nozzles = config.option<ConfigOptionFloats>("nozzle_diameter")->values;
        const auto &mapping = config.option<ConfigOptionInts>("filament_map")->values;
        for (const auto &[role, settings] : expected) {
            CAPTURE(int(role));
            auto &values = widths[role];
            REQUIRE_FALSE(values.empty());
            std::sort(values.begin(), values.end());
            const int filament = feature_colors ? settings.first : 1;
            const double width = nozzles[size_t(mapping[size_t(filament - 1)] - 1)] * settings.second;
            const std::map<ExtrusionRole, FlowRole> flow_roles {
                {erExternalPerimeter, frExternalPerimeter}, {erPerimeter, frPerimeter},
                {erInternalInfill, frInfill}, {erSolidInfill, frSolidInfill}, {erTopSolidInfill, frTopSolidInfill}
            };
            const auto *object = print.objects().front();
            const Flow nominal = object->printing_region(0).flow(*object, flow_roles.at(role), 0.1);
            CHECK_THAT(nominal.width(), WithinAbs(width, 0.0001));
            // Solid fill adjusts spacing to close a region; curved bead geometry
            // may also change the physical width while retaining this nominal size.
            CAPTURE(values.front(), values.back(), width);
            const double lower_share = role == erTopSolidInfill && mode == NonplanarMode::Manual ? 0.30 : 0.70;
            CHECK(std::any_of(values.begin(), values.end(), [width, lower_share](double w) {
                return w >= lower_share * width && w <= 1.30 * width;
            }));
            CHECK(std::all_of(values.begin(), values.end(), [width](double w) {
                return std::isfinite(w) && w > 0. && w <= 2.0 * width;
            }));
        }
    }
    if (const char *output = std::getenv("ORCA_TEST_NONPLANAR_TOOLS_OUTPUT")) {
        std::ofstream csv((boost::filesystem::path(output) / (stem + ".preview.csv")).string());
        csv << "feature,filament\n";
        for (const auto &[role, filament] : roles)
            for (int color : preview_colors[role_ids.at(role)])
                csv << role << "," << color + 1 << "\n";
    }
    for (const auto &[role, filament] : roles) {
        CAPTURE(role, filament);
        const int expected_filament = feature_colors ? filament : 1;
        CHECK(tools_for_feature(gcode, role) == std::set<int>{expected_filament - 1});
        CHECK(preview_colors[role_ids.at(role)] == std::set<int>{expected_filament - 1});
    }
    if (mode == NonplanarMode::ConformalLayers && feature_colors && !remapped) {
        // Reusing one Print exercises rollback of the extra execution layers.
        config.set_deserialize_strict("top_surface_filament_id", "3");
        print.apply(model, config);
        const std::string reassigned = Test::gcode(print);
        CHECK(tools_for_feature(reassigned, "Top surface") == std::set<int>{2});
        config.set_key_value("nonplanar_enabled", new ConfigOptionBool(false));
        print.apply(model, config);
        const std::string disabled = Test::gcode(print);
        CHECK(disabled.find(";_NONPLANAR_BEGIN") == std::string::npos);
        CHECK(tools_for_feature(disabled, "Top surface") == std::set<int>{2});
        config.set_key_value("nonplanar_enabled", new ConfigOptionBool(true));
        config.set_deserialize_strict("top_surface_filament_id", "2");
        print.apply(model, config);
        const std::string enabled = Test::gcode(print);
        CHECK(enabled.find(";_NONPLANAR_BEGIN") != std::string::npos);
        CHECK(tools_for_feature(enabled, "Top surface") == std::set<int>{1});
        const size_t count = print.objects().front()->layers().size();
        print.apply(model, config);
        Test::gcode(print);
        CHECK(print.objects().front()->layers().size() == count);

        config.set_deserialize_strict({{"enable_prime_tower", "1"}, {"prime_tower_width", "25"},
                                       {"wipe_tower_x", "40"}, {"wipe_tower_y", "40"}});
        print.apply(model, config);
        GCodeProcessorResult primed_preview;
        const std::string primed = Test::gcode(print, &primed_preview);
        REQUIRE(print.has_wipe_tower());
        CHECK(std::any_of(primed_preview.moves.begin(), primed_preview.moves.end(), [](const auto &move) {
            return move.type == EMoveType::Extrude && move.extrusion_role == erWipeTower;
        }));
        for (const auto &[role, filament] : roles) {
            CAPTURE(role);
            CHECK(tools_for_feature(primed, role) == std::set<int>{filament - 1});
        }
    }

    if (mode == NonplanarMode::ConformalLayers && feature_colors && mixed_nozzles && remapped) {
        config.set_deserialize_strict("seam_slope_type", "all");
        print.apply(model, config);
        const std::string scarfed = Test::gcode(print);
        CHECK(scarfed.find(";_NONPLANAR_BEGIN") != std::string::npos);
        for (const auto &[role, filament] : roles) {
            CAPTURE(role);
            CHECK(tools_for_feature(scarfed, role) == std::set<int>{filament - 1});
        }
    }

}

TEST_CASE("Unsupported non-planar feature filament combinations are rejected", "[Nonplanar][NonplanarTools]")
{
    const bool support = GENERATE(false, true);
    BundledHeads heads;
    auto config = multifilament_config(2, {
        {"nozzle_diameter", "0.4,0.4"}, {"printer_extruder_id", "1,2"},
        {"printer_extruder_variant", "Direct Drive Standard,Direct Drive Standard"},
        {"extruder_printable_height", "0,0"}, {"filament_map_mode", "Manual"}, {"filament_map", "1,2"},
        {"single_extruder_multi_material", support ? 0 : 1}, {"enable_support", support ? 1 : 0},
        {"layer_change_gcode", "G92 E0"},
        {"inner_wall_filament_id", "2"}, {"nonplanar_enabled", "1"},
        {"nonplanar_mode", "auto"}, {"nonplanar_head", "test-cone30"}
    });
    if (!support)
        config.set_deserialize_strict({{"nozzle_diameter", "0.4"}, {"printer_extruder_id", "1"},
            {"printer_extruder_variant", "Direct Drive Standard"}, {"extruder_printable_height", "0"}, {"filament_map", "1,1"}});
    size_flush_to_nozzles(config);
    Print print;
    Model model;
    init_print({cube(10)}, print, model, config);
    const auto rejected = print.validate().string;
    CAPTURE(support, rejected);
    CHECK_THAT(rejected, Catch::Matchers::ContainsSubstring("feature filaments"));
    config.set_key_value("nonplanar_enabled", new ConfigOptionBool(false));
    print.apply(model, config);
    const auto planar_error = print.validate().string;
    CAPTURE(planar_error);
    CHECK(planar_error.empty());
}

TEST_CASE("Rotary and multiplanar modes export configured control parts", "[Nonplanar][NonplanarRotaryModes]")
{
    const auto mode = GENERATE(NonplanarMode::Multiplanar, NonplanarMode::Field, NonplanarMode::OneShot);
    BundledHeads heads;
    std::string rotary_head = cone30_head_json();
    rotary_head.replace(rotary_head.find("test-cone30"), std::string("test-cone30").size(), "test-rotary-cone30");
    const std::string allowance = "\"allowance_height\": 0.1";
    rotary_head.replace(rotary_head.find(allowance), allowance.size(), "\"allowance_height\": 1.0");
    std::ofstream((heads.user_dir / "nonplanar" / "heads" / "test-rotary-cone30.json").string()) << rotary_head;
    HeadLibrary::instance().reload();
    DynamicPrintConfig config = mk4_config(3, "test-rotary-cone30", "none");
    config.set_key_value("nonplanar_mode", new ConfigOptionEnum<NonplanarMode>(mode));
    config.set_deserialize_strict({ { "nonplanar_kinematics", "table_bc" }, { "rotary_tool_length", "60" },
                                    { "rotary_inverse_time_feed", "1" },
                                    { "multiplanar_max_planes", "1" }, { "nonplanar_oneshot_routes", "0" },
                                    { "nonplanar_max_tilt", "30" }, { "nonplanar_surface_resolution", "0.3" } });
    CAPTURE(config.opt_serialize("nonplanar_mode"));
    // Keep the mode-wiring smoke test separate from curved geometry and route-search benchmarks.
    TriangleMesh mesh = Test::cube(10.);
    Print print;
    Model model;
    init_print({mesh}, print, model, config);
    const StringObjectException error = print.validate();
    INFO(error.string);
    REQUIRE(error.string.empty());
    const char *trace_env = std::getenv("ORCA_TEST_ROTARY_TRACE");
    const std::string trace_path = trace_env != nullptr ? trace_env : "";
    const std::string mode_name = config.opt_serialize("nonplanar_mode");
    const auto trace_mutex = std::make_shared<std::mutex>();
    const auto trace = [trace_path, mode_name, trace_mutex](const std::string &message) {
        if (!trace_path.empty()) {
            std::lock_guard<std::mutex> lock(*trace_mutex);
            std::ofstream(trace_path, std::ios::app) << mode_name << ": " << message << std::endl;
        }
    };
    trace("processing");
    if (!trace_path.empty()) {
        print.set_status_callback([trace](const PrintBase::SlicingStatus &status) { trace(status.text); });
        print.process();
    }
    trace("exporting");
    const std::string gcode = Test::gcode(print);
    trace("completed");
    CHECK(gcode.find("G1 X") != std::string::npos);
    CHECK(gcode.find(" E") != std::string::npos);
}

TEST_CASE("Curved patch projection preserves distinct surfaces with matching bounds", "[Nonplanar][NonplanarProjection]")
{
    auto config = DynamicPrintConfig::full_print_config();
    config.set_deserialize_strict({{"nonplanar_enabled", false}, {"layer_height", 0.2},
                                   {"initial_layer_print_height", 0.2}, {"nonplanar_curved_max_angle", 30.}});
    Print print;
    init_and_process_print({TriangleMesh(its_make_cube(20., 20., 2.))}, print, config);
    LayerRegion &region = *print.objects().front()->layers().back()->regions().front();
    region.perimeters.clear();
    region.fills.clear();
    region.thin_fills.clear();

    auto patch = [](int id, facet_vertex a, facet_vertex b, facet_vertex c) {
        NonplanarFacet facet;
        facet.vertex[0] = a;
        facet.vertex[1] = b;
        facet.vertex[2] = c;
        const float nz = 1.f / std::sqrt(1.01f);
        facet.normal = {-0.1f * nz, 0.f, nz};
        for (int &neighbour : facet.neighbor) neighbour = -1;
        facet.calculate_stats();
        std::map<int, NonplanarFacet> mesh{{id, facet}};
        NonplanarSurface surface(mesh);
        surface.stable_id = id;
        surface.volume = 0;
        return surface;
    };
    // The two triangular patches have the same XYZ bounds, but each owns a
    // different half of the roof. Paths retain the corresponding stable ID.
    const auto first = patch(11, {0.f, 0.f, 1.f}, {10.f, 0.f, 2.f}, {10.f, 10.f, 2.f});
    const auto second = patch(12, {0.f, 0.f, 1.f}, {10.f, 10.f, 2.f}, {0.f, 10.f, 1.f});
    region.append_nonplanar_surface(first);
    region.append_nonplanar_surface(second);
    region.append_nonplanar_surface(first);
    REQUIRE(region.nonplanar_surfaces().size() == 2);

    auto path = std::make_unique<ExtrusionPath>(erTopSolidInfill, 0.08, 0.4f, 0.2f);
    path->polyline.points = {Point3(scaled<coord_t>(2.), scaled<coord_t>(8.), coord_t(0)),
                             Point3(scaled<coord_t>(3.), scaled<coord_t>(9.), coord_t(0))};
    path->nonplanar_source = true;
    path->source_surface_id = second.stable_id;
    path->source_path_id = 1;
    path->source_layer_id = region.layer()->id();
    path->distance_to_top = 0.16f;
    auto group = std::make_unique<ExtrusionEntityCollection>();
    group->entities.push_back(path.release());
    region.fills.entities.push_back(group.release());

    REQUIRE_NOTHROW(region.project_nonplanar_surfaces());
    REQUIRE(region.fills.entities.size() == 1);
    const auto *projected = dynamic_cast<const ExtrusionEntityCollection *>(region.fills.entities.front());
    REQUIRE(projected != nullptr);
    REQUIRE(projected->entities.size() == 1);
    const auto *road = dynamic_cast<const ExtrusionPath *>(projected->entities.front());
    REQUIRE(road != nullptr);
    CHECK(road->source_surface_id == second.stable_id);
    REQUIRE(road->polyline.points.size() == 2);
    CHECK_THAT(unscale<double>(road->polyline.points.front().z()), WithinAbs(1.04, 1e-5));
    CHECK_THAT(unscale<double>(road->polyline.points.back().z()), WithinAbs(1.14, 1e-5));
}

TEST_CASE("Configured non-planar project exports a contained prime tower", "[.][NonplanarUserProject]")
{
    const char *input = std::getenv("ORCA_TEST_NONPLANAR_PROJECT");
    REQUIRE(input != nullptr);
    BundledHeads heads;
    ScopedSlic3rTemporaryDir backup_dir("nonplanar_project");
    Model model;
    model.set_backup_path(backup_dir.string());
    DynamicPrintConfig config = DynamicPrintConfig::full_print_config();
    ConfigSubstitutionContext substitutions{ForwardCompatibilitySubstitutionRule::Enable};
    PlateDataPtrs plates;
    std::vector<Preset *> presets;
    bool bbl = false, orca = false;
    Semver version;
    const bool loaded = load_bbs_3mf(input, &config, &substitutions, &model, &plates, &presets, &bbl, &orca, &version,
                                   nullptr, LoadStrategy::LoadModel | LoadStrategy::LoadConfig);
    release_PlateData_list(plates);
    for (Preset *preset : presets) delete preset;
    REQUIRE(loaded);
    REQUIRE_FALSE(model.objects.empty());
    const char *head_override = std::getenv("ORCA_TEST_NONPLANAR_HEAD");
    if (head_override) {
        config.set_key_value("nonplanar_head", new ConfigOptionString(head_override));
        config.set_key_value("nonplanar_head_snapshot", new ConfigOptionString(""));
    }
    if (const char *check = std::getenv("ORCA_TEST_NONPLANAR_COLLISION_CHECK"))
        config.set_deserialize_strict("nonplanar_collision_check", check);
    if (std::getenv("ORCA_TEST_NONPLANAR_IGNORE_DUCT"))
        config.set_key_value("nonplanar_ignore_duct", new ConfigOptionBool(true));
    if (const char *tolerance = std::getenv("ORCA_TEST_NONPLANAR_COLLISION_TOLERANCE"))
        config.set_deserialize_strict("nonplanar_collision_tolerance", tolerance);
    const bool single_color = std::getenv("ORCA_TEST_NONPLANAR_SINGLE_COLOR") != nullptr;
    if (single_color)
        for (const char *key : {"outer_wall_filament_id", "inner_wall_filament_id", "sparse_infill_filament_id",
                               "internal_solid_filament_id", "top_surface_filament_id", "bottom_surface_filament_id"})
            config.set_key_value(key, new ConfigOptionInt(0));
    Print print;
    print.set_status_silent();
    print.apply(model, config);
    const auto validation = print.validate();
    INFO(validation.string);
    REQUIRE(validation.string.empty());
    const auto worker = boost::this_thread::get_id();
    std::atomic<size_t> external_stops{0};
    size_t worker_invalidations = 0;
    const auto stop = worker_invalidation_callback(worker, [&] { ++external_stops; print.cancel(); });
    print.set_cancel_callback([&, stop] {
        if (boost::this_thread::get_id() == worker) ++worker_invalidations;
        stop();
    });
    ScopeGuard clear_callback([&print] { print.set_cancel_callback([] {}); });
    std::string gcode;
    GCodeProcessorResult preview;
    std::string export_error;
    try { gcode = Test::gcode(print, &preview); }
    catch (const std::exception &error) { export_error = error.what(); }
    if (const char *output = std::getenv("ORCA_TEST_NONPLANAR_PROJECT_OUTPUT")) {
        std::ofstream layers(std::string(output) + ".layers.csv");
        layers << "z,tower_z,height,has_tower,has_object,tools\n";
        for (const auto &lt : print.wipe_tower_data().tool_ordering.layer_tools()) {
            layers << lt.print_z << ',' << lt.wipe_tower_print_z << ',' << lt.wipe_tower_layer_height << ','
                   << lt.has_wipe_tower << ',' << lt.has_object << ',';
            for (unsigned tool : lt.extruders) layers << tool << ';';
            layers << '\n';
        }
        const auto &tower = print.wipe_tower_data();
        std::ofstream metrics(std::string(output) + ".metrics.txt");
        metrics << "width=" << tower.width << "\ndepth=" << tower.depth << "\nheight=" << tower.height
                << "\nbrim=" << tower.brim_width << "\nhead_hits=" << preview.clearance_report.hit_moves
                << "\nmachine_hits=" << preview.clearance_report.machine_hit_moves
                << "\ncurved=" << (gcode.find(";_NONPLANAR_BEGIN") != std::string::npos)
                << "\nworker_invalidations=" << worker_invalidations << "\nexternal_stops=" << external_stops.load()
                << "\nerror=" << export_error << '\n';
    }
    CHECK(external_stops.load() == 0);
    CHECK_FALSE(print.canceled());
    if (config.opt_string("nonplanar_head") == "generic-conservative" && config.opt_serialize("nonplanar_collision_check") != "off")
        CHECK(worker_invalidations > 0);
    if (std::getenv("ORCA_TEST_NONPLANAR_EXPECT_CURVED"))
        CHECK(gcode.find(";_NONPLANAR_BEGIN") != std::string::npos);
    const auto *object = print.objects().front();
    const double nominal_layers = std::ceil(unscale<double>(object->size().z()) / object->config().layer_height.value);
    CHECK(object->layers().size() <= 3 * nominal_layers + 3);
    if (gcode.find(";_NONPLANAR_BEGIN") != std::string::npos) {
        // Curved walls must survive native optimization across the object's
        // height. A planar base alone is not evidence of feature support.
        for (ExtrusionRole role : {erExternalPerimeter, erPerimeter}) {
            double min_z = std::numeric_limits<double>::infinity();
            double max_z = -std::numeric_limits<double>::infinity();
            for (const auto &move : preview.moves)
                if (move.type == EMoveType::Extrude && move.extrusion_role == role && preview.state(move).nonplanar_patch >= 0) {
                    min_z = std::min(min_z, double(move.position.z()));
                    max_z = std::max(max_z, double(move.position.z()));
                }
            CAPTURE(int(role), min_z, max_z);
            CHECK(max_z - min_z >= 0.5 * unscale<double>(object->size().z()));
        }
    }
    CAPTURE(export_error);
    REQUIRE(export_error.empty());
    CHECK(tools_for_feature(gcode, "Outer wall") == std::set<int>{std::max(1, config.option<ConfigOptionInt>("outer_wall_filament_id")->value) - 1});
    CHECK(tools_for_feature(gcode, "Sparse infill") == std::set<int>{std::max(1, config.option<ConfigOptionInt>("sparse_infill_filament_id")->value) - 1});
    CHECK(tools_for_feature(gcode, "Top surface") == std::set<int>{std::max(1, config.option<ConfigOptionInt>("top_surface_filament_id")->value) - 1});
    if (const char *output = std::getenv("ORCA_TEST_NONPLANAR_PROJECT_OUTPUT"))
        std::ofstream(output) << gcode;
    if (single_color) return;
    REQUIRE(print.has_wipe_tower());
    const auto &tower = print.wipe_tower_data();
    CAPTURE(tower.width, tower.depth, tower.height, tower.brim_width);
    REQUIRE(tower.wipe_tower_mesh_data.has_value());
    Polygon footprint = tower.wipe_tower_mesh_data->bottom;
    footprint.rotate(Geometry::deg2rad(print.config().wipe_tower_rotation_angle.value));
    footprint.translate(Point::new_scale(print.config().wipe_tower_x.get_at(0), print.config().wipe_tower_y.get_at(0)));
    CHECK(diff(Polygons{footprint}, print.get_extruder_shared_printable_polygon()).empty());
}

TEST_CASE("Background slice invalidation still stops for edits from another thread", "[BackgroundCancellation]")
{
    Print print;
    Model model;
    auto config = mk4_config(3, "generic-conservative", "none");
    config.set_key_value("nonplanar_enabled", new ConfigOptionBool(false));
    init_print({cube(4)}, print, model, config);
    REQUIRE_NOTHROW(Test::gcode(print));
    std::atomic<size_t> stops{0};
    print.set_cancel_callback(worker_invalidation_callback(boost::this_thread::get_id(), [&] {
        ++stops;
        print.cancel();
    }));
    ScopeGuard clear_callback([&print] { print.set_cancel_callback([] {}); });
    config.set_key_value("layer_height", new ConfigOptionFloat(config.opt_float("layer_height") + 0.01));
    std::exception_ptr failure;
    auto editor = create_thread([&] {
        try { print.apply(model, config); }
        catch (...) { failure = std::current_exception(); }
    });
    editor.join();
    REQUIRE(failure == nullptr);
    CHECK(stops.load() > 0);
    CHECK(print.cancel_status() == PrintBase::CANCELED_BY_USER);
}
