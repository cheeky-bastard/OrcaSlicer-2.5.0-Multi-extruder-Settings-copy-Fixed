#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "libslic3r/Model.hpp"
#include "libslic3r/Nonplanar/Enabled.hpp"
#include "libslic3r/Print.hpp"
#include "libslic3r/PrintConfig.hpp"
#include "libslic3r/TriangleMesh.hpp"
#include "test_helpers.hpp"

#include <sstream>
#include <string>
#include <vector>

using namespace Slic3r;

namespace {
std::vector<std::string> motions(const std::string &gcode)
{
    std::vector<std::string> result;
    std::istringstream input(gcode);
    for (std::string line; std::getline(input, line);)
        if (line.rfind("G0 ", 0) == 0 || line.rfind("G1 ", 0) == 0 ||
            line.rfind("G2 ", 0) == 0 || line.rfind("G3 ", 0) == 0)
            result.push_back(line.substr(0, line.find(';')));
    return result;
}
}

TEST_CASE("Disabling non-planar slicing preserves planar motion with saved curved settings", "[Nonplanar][NonplanarDisabled]")
{
    const auto mode = GENERATE(NonplanarMode::Auto, NonplanarMode::Manual, NonplanarMode::NonplanarTop,
                              NonplanarMode::SmoothMorph, NonplanarMode::Slant, NonplanarMode::ConformalLayers,
                              NonplanarMode::Multiplanar, NonplanarMode::Field, NonplanarMode::OneShot, NonplanarMode::CurvedTops);
    DynamicPrintConfig normal = DynamicPrintConfig::full_print_config();
    normal.set_key_value("layer_height", new ConfigOptionFloat(0.2));
    normal.set_key_value("initial_layer_print_height", new ConfigOptionFloat(0.2));
    REQUIRE_FALSE(normal.opt_bool("nonplanar_enabled"));
    const TriangleMesh cube(make_cube(10., 10., 10.));
    const auto baseline = motions(Test::slice({cube}, normal));
    DynamicPrintConfig saved = normal;
    saved.set_key_value("nonplanar_mode", new ConfigOptionEnum<NonplanarMode>(mode));
    saved.set_key_value("nonplanar_wave", new ConfigOptionEnum<NonplanarWave>(NonplanarWave::Whole));
    saved.set_key_value("nonplanar_kinematics", new ConfigOptionEnum<RotaryLayout>(RotaryLayout::TableBC));
    CHECK(motions(Test::slice({cube}, saved)) == baseline);
    CHECK(saved.opt_enum<NonplanarMode>("nonplanar_mode") == mode);
    CHECK(saved.opt_enum<NonplanarWave>("nonplanar_wave") == NonplanarWave::Whole);
}

TEST_CASE("The non-planar off switch ignores object and part overrides without editing them", "[Nonplanar][NonplanarDisabled]")
{
    DynamicPrintConfig config = DynamicPrintConfig::full_print_config();
    Model model;
    Print print;
    Test::init_print({TriangleMesh(make_cube(10., 10., 10.))}, print, model, config);
    REQUIRE(model.objects.size() == 1);
    ModelObject &object = *model.objects.front();
    object.config.set_key_value("nonplanar_mode", new ConfigOptionEnum<NonplanarMode>(NonplanarMode::Slant));
    object.volumes.front()->config.set_key_value("nonplanar_wave", new ConfigOptionEnum<NonplanarWave>(NonplanarWave::Whole));
    object.layer_config_ranges[{0., 1.}].set_key_value("nonplanar_mode", new ConfigOptionEnum<NonplanarMode>(NonplanarMode::Manual));
    print.apply(model, config);
    REQUIRE(print.objects().size() == 1);
    CHECK(print.objects().front()->config().nonplanar_mode.value == NonplanarMode::Off);
    CHECK(object.config.get().opt_enum<NonplanarMode>("nonplanar_mode") == NonplanarMode::Slant);
    CHECK(object.volumes.front()->config.get().opt_enum<NonplanarWave>("nonplanar_wave") == NonplanarWave::Whole);
    CHECK(object.layer_config_ranges.begin()->second.get().opt_enum<NonplanarMode>("nonplanar_mode") == NonplanarMode::Manual);
    CHECK(print.model().objects.front()->id() == object.id());
    const ModelConfig snapshot = print.model().objects.front()->config;
    print.apply(model, config);
    CHECK(print.model().objects.front()->config.timestamp_matches(snapshot));
    config.set_key_value("nonplanar_enabled", new ConfigOptionBool(true));
    print.apply(model, config);
    CHECK(print.objects().front()->config().nonplanar_mode.value == NonplanarMode::Slant);
}
