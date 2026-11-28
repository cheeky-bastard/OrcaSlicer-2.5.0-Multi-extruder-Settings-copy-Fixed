#include <catch2/catch_all.hpp>
#include "libslic3r/Config.hpp"
#include <string>
#include <vector>
#include <set>
#include <cmath>
#include <algorithm>
#include <cstddef>
#include <utility>
#include <map>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers.hpp>
#include <catch2/matchers/catch_matchers_vector.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/catch_approx.hpp>
#include "libslic3r/PrintConfig.hpp"
#include "slic3r/GUI/ProcessSettingsSync.hpp"
#include "libslic3r/Preset.hpp"
#include "libslic3r/ParameterUtils.hpp"
#include "libslic3r/ProcessSettings.hpp"

using namespace Slic3r;

namespace {

// A 2-extruder printer whose second extruder holds both a Standard and a High Flow nozzle
// (nozzle_volume_type Hybrid), described by extruder_nozzle_stats. The variant lists carry one
// column per (extruder x volume type) as composed from the presets.
DynamicPrintConfig make_hybrid_printer_config()
{
    DynamicPrintConfig config;
    config.option<ConfigOptionStrings>("extruder_nozzle_stats", true)->values = {"Standard#1", "Standard#3|High Flow#2"};
    config.option<ConfigOptionEnumsGeneric>("extruder_type", true)->values = {etDirectDrive, etDirectDrive};
    config.option<ConfigOptionEnumsGeneric>("nozzle_volume_type", true)->values = {nvtStandard, nvtHybrid};
    config.option<ConfigOptionStrings>("extruder_variant_list", true)->values = {"Direct Drive Standard,Direct Drive High Flow",
                                                                                 "Direct Drive Standard,Direct Drive High Flow"};
    return config;
}

void add_print_variant_columns(DynamicPrintConfig &config)
{
    config.option<ConfigOptionInts>("print_extruder_id", true)->values = {1, 1, 2, 2};
    config.option<ConfigOptionStrings>("print_extruder_variant", true)->values = {"Direct Drive Standard", "Direct Drive High Flow",
                                                                                  "Direct Drive Standard", "Direct Drive High Flow"};
    config.option<ConfigOptionFloats>("outer_wall_speed", true)->values = {30., 200., 50., 500.};
}

} // namespace

TEST_CASE("Filament cooling and pressure settings follow the selected nozzle variant", "[Config][FilamentVariants]")
{
    struct Setting {
        const char *key;
        const char *standard;
        const char *high_flow;
    };
    const Setting settings[] = {
        {"enable_pressure_advance", "0", "1"},
        {"pressure_advance", "0.04", "0.02"},
        {"fan_min_speed", "15", "10"},
        {"fan_max_speed", "15", "60"},
        {"additional_cooling_fan_speed", "70", "0"},
        {"filament_minimal_purge_on_wipe_tower", "0", "15"},
        {"filament_multitool_ramming", "0", "1"},
        {"filament_multitool_ramming_volume", "0", "5"},
        {"filament_multitool_ramming_flow", "10", "30"},
        {"nozzle_temperature_range_low", "190", "210"},
        {"nozzle_temperature_range_high", "255", "280"},
    };
    const int variant_index = GENERATE(0, 1, 2, 3);
    const bool load_preset = GENERATE(false, true);
    const bool high_flow = variant_index % 2 != 0;
    for (const Setting &setting : settings) {
        DYNAMIC_SECTION(setting.key << " variant=" << variant_index << " loaded=" << load_preset) {
            DynamicPrintConfig printer = make_hybrid_printer_config();
            if (variant_index >= 2)
                printer.option<ConfigOptionEnumsGeneric>("extruder_type")->values[1] = etBowden;
            DynamicPrintConfig filament;
            filament.option<ConfigOptionStrings>("filament_extruder_variant", true)->values =
                {"Direct Drive Standard", "Direct Drive High Flow", "Bowden Standard", "Bowden High Flow"};
            // one value per variant of filament_extruder_variant
            const std::string values = std::string(setting.standard) + "," + setting.high_flow + "," + setting.standard + "," + setting.high_flow;
            REQUIRE(filament.option(setting.key, true)->deserialize(values));

            if (load_preset) {
                extend_default_config_length(filament, false, DynamicPrintConfig::full_print_config());
                DynamicPrintConfig expanded;
                REQUIRE(expanded.option(setting.key, true)->deserialize(values));
                REQUIRE(*filament.option(setting.key) == *expanded.option(setting.key));
            }

            std::vector<std::vector<NozzleVolumeType>> nozzle_types;
            const int count = printer.get_extruder_nozzle_volume_count(2, nozzle_types);
            filament.update_values_to_printer_extruders(printer, 2, count, nozzle_types,
                filament_options_with_variant, "", "filament_extruder_variant", 1, 2,
                high_flow ? nvtHighFlow : nvtStandard);

            DynamicPrintConfig expected;
            REQUIRE(expected.option(setting.key, true)->deserialize(high_flow ? setting.high_flow : setting.standard));
            REQUIRE(*filament.option(setting.key) == *expected.option(setting.key));
        }
    }
}

TEST_CASE("apply_override fills nil entries from the 0-based default index", "[Config]")
{
    ConfigOptionFloats machine({10., 20., 30.});
    ConfigOptionFloatsNullable filament;
    filament.values = {ConfigOptionFloatsNullable::nil_value(), 42.};

    SECTION("a nil entry picks the slot addressed by its 0-based index") {
        std::vector<int> slot_index{2, 0};
        ConfigOptionFloats resolved(machine);
        REQUIRE(resolved.apply_override(&filament, slot_index));
        REQUIRE(resolved.values == std::vector<double>({30., 42.}));
    }

    SECTION("an index past the machine slots keeps the slot's own value") {
        std::vector<int> slot_index{5, 0};
        ConfigOptionFloats resolved(machine);
        REQUIRE(resolved.apply_override(&filament, slot_index));
        REQUIRE(resolved.values == std::vector<double>({10., 42.}));
    }

    SECTION("a negative index (unresolved slot) keeps the slot's own value") {
        ConfigOptionFloatsNullable all_nil;
        all_nil.values = {ConfigOptionFloatsNullable::nil_value(), ConfigOptionFloatsNullable::nil_value(),
                          ConfigOptionFloatsNullable::nil_value()};
        std::vector<int> slot_index{2, -1, 0};
        ConfigOptionFloats resolved(machine);
        REQUIRE(!resolved.apply_override(&all_nil, slot_index));
        REQUIRE(resolved.values == std::vector<double>({30., 20., 10.}));
    }

    SECTION("all-nil overrides keyed by unresolved slots leave the machine values intact") {
        // The failed-lookup map a degenerate print_extruder_id used to produce; the negative
        // slots must not collapse the machine array to its first value.
        ConfigOptionFloats per_extruder({100., 70., 70., 70., 100.});
        ConfigOptionFloatsNullable all_nil;
        all_nil.values.assign(5, ConfigOptionFloatsNullable::nil_value());
        std::vector<int> slot_index{0, -1, -1, -1, 0};
        ConfigOptionFloats resolved(per_extruder);
        REQUIRE(!resolved.apply_override(&all_nil, slot_index));
        REQUIRE(resolved.values == std::vector<double>({100., 70., 70., 70., 100.}));
    }
}

TEST_CASE("support_different_extruders is true only when the printer defines more than one variant column", "[Config]")
{
    int extruder_count = 0;

    SECTION("a non-Bambu dual-nozzle printer with one variant column reports false") {
        DynamicPrintConfig config;
        config.option<ConfigOptionFloats>("nozzle_diameter", true)->values = {0.4, 0.4};
        // Both extruders resolve to the same default variant, so there is only one column.
        config.option<ConfigOptionStrings>("extruder_variant_list", true)->values = {"Direct Drive Standard",
                                                                                     "Direct Drive Standard"};
        REQUIRE(config.support_different_extruders(extruder_count) == false);
        REQUIRE(extruder_count == 2);
    }

    SECTION("a Bambu H2D-style printer with distinct variants reports true") {
        DynamicPrintConfig config;
        config.option<ConfigOptionFloats>("nozzle_diameter", true)->values = {0.4, 0.4};
        config.option<ConfigOptionStrings>("extruder_variant_list", true)->values = {
            "Direct Drive Standard,Direct Drive High Flow",
            "Direct Drive Standard,Direct Drive High Flow,Direct Drive TPU High Flow"};
        REQUIRE(config.support_different_extruders(extruder_count) == true);
        REQUIRE(extruder_count == 2);
    }

    SECTION("a many-toolhead printer that never opts into variants reports false") {
        // A Snapmaker U1 has four identical toolheads and never defines extruder_variant_list,
        // so the config falls back to a single default variant token.
        DynamicPrintConfig config;
        config.option<ConfigOptionFloats>("nozzle_diameter", true)->values = {0.4, 0.4, 0.4, 0.4};
        REQUIRE(config.support_different_extruders(extruder_count) == false);
        REQUIRE(extruder_count == 4);
    }
}

TEST_CASE("get_config_index_base resolves (volume type, extruder type, id) to a slot", "[Config]")
{
    const std::vector<std::string> variant_list = {"Direct Drive Standard", "Direct Drive High Flow",
                                                   "Direct Drive Standard", "Direct Drive High Flow"};
    const std::vector<int> variant_ids = {1, 1, 2, 2};

    SECTION("a matching (variant, id) pair yields its slot") {
        REQUIRE(get_config_index_base(nvtStandard, etDirectDrive, 1, variant_list, variant_ids) == 0);
        REQUIRE(get_config_index_base(nvtHighFlow, etDirectDrive, 1, variant_list, variant_ids) == 1);
        REQUIRE(get_config_index_base(nvtStandard, etDirectDrive, 2, variant_list, variant_ids) == 2);
        REQUIRE(get_config_index_base(nvtHighFlow, etDirectDrive, 2, variant_list, variant_ids) == 3);
    }

    SECTION("no matching variant falls back to the id's first variant") {
        REQUIRE(get_config_index_base(nvtStandard, etBowden, 1, variant_list, variant_ids) == 0);
        REQUIRE(get_config_index_base(nvtStandard, etBowden, 2, variant_list, variant_ids) == 2);
    }

    SECTION("an id without any variant falls back to variant index 0") {
        REQUIRE(get_config_index_base(nvtStandard, etDirectDrive, 3, variant_list, variant_ids) == 0);
    }

    SECTION("Hybrid is not a preset variant string and falls back to the id's first variant") {
        REQUIRE(get_config_index_base(nvtHybrid, etDirectDrive, 2, variant_list, variant_ids) == 2);
    }

    SECTION("a filament without a High Flow variant keeps its own variant, not the first filament's") {
        // filament 1 defines Standard and High Flow, filament 2 only Standard
        const std::vector<std::string> mixed_list = {"Direct Drive Standard", "Direct Drive High Flow", "Direct Drive Standard"};
        const std::vector<int>         mixed_ids  = {1, 1, 2};
        REQUIRE(get_config_index_base(nvtHighFlow, etDirectDrive, 1, mixed_list, mixed_ids) == 1);
        REQUIRE(get_config_index_base(nvtHighFlow, etDirectDrive, 2, mixed_list, mixed_ids) == 2);
    }
}

TEST_CASE("support interface pattern registry includes spiral inset", "[Config]")
{
    const auto &values = ConfigOptionEnum<SupportMaterialInterfacePattern>::get_enum_values();
    REQUIRE(values.at("spiralinset") == SupportMaterialInterfacePattern::smipSpiralInset);
}

TEST_CASE("get_extruder_nozzle_volume_count reads the per-extruder volume-type layout", "[Config]")
{
    std::vector<std::vector<NozzleVolumeType>> nozzle_volume_types;

    SECTION("absent stats fall back to one slot per extruder") {
        DynamicPrintConfig config;
        REQUIRE(config.get_extruder_nozzle_volume_count(2, nozzle_volume_types) == 2);
        REQUIRE(nozzle_volume_types.size() == 2);
        REQUIRE(nozzle_volume_types[0].empty());
        REQUIRE(nozzle_volume_types[1].empty());
    }

    SECTION("stats sized differently from the extruder count are ignored") {
        DynamicPrintConfig config;
        config.option<ConfigOptionStrings>("extruder_nozzle_stats", true)->values = {"Standard#1"};
        REQUIRE(config.get_extruder_nozzle_volume_count(2, nozzle_volume_types) == 2);
        REQUIRE(nozzle_volume_types[0].empty());
        REQUIRE(nozzle_volume_types[1].empty());
    }

    SECTION("single volume type per extruder counts one slot each") {
        DynamicPrintConfig config;
        config.option<ConfigOptionStrings>("extruder_nozzle_stats", true)->values = {"Standard#1", "High Flow#1"};
        REQUIRE(config.get_extruder_nozzle_volume_count(2, nozzle_volume_types) == 2);
        REQUIRE(nozzle_volume_types[0] == std::vector<NozzleVolumeType>{nvtStandard});
        REQUIRE(nozzle_volume_types[1] == std::vector<NozzleVolumeType>{nvtHighFlow});
    }

    SECTION("a mixed-nozzle extruder contributes one slot per volume type, ascending enum order") {
        DynamicPrintConfig config;
        // list High Flow first in the token string: parsing must still order Standard before High Flow
        config.option<ConfigOptionStrings>("extruder_nozzle_stats", true)->values = {"Standard#3", "High Flow#3|Standard#3"};
        REQUIRE(config.get_extruder_nozzle_volume_count(2, nozzle_volume_types) == 3);
        REQUIRE(nozzle_volume_types[0] == std::vector<NozzleVolumeType>{nvtStandard});
        REQUIRE(nozzle_volume_types[1] == std::vector<NozzleVolumeType>({nvtStandard, nvtHighFlow}));
    }
}

TEST_CASE("update_values_to_printer_extruders expands one slot per (extruder x volume type)", "[Config]")
{
    SECTION("Hybrid extruder yields three slots, extruder-ascending then volume-ascending") {
        DynamicPrintConfig config = make_hybrid_printer_config();
        add_print_variant_columns(config);

        std::vector<std::vector<NozzleVolumeType>> nozzle_volume_types;
        int extruder_count = 2;
        int count = config.get_extruder_nozzle_volume_count(extruder_count, nozzle_volume_types);
        REQUIRE(count == 3);

        std::vector<int> variant_index = config.update_values_to_printer_extruders(config, extruder_count, count, nozzle_volume_types,
            print_options_with_variant, "print_extruder_id", "print_extruder_variant");

        REQUIRE(variant_index == std::vector<int>({0, 2, 3}));
        REQUIRE(config.option<ConfigOptionFloats>("outer_wall_speed")->values == std::vector<double>({30., 50., 500.}));
        REQUIRE(config.option<ConfigOptionInts>("print_extruder_id")->values == std::vector<int>({1, 2, 2}));
        REQUIRE(config.option<ConfigOptionStrings>("print_extruder_variant")->values ==
                std::vector<std::string>({"Direct Drive Standard", "Direct Drive Standard", "Direct Drive High Flow"}));
    }

    SECTION("stride-2 options keep (normal, silent) pairs together per slot") {
        DynamicPrintConfig config = make_hybrid_printer_config();
        config.option<ConfigOptionInts>("printer_extruder_id", true)->values = {1, 1, 2, 2};
        config.option<ConfigOptionStrings>("printer_extruder_variant", true)->values = {"Direct Drive Standard", "Direct Drive High Flow",
                                                                                        "Direct Drive Standard", "Direct Drive High Flow"};
        config.option<ConfigOptionFloats>("machine_max_speed_x", true)->values = {100., 50., 110., 55., 120., 60., 130., 65.};

        std::vector<std::vector<NozzleVolumeType>> nozzle_volume_types;
        int extruder_count = 2;
        int count = config.get_extruder_nozzle_volume_count(extruder_count, nozzle_volume_types);

        std::vector<int> variant_index = config.update_values_to_printer_extruders(config, extruder_count, count, nozzle_volume_types,
            printer_options_with_variant_2, "printer_extruder_id", "printer_extruder_variant", 2);

        REQUIRE(variant_index == std::vector<int>({0, 2, 3}));
        REQUIRE(config.option<ConfigOptionFloats>("machine_max_speed_x")->values ==
                std::vector<double>({100., 50., 120., 60., 130., 65.}));
    }

    SECTION("single-slot expansion on a Hybrid extruder resolves via the filament volume type") {
        DynamicPrintConfig printer_config = make_hybrid_printer_config();

        DynamicPrintConfig filament_config;
        filament_config.option<ConfigOptionStrings>("filament_extruder_variant", true)->values = {"Direct Drive Standard", "Direct Drive High Flow"};
        filament_config.option<ConfigOptionFloats>("filament_max_volumetric_speed", true)->values = {12., 20.};

        std::vector<std::vector<NozzleVolumeType>> nozzle_volume_types;
        int extruder_count = 2;
        int count = printer_config.get_extruder_nozzle_volume_count(extruder_count, nozzle_volume_types);

        SECTION("default filament volume type selects the Standard column") {
            std::vector<int> variant_index = filament_config.update_values_to_printer_extruders(printer_config, extruder_count, count,
                nozzle_volume_types, filament_options_with_variant, "", "filament_extruder_variant", 1, 2);
            REQUIRE(variant_index == std::vector<int>({0}));
            REQUIRE(filament_config.option<ConfigOptionFloats>("filament_max_volumetric_speed")->values == std::vector<double>({12.}));
        }

        SECTION("a High Flow filament volume type selects the High Flow column") {
            std::vector<int> variant_index = filament_config.update_values_to_printer_extruders(printer_config, extruder_count, count,
                nozzle_volume_types, filament_options_with_variant, "", "filament_extruder_variant", 1, 2, nvtHighFlow);
            REQUIRE(variant_index == std::vector<int>({1}));
            REQUIRE(filament_config.option<ConfigOptionFloats>("filament_max_volumetric_speed")->values == std::vector<double>({20.}));
        }
    }

    SECTION("an extruder without per-type stats does not overrun the slot table when another is Hybrid") {
        DynamicPrintConfig config;
        // e0 carries no per-type stats (empty entry), so the summed volume-type count (2) does
        // not exceed the extruder count even though the Hybrid e1 emits one slot per volume type.
        config.option<ConfigOptionStrings>("extruder_nozzle_stats", true)->values = {"", "Standard#3|High Flow#3"};
        config.option<ConfigOptionEnumsGeneric>("extruder_type", true)->values = {etDirectDrive, etDirectDrive};
        config.option<ConfigOptionEnumsGeneric>("nozzle_volume_type", true)->values = {nvtStandard, nvtHybrid};
        config.option<ConfigOptionStrings>("extruder_variant_list", true)->values = {"Direct Drive Standard,Direct Drive High Flow",
                                                                                     "Direct Drive Standard,Direct Drive High Flow"};
        add_print_variant_columns(config);

        std::vector<std::vector<NozzleVolumeType>> nozzle_volume_types;
        int extruder_count = 2;
        int count = config.get_extruder_nozzle_volume_count(extruder_count, nozzle_volume_types);
        REQUIRE(count == 2);
        REQUIRE(nozzle_volume_types[0].empty());

        std::vector<int> variant_index = config.update_values_to_printer_extruders(config, extruder_count, count, nozzle_volume_types,
            print_options_with_variant, "print_extruder_id", "print_extruder_variant");

        // e0 resolves by its configured type; the Hybrid e1 emits one slot per stats volume type
        REQUIRE(variant_index == std::vector<int>({0, 2, 3}));
        REQUIRE(config.option<ConfigOptionFloats>("outer_wall_speed")->values == std::vector<double>({30., 50., 500.}));
    }

    SECTION("without Hybrid or extra slots the expansion matches the per-extruder resolution") {
        DynamicPrintConfig config;
        config.option<ConfigOptionEnumsGeneric>("extruder_type", true)->values = {etDirectDrive, etDirectDrive};
        config.option<ConfigOptionEnumsGeneric>("nozzle_volume_type", true)->values = {nvtStandard, nvtHighFlow};
        config.option<ConfigOptionStrings>("extruder_variant_list", true)->values = {"Direct Drive Standard,Direct Drive High Flow",
                                                                                     "Direct Drive Standard,Direct Drive High Flow"};
        add_print_variant_columns(config);

        // compute what the per-extruder loop resolves directly, before the arrays are rewritten
        std::vector<int> expected_index;
        for (int e_index = 0; e_index < 2; e_index++)
            expected_index.push_back(config.get_index_for_extruder(e_index + 1, "print_extruder_id", etDirectDrive,
                e_index == 0 ? nvtStandard : nvtHighFlow, "print_extruder_variant"));
        REQUIRE(expected_index == std::vector<int>({0, 3}));

        std::vector<std::vector<NozzleVolumeType>> nozzle_volume_types;
        int extruder_count = 2;
        int count = config.get_extruder_nozzle_volume_count(extruder_count, nozzle_volume_types);
        REQUIRE(count == 2);

        std::vector<int> variant_index = config.update_values_to_printer_extruders(config, extruder_count, count, nozzle_volume_types,
            print_options_with_variant, "print_extruder_id", "print_extruder_variant");

        REQUIRE(variant_index == expected_index);
        REQUIRE(config.option<ConfigOptionFloats>("outer_wall_speed")->values == std::vector<double>({30., 500.}));
    }
}

TEST_CASE("update_values_to_printer_extruders synthesizes degenerate process variant columns", "[Config]")
{
    // Non-BBL process presets and 3mf project configs keep the length-1 defaults for
    // print_extruder_id/print_extruder_variant; only BBL system presets ship full-width columns.
    auto add_degenerate_print_columns = [](DynamicPrintConfig &config) {
        config.option<ConfigOptionInts>("print_extruder_id", true)->values = {1};
        config.option<ConfigOptionStrings>("print_extruder_variant", true)->values = {"Direct Drive Standard"};
        config.option<ConfigOptionFloats>("outer_wall_speed", true)->values = {30.};
    };

    SECTION("a single-column pair on a multi-extruder machine expands to one column per extruder") {
        DynamicPrintConfig config;
        config.option<ConfigOptionEnumsGeneric>("extruder_type", true)->values = {etDirectDrive, etDirectDrive};
        config.option<ConfigOptionEnumsGeneric>("nozzle_volume_type", true)->values = {nvtStandard, nvtStandard};
        config.option<ConfigOptionStrings>("extruder_variant_list", true)->values = {"Direct Drive Standard", "Direct Drive Standard"};
        add_degenerate_print_columns(config);

        std::vector<std::vector<NozzleVolumeType>> nozzle_volume_types;
        int extruder_count = 2;
        int count = config.get_extruder_nozzle_volume_count(extruder_count, nozzle_volume_types);

        std::vector<int> variant_index = config.update_values_to_printer_extruders(config, extruder_count, count, nozzle_volume_types,
            print_options_with_variant, "print_extruder_id", "print_extruder_variant");

        REQUIRE(variant_index == std::vector<int>({0, 1}));
        REQUIRE(config.option<ConfigOptionInts>("print_extruder_id")->values == std::vector<int>({1, 2}));
        REQUIRE(config.option<ConfigOptionStrings>("print_extruder_variant")->values ==
                std::vector<std::string>({"Direct Drive Standard", "Direct Drive Standard"}));
        // width-1 data arrays replicate their only column into every slot
        REQUIRE(config.option<ConfigOptionFloats>("outer_wall_speed")->values == std::vector<double>({30., 30.}));
    }

    SECTION("a multi-variant list synthesizes one column per (extruder x variant)") {
        DynamicPrintConfig config = make_hybrid_printer_config();
        add_degenerate_print_columns(config);

        std::vector<std::vector<NozzleVolumeType>> nozzle_volume_types;
        int extruder_count = 2;
        int count = config.get_extruder_nozzle_volume_count(extruder_count, nozzle_volume_types);
        REQUIRE(count == 3);

        std::vector<int> variant_index = config.update_values_to_printer_extruders(config, extruder_count, count, nozzle_volume_types,
            print_options_with_variant, "print_extruder_id", "print_extruder_variant");

        // same slot resolution as the explicit BBL-style 4-column layout
        REQUIRE(variant_index == std::vector<int>({0, 2, 3}));
        REQUIRE(config.option<ConfigOptionInts>("print_extruder_id")->values == std::vector<int>({1, 2, 2}));
        REQUIRE(config.option<ConfigOptionStrings>("print_extruder_variant")->values ==
                std::vector<std::string>({"Direct Drive Standard", "Direct Drive Standard", "Direct Drive High Flow"}));
        REQUIRE(config.option<ConfigOptionFloats>("outer_wall_speed")->values == std::vector<double>({30., 30., 30.}));
    }

    SECTION("a single-extruder single-column layout is not treated as degenerate") {
        DynamicPrintConfig config;
        config.option<ConfigOptionEnumsGeneric>("extruder_type", true)->values = {etDirectDrive};
        config.option<ConfigOptionEnumsGeneric>("nozzle_volume_type", true)->values = {nvtStandard};
        config.option<ConfigOptionStrings>("extruder_variant_list", true)->values = {"Direct Drive Standard"};
        add_degenerate_print_columns(config);

        std::vector<std::vector<NozzleVolumeType>> nozzle_volume_types;
        int extruder_count = 1;
        int count = config.get_extruder_nozzle_volume_count(extruder_count, nozzle_volume_types);

        config.update_values_to_printer_extruders(config, extruder_count, count, nozzle_volume_types,
            print_options_with_variant, "print_extruder_id", "print_extruder_variant");

        REQUIRE(config.option<ConfigOptionInts>("print_extruder_id")->values == std::vector<int>({1}));
        REQUIRE(config.option<ConfigOptionFloats>("outer_wall_speed")->values == std::vector<double>({30.}));
    }

    SECTION("a second expansion leaves the synthesized layout unchanged") {
        DynamicPrintConfig config;
        config.option<ConfigOptionEnumsGeneric>("extruder_type", true)->values = {etDirectDrive, etDirectDrive};
        config.option<ConfigOptionEnumsGeneric>("nozzle_volume_type", true)->values = {nvtStandard, nvtStandard};
        config.option<ConfigOptionStrings>("extruder_variant_list", true)->values = {"Direct Drive Standard", "Direct Drive Standard"};
        add_degenerate_print_columns(config);

        std::vector<std::vector<NozzleVolumeType>> nozzle_volume_types;
        int extruder_count = 2;
        int count = config.get_extruder_nozzle_volume_count(extruder_count, nozzle_volume_types);

        config.update_values_to_printer_extruders(config, extruder_count, count, nozzle_volume_types,
            print_options_with_variant, "print_extruder_id", "print_extruder_variant");
        DynamicPrintConfig once = config;
        config.update_values_to_printer_extruders(config, extruder_count, count, nozzle_volume_types,
            print_options_with_variant, "print_extruder_id", "print_extruder_variant");

        REQUIRE(config.option<ConfigOptionInts>("print_extruder_id")->values ==
                once.option<ConfigOptionInts>("print_extruder_id")->values);
        REQUIRE(config.option<ConfigOptionStrings>("print_extruder_variant")->values ==
                once.option<ConfigOptionStrings>("print_extruder_variant")->values);
        REQUIRE(config.option<ConfigOptionFloats>("outer_wall_speed")->values ==
                once.option<ConfigOptionFloats>("outer_wall_speed")->values);
    }
}

TEST_CASE("update_values_to_printer_extruders_for_multiple_filaments resolves per-filament slots", "[Config]")
{
    auto make_filament_arrays = [](DynamicPrintConfig &config) {
        config.option<ConfigOptionInts>("filament_self_index", true)->values = {1, 1, 2, 2};
        config.option<ConfigOptionStrings>("filament_extruder_variant", true)->values = {"Direct Drive Standard", "Direct Drive High Flow",
                                                                                         "Direct Drive Standard", "Direct Drive High Flow"};
        config.option<ConfigOptionFloats>("filament_max_volumetric_speed", true)->values = {12., 20., 13., 21.};
        config.option<ConfigOptionFloats>("fan_max_speed", true)->values = {15., 60., 20., 80.};
        config.option<ConfigOptionBools>("filament_multitool_ramming", true)->values = {false, true, false, true};
    };

    std::set<std::string> filament_keys = filament_options_with_variant;
    filament_keys.insert("filament_self_index");

    SECTION("filament_volume_map picks the concrete volume type on a Hybrid extruder") {
        DynamicPrintConfig config = make_hybrid_printer_config();
        make_filament_arrays(config);
        config.option<ConfigOptionInts>("filament_map", true)->values = {2, 2};
        config.option<ConfigOptionInts>("filament_volume_map", true)->values = {nvtStandard, nvtHighFlow};

        std::vector<std::vector<NozzleVolumeType>> nozzle_volume_types;
        int extruder_count = 2;
        int count = config.get_extruder_nozzle_volume_count(extruder_count, nozzle_volume_types);

        config.update_values_to_printer_extruders_for_multiple_filaments(config, extruder_count, count, filament_keys,
            "filament_self_index", "filament_extruder_variant");

        REQUIRE(config.option<ConfigOptionFloats>("filament_max_volumetric_speed")->values == std::vector<double>({12., 21.}));
        REQUIRE(config.option<ConfigOptionFloats>("fan_max_speed")->values == std::vector<double>({15., 80.}));
        REQUIRE(config.option<ConfigOptionBools>("filament_multitool_ramming")->values == std::vector<unsigned char>({0, 1}));
        REQUIRE(config.option<ConfigOptionStrings>("filament_extruder_variant")->values ==
                std::vector<std::string>({"Direct Drive Standard", "Direct Drive High Flow"}));
        REQUIRE(config.option<ConfigOptionInts>("filament_self_index")->values == std::vector<int>({1, 2}));
    }

    SECTION("a volume map not sized to the filament count is ignored") {
        DynamicPrintConfig config = make_hybrid_printer_config();
        make_filament_arrays(config);
        config.option<ConfigOptionInts>("filament_map", true)->values = {2, 2};
        // the registered default is a single-element vector; it must not override slot resolution
        config.option<ConfigOptionInts>("filament_volume_map", true)->values = {nvtStandard};

        std::vector<std::vector<NozzleVolumeType>> nozzle_volume_types;
        int extruder_count = 2;
        int count = config.get_extruder_nozzle_volume_count(extruder_count, nozzle_volume_types);

        config.update_values_to_printer_extruders_for_multiple_filaments(config, extruder_count, count, filament_keys,
            "filament_self_index", "filament_extruder_variant");

        // Hybrid resolves as Standard when no usable per-filament map exists
        REQUIRE(config.option<ConfigOptionFloats>("filament_max_volumetric_speed")->values == std::vector<double>({12., 13.}));
        REQUIRE(config.option<ConfigOptionInts>("filament_self_index")->values == std::vector<int>({1, 2}));
    }

    SECTION("a single-filament explicit assignment on a Hybrid extruder is honored") {
        DynamicPrintConfig config = make_hybrid_printer_config();
        config.option<ConfigOptionInts>("filament_self_index", true)->values = {1, 1};
        config.option<ConfigOptionStrings>("filament_extruder_variant", true)->values = {"Direct Drive Standard", "Direct Drive High Flow"};
        config.option<ConfigOptionFloats>("filament_max_volumetric_speed", true)->values = {12., 20.};
        config.option<ConfigOptionInts>("filament_map", true)->values = {2};
        // sized to the (single) filament count: the producers guarantee sizing, so a
        // single-filament map is as trustworthy as any other and the explicit High Flow
        // request must win over the Hybrid->Standard fallback
        config.option<ConfigOptionInts>("filament_volume_map", true)->values = {nvtHighFlow};

        std::vector<std::vector<NozzleVolumeType>> nozzle_volume_types;
        int extruder_count = 2;
        int count = config.get_extruder_nozzle_volume_count(extruder_count, nozzle_volume_types);

        config.update_values_to_printer_extruders_for_multiple_filaments(config, extruder_count, count, filament_keys,
            "filament_self_index", "filament_extruder_variant");

        REQUIRE(config.option<ConfigOptionFloats>("filament_max_volumetric_speed")->values == std::vector<double>({20.}));
        REQUIRE(config.option<ConfigOptionInts>("filament_self_index")->values == std::vector<int>({1}));
    }

    SECTION("without Hybrid or extra slots the volume map is not consulted") {
        DynamicPrintConfig config;
        config.option<ConfigOptionEnumsGeneric>("extruder_type", true)->values = {etDirectDrive, etDirectDrive};
        config.option<ConfigOptionEnumsGeneric>("nozzle_volume_type", true)->values = {nvtStandard, nvtHighFlow};
        config.option<ConfigOptionStrings>("extruder_variant_list", true)->values = {"Direct Drive Standard,Direct Drive High Flow",
                                                                                     "Direct Drive Standard,Direct Drive High Flow"};
        make_filament_arrays(config);
        config.option<ConfigOptionInts>("filament_map", true)->values = {1, 2};
        // sized to the filament count, but inert because no extruder exposes multiple volume types
        config.option<ConfigOptionInts>("filament_volume_map", true)->values = {nvtHighFlow, nvtStandard};

        std::vector<std::vector<NozzleVolumeType>> nozzle_volume_types;
        int extruder_count = 2;
        int count = config.get_extruder_nozzle_volume_count(extruder_count, nozzle_volume_types);
        REQUIRE(count == 2);

        config.update_values_to_printer_extruders_for_multiple_filaments(config, extruder_count, count, filament_keys,
            "filament_self_index", "filament_extruder_variant");

        // filament 1 keeps its extruder's Standard column, filament 2 its extruder's High Flow column
        REQUIRE(config.option<ConfigOptionFloats>("filament_max_volumetric_speed")->values == std::vector<double>({12., 21.}));
        REQUIRE(config.option<ConfigOptionInts>("filament_self_index")->values == std::vector<int>({1, 2}));
    }

    SECTION("a variant option shorter than the filament slots keeps its first value instead of zero") {
        DynamicPrintConfig config;
        config.option<ConfigOptionEnumsGeneric>("extruder_type", true)->values = {etDirectDrive, etDirectDrive};
        config.option<ConfigOptionEnumsGeneric>("nozzle_volume_type", true)->values = {nvtStandard, nvtHighFlow};
        config.option<ConfigOptionStrings>("extruder_variant_list", true)->values = {"Direct Drive Standard,Direct Drive High Flow",
                                                                                     "Direct Drive Standard,Direct Drive High Flow"};
        make_filament_arrays(config);
        config.option<ConfigOptionInts>("filament_map", true)->values = {1, 2};
        // no loaded preset carries the key, so only its single registered default is present
        config.option<ConfigOptionFloatsNullable>("filament_cooling_before_tower", true)->values = {10.};
        // only the first filament's two variant columns were loaded
        config.option<ConfigOptionFloatsNullable>("filament_ramming_volumetric_speed", true)->values = {-1., -2.};

        std::vector<std::vector<NozzleVolumeType>> nozzle_volume_types;
        int extruder_count = 2;
        int count = config.get_extruder_nozzle_volume_count(extruder_count, nozzle_volume_types);

        config.update_values_to_printer_extruders_for_multiple_filaments(config, extruder_count, count, filament_keys,
            "filament_self_index", "filament_extruder_variant");

        // filament 2 resolves to column 3 (its extruder's High Flow column), past the end of both vectors
        REQUIRE_THAT(config.option<ConfigOptionFloatsNullable>("filament_cooling_before_tower")->values,
                     Catch::Matchers::Approx(std::vector<double>({10., 10.})));
        REQUIRE_THAT(config.option<ConfigOptionFloatsNullable>("filament_ramming_volumetric_speed")->values,
                     Catch::Matchers::Approx(std::vector<double>({-1., -1.})));
        REQUIRE(config.option<ConfigOptionFloats>("filament_max_volumetric_speed")->values == std::vector<double>({12., 21.}));
    }

    // A single extruder whose only variant is Standard or High Flow; filament 1 defines both
    // variants, filament 2 only Standard.
    auto make_single_variant_config = [](NozzleVolumeType nozzle_volume_type, const std::string &variant) {
        DynamicPrintConfig config;
        config.option<ConfigOptionEnumsGeneric>("extruder_type", true)->values = {etDirectDrive};
        config.option<ConfigOptionEnumsGeneric>("nozzle_volume_type", true)->values = {nozzle_volume_type};
        config.option<ConfigOptionStrings>("extruder_variant_list", true)->values = {variant};
        config.option<ConfigOptionFloats>("filament_diameter", true)->values = {1.75, 1.75};
        config.option<ConfigOptionInts>("filament_self_index", true)->values = {1, 1, 2};
        config.option<ConfigOptionStrings>("filament_extruder_variant", true)->values = {"Direct Drive Standard", "Direct Drive High Flow",
                                                                                         "Direct Drive Standard"};
        config.option<ConfigOptionFloats>("filament_max_volumetric_speed", true)->values = {12., 20., 13.};
        config.option<ConfigOptionInts>("filament_map", true)->values = {1, 1};
        return config;
    };

    SECTION("a single-variant printer picks each filament's variant of that variant string") {
        auto [nozzle_volume_type, variant, speeds] = GENERATE(table<NozzleVolumeType, std::string, std::vector<double>>({
            {nvtStandard, "Direct Drive Standard", {12., 13.}},
            // filament 2 defines no High Flow variant and keeps its first
            {nvtHighFlow, "Direct Drive High Flow", {20., 13.}},
        }));
        DynamicPrintConfig config = make_single_variant_config(nozzle_volume_type, variant);
        int extruder_count = 1;
        REQUIRE_FALSE(config.support_different_extruders(extruder_count));
        REQUIRE(config.has_multi_variant_filament());

        std::vector<std::vector<NozzleVolumeType>> nozzle_volume_types;
        int count = config.get_extruder_nozzle_volume_count(extruder_count, nozzle_volume_types);
        config.update_values_to_printer_extruders_for_multiple_filaments(config, extruder_count, count, filament_keys,
            "filament_self_index", "filament_extruder_variant");

        REQUIRE(config.option<ConfigOptionFloats>("filament_max_volumetric_speed")->values == speeds);
        REQUIRE(config.option<ConfigOptionInts>("filament_self_index")->values == std::vector<int>({1, 2}));
    }

    SECTION("a filament map shorter than the filament count keeps every filament") {
        DynamicPrintConfig config = make_single_variant_config(nvtStandard, "Direct Drive Standard");
        config.option<ConfigOptionInts>("filament_map", true)->values = {1};

        std::vector<std::vector<NozzleVolumeType>> nozzle_volume_types;
        int extruder_count = 1;
        int count = config.get_extruder_nozzle_volume_count(extruder_count, nozzle_volume_types);
        config.update_values_to_printer_extruders_for_multiple_filaments(config, extruder_count, count, filament_keys,
            "filament_self_index", "filament_extruder_variant");

        REQUIRE(config.option<ConfigOptionFloats>("filament_max_volumetric_speed")->values == std::vector<double>({12., 13.}));
        REQUIRE(config.option<ConfigOptionInts>("filament_self_index")->values == std::vector<int>({1, 2}));
    }
}

TEST_CASE("has_multi_variant_filament is true only when a filament defines more than one variant", "[Config]")
{
    DynamicPrintConfig config;
    config.option<ConfigOptionFloats>("filament_diameter", true)->values = {1.75, 1.75};

    SECTION("one variant per filament reports false") {
        config.option<ConfigOptionStrings>("filament_extruder_variant", true)->values = {"Direct Drive Standard", "Bowden Standard"};
        REQUIRE_FALSE(config.has_multi_variant_filament());
    }

    SECTION("a filament with Standard and High Flow variants reports true") {
        config.option<ConfigOptionStrings>("filament_extruder_variant", true)->values = {"Direct Drive Standard", "Direct Drive High Flow",
                                                                                         "Direct Drive Standard"};
        REQUIRE(config.has_multi_variant_filament());
    }
}

// update_values_from_multi_to_multi_2 walks the DESTINATION PRINTER's variant list while writing
// into a row taken from the destination PRINT preset, whose arrays are sized to its own
// print_extruder_variant. Those two widths disagree until the print preset is re-selected for the
// new printer -- Tab::load_current_preset() runs this migration first -- so a project authored on
// a single-variant printer, opened and switched to a wider one, wrote past the end of the row.
TEST_CASE("update_values_from_multi_to_multi_2 sizes the destination row to the variant count",
          "[Config][VariantExpansion]")
{
    const std::vector<std::string> src_variants{"Direct Drive Standard"};
    const std::vector<std::string> dst_variants{"Direct Drive Standard", "Direct Drive High Flow",
                                                "Direct Drive Standard", "Direct Drive High Flow"};
    const std::set<std::string>    keys{"outer_wall_speed"};

    // The per-object override as authored on the single-variant printer.
    const auto object_override = [] {
        DynamicPrintConfig c;
        c.option<ConfigOptionFloatsNullable>("outer_wall_speed", true)->values = {42.};
        return c;
    };

    SECTION("a row narrower than the variant list is grown, not overrun") {
        DynamicPrintConfig object_config = object_override();
        DynamicPrintConfig dst;
        dst.option<ConfigOptionFloatsNullable>("outer_wall_speed", true)->values = {200.};

        REQUIRE(object_config.update_values_from_multi_to_multi_2(src_variants, dst_variants, dst, keys) == 0);

        const auto& out = object_config.option<ConfigOptionFloatsNullable>("outer_wall_speed")->values;
        REQUIRE(out.size() == dst_variants.size());
        // Both "Direct Drive Standard" columns match the source variant, so they take the override.
        CHECK(out[0] == Catch::Approx(42.));
        CHECK(out[2] == Catch::Approx(42.));
        // The High Flow columns have no matching source variant: nil, so the destination keeps
        // tracking the print preset rather than being pinned to another variant's value.
        CHECK(std::isnan(out[1]));
        CHECK(std::isnan(out[3]));
    }

    // The regression guard: where the row already matches the variant list -- every case that was
    // not corrupting the heap -- the resize is a no-op and the output is unchanged.
    SECTION("a correctly sized row is untouched") {
        DynamicPrintConfig object_config = object_override();
        DynamicPrintConfig dst;
        dst.option<ConfigOptionFloatsNullable>("outer_wall_speed", true)->values = {200., 500., 210., 510.};

        REQUIRE(object_config.update_values_from_multi_to_multi_2(src_variants, dst_variants, dst, keys) == 0);

        const auto& out = object_config.option<ConfigOptionFloatsNullable>("outer_wall_speed")->values;
        REQUIRE(out.size() == 4);
        CHECK(out[0] == Catch::Approx(42.));    // matched -> override
        CHECK(out[1] == Catch::Approx(500.));   // unmatched -> preset value preserved
        CHECK(out[2] == Catch::Approx(42.));
        CHECK(out[3] == Catch::Approx(510.));
    }

    // is_nil(idx) indexes values[idx] with no bounds check, so a source shorter than its own
    // variant list read out of range before the guard was added.
    SECTION("a source shorter than its variant list is read in range") {
        DynamicPrintConfig object_config = object_override();   // one value...
        DynamicPrintConfig dst;
        dst.option<ConfigOptionFloatsNullable>("outer_wall_speed", true)->values = {200., 500.};

        REQUIRE(object_config.update_values_from_multi_to_multi_2(
            {"Direct Drive Standard", "Direct Drive Standard"},   // ...but two source variants
            {"Direct Drive Standard", "Direct Drive High Flow"}, dst, keys) == 0);

        const auto& out = object_config.option<ConfigOptionFloatsNullable>("outer_wall_speed")->values;
        REQUIRE(out.size() == 2);
        CHECK(out[0] == Catch::Approx(42.));
        CHECK(out[1] == Catch::Approx(500.));
    }

    SECTION("an empty destination variant list is refused") {
        DynamicPrintConfig object_config = object_override();
        DynamicPrintConfig dst;
        dst.option<ConfigOptionFloatsNullable>("outer_wall_speed", true)->values = {200.};

        CHECK(object_config.update_values_from_multi_to_multi_2(src_variants, {}, dst, keys) == -1);
    }
}

TEST_CASE("get_index_for_extruder returns -1 when no variant column matches the extruder", "[Config]")
{
    DynamicPrintConfig config;
    config.option<ConfigOptionInts>("print_extruder_id", true)->values = {1};
    config.option<ConfigOptionStrings>("print_extruder_variant", true)->values = {"Direct Drive Standard"};

    SECTION("the extruder that owns the column resolves to its slot") {
        REQUIRE(config.get_index_for_extruder(1, "print_extruder_id", etDirectDrive, nvtStandard, "print_extruder_variant") == 0);
    }

    SECTION("an extruder with no matching column resolves to -1") {
        REQUIRE(config.get_index_for_extruder(2, "print_extruder_id", etDirectDrive, nvtStandard, "print_extruder_variant") == -1);
    }
}

// A Bowden printer whose process names no Bowden variant: the exact lookup stays -1 for the callers that
// rely on it, and the settings tabs fall back to the extruder's first variant through find_variant_index.
TEST_CASE("A process without the extruder's variant resolves to -1 exactly and to the first variant by fallback", "[Config]")
{
    const std::string variant = GENERATE(std::string("Direct Drive Standard"), std::string("Bowden"));
    DynamicPrintConfig config;
    config.option<ConfigOptionInts>("print_extruder_id", true)->values         = {1};
    config.option<ConfigOptionStrings>("print_extruder_variant", true)->values = {variant};

    REQUIRE(config.get_index_for_extruder(1, "print_extruder_id", etBowden, nvtStandard, "print_extruder_variant") == -1);
    REQUIRE(find_variant_index(get_extruder_variant_string(etBowden, nvtStandard), 1,
                               config.option<ConfigOptionStrings>("print_extruder_variant")->values,
                               config.option<ConfigOptionInts>("print_extruder_id")->values) == 0);
}

// stride scales the returned slot so callers can address stride-2 options (machine_max_*, a
// Normal/Silent pair per column) by their pair's base slot. The printer Tab's extruder sync
// relies on this to copy the right slots on the Motion ability page.
TEST_CASE("get_index_for_extruder scales the variant column by the requested stride", "[Config]")
{
    DynamicPrintConfig config;
    config.option<ConfigOptionInts>("printer_extruder_id", true)->values = {1, 2};
    config.option<ConfigOptionStrings>("printer_extruder_variant", true)->values = {"Direct Drive Standard",
                                                                                    "Direct Drive High Flow"};

    // extruder 1 resolves to column 0, extruder 2 to column 1
    const int col0_stride1 = config.get_index_for_extruder(1, "printer_extruder_id", etDirectDrive, nvtStandard,
                                                           "printer_extruder_variant", 1);
    const int col1_stride1 = config.get_index_for_extruder(2, "printer_extruder_id", etDirectDrive, nvtHighFlow,
                                                           "printer_extruder_variant", 1);
    REQUIRE(col0_stride1 == 0);
    REQUIRE(col1_stride1 == 1);

    // stride 2 returns exactly twice the stride-1 index (the pair's base slot)
    const int col0_stride2 = config.get_index_for_extruder(1, "printer_extruder_id", etDirectDrive, nvtStandard,
                                                           "printer_extruder_variant", 2);
    const int col1_stride2 = config.get_index_for_extruder(2, "printer_extruder_id", etDirectDrive, nvtHighFlow,
                                                           "printer_extruder_variant", 2);
    REQUIRE(col0_stride2 == col0_stride1 * 2);
    REQUIRE(col1_stride2 == col1_stride1 * 2);
    REQUIRE(col0_stride2 == 0);
    REQUIRE(col1_stride2 == 2);
}

// A per-variant filament option read with a single value gives it to every filament variant. A project
// exported by an older CLI holds a single value for an option no loaded preset defined, such as
// filament_ironing_flow.
TEST_CASE("A per-variant filament option read with a single value gives it to every filament variant", "[Config]")
{
    // filament 1 defines Standard and High Flow, filament 2 Standard
    DynamicPrintConfig config;
    config.option<ConfigOptionInts>("filament_self_index", true)->values = {1, 1, 2};
    config.load_from_ini_string("pressure_advance = 0.021", ForwardCompatibilitySubstitutionRule::Disable);
    REQUIRE(config.option<ConfigOptionFloats>("pressure_advance")->values == std::vector<double>({0.021, 0.021, 0.021}));
}

// Machine limits (printer_options_with_variant_2) hold a (normal, silent) pair per printer variant, so the
// printer Tab's Motion ability page can edit each extruder's own limits.
TEST_CASE("set_num_extruders gives every printer variant its own pair of machine limits", "[Config]")
{
    DynamicPrintConfig config = DynamicPrintConfig::full_print_config();
    auto speed_x = [&config]() { return config.option<ConfigOptionFloats>("machine_max_speed_x")->values; };

    SECTION("a new extruder's pair is padded with the first value, like the other variant keys") {
        config.option<ConfigOptionFloats>("machine_max_speed_x")->values = {500., 200.};
        config.set_num_extruders(3);
        REQUIRE(config.option<ConfigOptionStrings>("printer_extruder_variant")->size() == 3);
        REQUIRE(speed_x() == std::vector<double>({500., 200., 500., 500., 500., 500.}));
    }

    SECTION("per-extruder pairs are kept, and removing an extruder removes its pair") {
        config.option<ConfigOptionFloats>("machine_max_speed_x")->values = {500., 200., 400., 150., 300., 100.};
        config.set_num_extruders(3);
        REQUIRE(speed_x() == std::vector<double>({500., 200., 400., 150., 300., 100.}));
        config.set_num_extruders(2);
        REQUIRE(speed_x() == std::vector<double>({500., 200., 400., 150.}));
    }

    SECTION("a printer with nozzle variants gets a pair per variant") {
        // 2 extruders x 2 variants each = 4 variants
        config.option<ConfigOptionStrings>("extruder_variant_list", true)->values = {"Direct Drive Standard,Direct Drive High Flow",
                                                                                     "Direct Drive Standard,Direct Drive High Flow"};
        const std::vector<double> per_variant = {500., 200., 510., 210., 520., 220., 530., 230.};
        config.option<ConfigOptionFloats>("machine_max_speed_x")->values = per_variant;
        config.set_num_extruders(2);
        REQUIRE(speed_x() == per_variant);

        config.option<ConfigOptionFloats>("machine_max_speed_x")->values = {500., 200.};
        config.set_num_extruders(2);
        REQUIRE(speed_x() == std::vector<double>({500., 200., 500., 500., 500., 500., 500., 500.}));
    }
}

// The device drying options hold several values per filament, as many as each filament preset gives.
TEST_CASE("The device drying options are rebuilt as each filament's values in slot order", "[Config]")
{
    DynamicPrintConfig two_values, one_value, no_value;
    two_values.option<ConfigOptionStrings>("filament_dev_ams_drying_ams_limitations", true)->values = {"1", "0"};
    two_values.option<ConfigOptionFloats>("filament_dev_ams_drying_temperature", true)->values     = {45., 45., 55., 55.};
    one_value.option<ConfigOptionStrings>("filament_dev_ams_drying_ams_limitations", true)->values = {"1"};
    one_value.option<ConfigOptionFloats>("filament_dev_ams_drying_temperature", true)->values      = {65., 65., 75., 75.};

    // values a project stored for three other filaments
    DynamicPrintConfig config;
    config.option<ConfigOptionStrings>("filament_dev_ams_drying_ams_limitations", true)->values = {"0", "0", "0"};
    config.option<ConfigOptionFloats>("filament_dev_chamber_drying_time", true)->values         = {12., 8., 12.};

    set_filament_dev_options(config, {&two_values, &one_value, &two_values});
    REQUIRE(config.option<ConfigOptionStrings>("filament_dev_ams_drying_ams_limitations")->values ==
            std::vector<std::string>({"1", "0", "1", "1", "0"}));
    REQUIRE(config.option<ConfigOptionFloats>("filament_dev_ams_drying_temperature")->values ==
            std::vector<double>({45., 45., 55., 55., 65., 65., 75., 75., 45., 45., 55., 55.}));
    // an option no filament defines keeps the stored values
    REQUIRE(config.option<ConfigOptionFloats>("filament_dev_chamber_drying_time")->values == std::vector<double>({12., 8., 12.}));

    // a filament without the option takes the option's default
    set_filament_dev_options(config, {&two_values, &no_value});
    REQUIRE(config.option<ConfigOptionStrings>("filament_dev_ams_drying_ams_limitations")->values == std::vector<std::string>({"1", "0", ""}));
}

TEST_CASE("The mixed filament metadata is sized to the filament count", "[Config]")
{
    DynamicPrintConfig config;
    config.option<ConfigOptionBools>("filament_is_mixed", true)->values            = {false, false, true};
    config.option<ConfigOptionStrings>("filament_mixed_components", true)->values  = {"", "", "1,2"};
    config.option<ConfigOptionBools>("filament_mixed_gradient", true)->values      = {false};
    config.option<ConfigOptionStrings>("filament_mixed_gradient_range", true)->values = {""};

    resize_mixed_filament_metadata(config, 3, 3);
    REQUIRE(config.option<ConfigOptionBools>("filament_is_mixed")->values == std::vector<unsigned char>({false, false, true}));
    REQUIRE(config.option<ConfigOptionStrings>("filament_mixed_components")->values == std::vector<std::string>({"", "", "1,2"}));
    REQUIRE(config.option<ConfigOptionBools>("filament_mixed_gradient")->values == std::vector<unsigned char>({false, false, false}));
    REQUIRE(config.option<ConfigOptionStrings>("filament_mixed_gradient_range")->values == std::vector<std::string>({"", "", ""}));
    REQUIRE(config.option<ConfigOptionStrings>("filament_mixed_gradient_curve")->values == std::vector<std::string>({"", "", ""}));

    resize_mixed_filament_metadata(config, 2, 4);
    REQUIRE(config.option<ConfigOptionBools>("filament_is_mixed")->values == std::vector<unsigned char>({false, false, false, false}));
    REQUIRE(config.option<ConfigOptionStrings>("filament_mixed_components")->values == std::vector<std::string>({"", "", "", ""}));
}

TEST_CASE("Shared process settings change only process values in the slicing copy", "[Config][ProcessVariants][SharedProcess]")
{
    DynamicPrintConfig profile;
    const std::vector<std::string> variants{"Direct Drive Standard", "Direct Drive High Flow", "Bowden Standard", "Bowden High Flow"};
    profile.option<ConfigOptionInts>("print_extruder_id", true)->values = {1, 2, 3, 4};
    profile.option<ConfigOptionStrings>("print_extruder_variant", true)->values = variants;
    profile.option<ConfigOptionFloats>("outer_wall_speed", true)->values = {30., 60., 90., 120.};
    profile.option<ConfigOptionFloats>("default_acceleration", true)->values = {500., 1000., 1500., 2000.};
    profile.option<ConfigOptionFloats>("nozzle_diameter", true)->values = {0.4, 0.6, 0.8, 1.0};
    profile.option<ConfigOptionFloats>("retraction_length", true)->values = {0.5, 1., 1.5, 2.};
    profile.option<ConfigOptionInts>("nozzle_temperature", true)->values = {200, 210, 220, 230};
    profile.option<ConfigOptionFloats>("filament_max_volumetric_speed", true)->values = {10., 20., 30., 40.};
    profile.option<ConfigOptionInts>("filament_map", true)->values = {1, 2, 3, 4};
    profile.option<ConfigOptionBool>("share_process_settings", true)->value = true;
    DynamicPrintConfig slicing = profile;
    slicing.apply_shared_process_settings();
    for (size_t tool = 0; tool < 4; ++tool) {
        DYNAMIC_SECTION("Only process values are shared for tool " << tool + 1) {
            REQUIRE_THAT(slicing.option<ConfigOptionFloats>("outer_wall_speed")->get_at(tool), Catch::Matchers::WithinAbs(30., 0.0001));
            REQUIRE_THAT(slicing.option<ConfigOptionFloats>("default_acceleration")->get_at(tool), Catch::Matchers::WithinAbs(500., 0.0001));
            REQUIRE_THAT(profile.option<ConfigOptionFloats>("outer_wall_speed")->get_at(tool), Catch::Matchers::WithinAbs(30. * (tool + 1), 0.0001));
        }
    }
    for (const char* key : {"print_extruder_id", "print_extruder_variant", "nozzle_diameter", "retraction_length",
                            "nozzle_temperature", "filament_max_volumetric_speed", "filament_map"}) {
        DYNAMIC_SECTION("Independent hardware, filament or mapping option " << key) {
            REQUIRE(slicing.option(key)->serialize() == profile.option(key)->serialize());
        }
    }
    profile.option<ConfigOptionBool>("share_process_settings")->value = false;
    profile.apply_shared_process_settings();
    REQUIRE_THAT(profile.option<ConfigOptionFloats>("outer_wall_speed")->get_at(3), Catch::Matchers::WithinAbs(120., 0.0001));
}

TEST_CASE("Shared process settings default off and belong to saved print profiles", "[Config][ProcessVariants][SharedProcess]")
{
    const auto* definition = print_config_def.get("share_process_settings");
    REQUIRE(definition != nullptr);
    REQUIRE_FALSE(static_cast<const ConfigOptionBool*>(definition->default_value.get())->value);
    bool saved_with_process = false;
    for (const auto& key : Preset::print_options())
        saved_with_process |= key == "share_process_settings";
    REQUIRE(saved_with_process);
    PrintConfig config;
    REQUIRE_FALSE(config.share_process_settings.value);
}


TEST_CASE("Process tool synchronization copies saved first-layer and outer-wall speeds", "[Config][ProcessSync]")
{
    DynamicPrintConfig profile = DynamicPrintConfig::full_print_config();
    profile.option<ConfigOptionFloats>("initial_layer_speed")->values = {50., 61., 72., 83.};
    profile.option<ConfigOptionFloats>("initial_layer_infill_speed")->values = {105., 116., 127., 138.};
    profile.option<ConfigOptionFloats>("outer_wall_speed")->values = {200., 211., 222., 233.};
    profile.option<ConfigOptionFloats>("inner_wall_speed")->values = {500., 400., 300., 200.};
    const DynamicPrintConfig saved = profile;
    const t_config_option_keys page{"initial_layer_speed", "initial_layer_infill_speed", "outer_wall_speed", "inner_wall_speed"};
    for (int source = 0; source < 4; ++source) {
        for (int target = 0; target < 4; ++target) {
            if (source == target) continue;
            DYNAMIC_SECTION("Saved source tool " << source << " to tool " << target) {
                REQUIRE(profile.diff(saved).empty());
                const auto changes = GUI::process_tool_sync_changes(profile, page, source, target);
                REQUIRE(changes.keys().size() == page.size());
                DynamicPrintConfig copied = profile;
                copied.apply(changes);
                for (const auto& key : page) {
                    const auto* before = profile.option<ConfigOptionFloats>(key);
                    const auto* after = copied.option<ConfigOptionFloats>(key);
                    for (int tool = 0; tool < 4; ++tool)
                        REQUIRE_THAT(after->get_at(tool), Catch::Matchers::WithinAbs(before->get_at(tool == target ? source : tool), 0.000001));
                }
                REQUIRE(copied.option("layer_height")->serialize() == profile.option("layer_height")->serialize());
                REQUIRE(profile.diff(saved).empty());
                REQUIRE(GUI::process_tool_sync_changes(copied, page, source, target).empty());
            }
        }
    }
}

TEST_CASE("Process page synchronization excludes hardware, filament, mapping and invalid indices", "[Config][ProcessSync]")
{
    DynamicPrintConfig profile = DynamicPrintConfig::full_print_config();
    profile.option<ConfigOptionFloats>("outer_wall_speed")->values = {200., 150., 100., 50.};
    profile.option<ConfigOptionInts>("print_extruder_id")->values = {1, 2, 3, 4};
    profile.option<ConfigOptionStrings>("print_extruder_variant")->values = std::vector<std::string>(4, "Direct Drive Standard");
    profile.option<ConfigOptionFloats>("nozzle_diameter")->values = {0.4, 0.4, 0.8, 0.8};
    profile.option<ConfigOptionInts>("nozzle_temperature")->values = {210, 220, 230, 240};
    profile.option<ConfigOptionInts>("filament_map")->values = {4, 3, 2, 1};
    const t_config_option_keys keys{"outer_wall_speed", "print_extruder_id", "print_extruder_variant",
        "nozzle_diameter", "nozzle_temperature", "filament_map", "share_process_settings", "unknown_option"};
    const auto changes = GUI::process_tool_sync_changes(profile, keys, 0, 3);
    REQUIRE(changes.keys() == t_config_option_keys{"outer_wall_speed"});
    DynamicPrintConfig copied = profile;
    copied.apply(changes);
    for (const auto& key : keys) {
        if (key != "outer_wall_speed" && profile.option(key))
            REQUIRE(copied.option(key)->serialize() == profile.option(key)->serialize());
    }
    REQUIRE(GUI::process_tool_sync_changes(profile, keys, -1, 0).empty());
    REQUIRE(GUI::process_tool_sync_changes(profile, keys, 0, -1).empty());
    REQUIRE(GUI::process_tool_sync_changes(profile, keys, 0, 0).empty());
    REQUIRE(GUI::process_tool_sync_changes(profile, {}, 0, 3).empty());
}

TEST_CASE("Process synchronization retains nozzle and drive compatibility", "[Config][ProcessSync]")
{
    const std::vector<int> nozzles{nvtStandard, nvtHighFlow, nvtHybrid, nvtStandard, nvtHighFlow, nvtHybrid};
    const std::vector<int> drives{etDirectDrive, etDirectDrive, etDirectDrive, etBowden, etBowden, etBowden};
    REQUIRE(GUI::process_tool_sync_targets(6, 0, nozzles, drives, nvtStandard) == std::vector<int>{2});
    REQUIRE(GUI::process_tool_sync_targets(6, 1, nozzles, drives, nvtHighFlow) == std::vector<int>{2});
    REQUIRE(GUI::process_tool_sync_targets(6, 2, nozzles, drives, nvtStandard) == std::vector<int>{0});
    REQUIRE(GUI::process_tool_sync_targets(6, 2, nozzles, drives, nvtHighFlow) == std::vector<int>{1});
    REQUIRE(GUI::process_tool_sync_targets(6, 5, nozzles, drives, nvtStandard) == std::vector<int>{3});
    REQUIRE(GUI::process_tool_sync_targets(6, 5, nozzles, drives, nvtHighFlow) == std::vector<int>{4});
}

TEST_CASE("Process synchronization rejects inactive and incomplete tool layouts", "[Config][ProcessSync]")
{
    const std::vector<int> nozzles(12, nvtStandard);
    const std::vector<int> drives(12, etDirectDrive);
    REQUIRE(GUI::process_tool_sync_targets(3, 0, nozzles, drives, nvtStandard) == std::vector<int>{1, 2});
    REQUIRE(GUI::process_tool_sync_targets(3, 3, nozzles, drives, nvtStandard).empty());
    REQUIRE(GUI::process_tool_sync_targets(12, -1, nozzles, drives, nvtStandard).empty());
    REQUIRE(GUI::process_tool_sync_targets(12, 12, nozzles, drives, nvtStandard).empty());
    REQUIRE(GUI::process_tool_sync_targets(0, 0, nozzles, drives, nvtStandard).empty());
    REQUIRE(GUI::process_tool_sync_targets(12, 0, {}, drives, nvtStandard).empty());
    REQUIRE(GUI::process_tool_sync_targets(12, 0, nozzles, {}, nvtStandard).empty());
    REQUIRE(GUI::process_tool_sync_targets(12, 0, std::vector<int>(8, nvtStandard), drives, nvtStandard).empty());
}

TEST_CASE("Saved process copying supports every configured source and destination through twelve tools", "[Config][ProcessSync]")
{
    for (int count : {2, 3, 4, 5, 6, 8, 12}) {
        for (int source = 0; source < count; ++source) {
            for (int target = 0; target < count; ++target) {
                if (source == target)
                    continue;
                DYNAMIC_SECTION(count << " tools, source " << source << ", destination " << target) {
                    DynamicPrintConfig config;
                    std::vector<double> speeds;
                    for (int i = 0; i < count; ++i)
                        speeds.push_back(20. + i * 10.);
                    config.option<ConfigOptionFloats>("outer_wall_speed", true)->values = speeds;
                    const auto changes = GUI::process_tool_sync_changes(config, {"outer_wall_speed"}, source, target);
                    REQUIRE(changes.keys() == t_config_option_keys{"outer_wall_speed"});
                    config.apply(changes);
                    for (int i = 0; i < count; ++i)
                        REQUIRE_THAT(config.option<ConfigOptionFloats>("outer_wall_speed")->get_at(i),
                                     Catch::Matchers::WithinAbs(speeds[i == target ? source : i], 0.000001));
                    std::vector<int> expected;
                    for (int i = 0; i < count; ++i)
                        if (i != source)
                            expected.push_back(i);
                    REQUIRE(GUI::process_tool_sync_targets(count, source, std::vector<int>(count, nvtStandard),
                        std::vector<int>(count, etDirectDrive), nvtStandard) == expected);
                }
            }
        }
    }
}

TEST_CASE("Process copying uses mapped variant slots and pads missing destination columns", "[Config][ProcessSync]")
{
    DynamicPrintConfig config;
    config.option<ConfigOptionInts>("print_extruder_id", true)->values = {1, 1, 2, 2};
    config.option<ConfigOptionStrings>("print_extruder_variant", true)->values = {
        "Direct Drive Standard", "Direct Drive High Flow", "Direct Drive Standard", "Direct Drive High Flow"};
    config.option<ConfigOptionFloats>("outer_wall_speed", true)->values = {40., 80., 45., 90.};
    const int source = config.get_index_for_extruder(1, "print_extruder_id", etDirectDrive, nvtHighFlow, "print_extruder_variant");
    const int target = config.get_index_for_extruder(2, "print_extruder_id", etDirectDrive, nvtHighFlow, "print_extruder_variant");
    REQUIRE(source == 1);
    REQUIRE(target == 3);
    config.apply(GUI::process_tool_sync_changes(config, {"outer_wall_speed"}, source, target));
    const std::vector<double> mapped_expected{40., 80., 45., 80.};
    for (size_t i = 0; i < mapped_expected.size(); ++i)
        REQUIRE_THAT(config.option<ConfigOptionFloats>("outer_wall_speed")->get_at(i), Catch::Matchers::WithinAbs(mapped_expected[i], 0.000001));
    config.option<ConfigOptionFloats>("outer_wall_speed")->values = {40., 80.};
    config.apply(GUI::process_tool_sync_changes(config, {"outer_wall_speed"}, source, target));
    const std::vector<double> padded_expected{40., 80., 40., 80.};
    for (size_t i = 0; i < padded_expected.size(); ++i)
        REQUIRE_THAT(config.option<ConfigOptionFloats>("outer_wall_speed")->get_at(i), Catch::Matchers::WithinAbs(padded_expected[i], 0.000001));
    REQUIRE(config.option<ConfigOptionInts>("print_extruder_id")->values == std::vector<int>{1, 1, 2, 2});
}

TEST_CASE("One process copy operation retains all selected destination changes", "[Config][ProcessSync]")
{
    DynamicPrintConfig config;
    config.option<ConfigOptionFloats>("outer_wall_speed", true)->values = {40., 50., 60., 70.};
    config.option<ConfigOptionFloats>("initial_layer_speed", true)->values = {15., 20., 25., 30.};
    DynamicConfig changes;
    for (int target : {1, 2, 3})
        changes = GUI::process_tool_sync_changes(config, {"outer_wall_speed", "initial_layer_speed"}, 0, target, std::move(changes));
    config.apply(changes);
    for (size_t target = 0; target < 4; ++target) {
        REQUIRE_THAT(config.option<ConfigOptionFloats>("outer_wall_speed")->get_at(target), Catch::Matchers::WithinAbs(40., 0.000001));
        REQUIRE_THAT(config.option<ConfigOptionFloats>("initial_layer_speed")->get_at(target), Catch::Matchers::WithinAbs(15., 0.000001));
    }
}

TEST_CASE("A single-column process expands to four identical tools without losing existing speeds", "[Config][ProcessVariants][SharedProcess]")
{
    DynamicPrintConfig printer;
    printer.option<ConfigOptionStrings>("extruder_variant_list", true)->values = std::vector<std::string>(4, "Direct Drive Standard");
    DynamicPrintConfig process;
    process.option<ConfigOptionInts>("print_extruder_id", true)->values = {1};
    process.option<ConfigOptionStrings>("print_extruder_variant", true)->values = {"Direct Drive Standard"};
    process.option<ConfigOptionFloats>("outer_wall_speed", true)->values = {45.};
    ensure_process_variant_columns(process, printer);
    REQUIRE(process.option<ConfigOptionInts>("print_extruder_id")->values == std::vector<int>{1, 2, 3, 4});
    const auto* speeds = process.option<ConfigOptionFloats>("outer_wall_speed");
    REQUIRE(speeds->size() == 4);
    for (double speed : speeds->values)
        REQUIRE_THAT(speed, Catch::Matchers::WithinAbs(45., 0.0001));
    process.option<ConfigOptionFloats>("outer_wall_speed")->values[2] = 75.;
    ensure_process_variant_columns(process, printer);
    REQUIRE_THAT(speeds->get_at(2), Catch::Matchers::WithinAbs(75., 0.0001));
}

TEST_CASE("Process columns and synchronization follow the configured tool count beyond four", "[Config][ProcessSync]")
{
    for (int count : {2,3,4,5,6,8,12}) {
        DYNAMIC_SECTION("Configured tool count " << count) {
            DynamicPrintConfig printer, process;
            printer.option<ConfigOptionStrings>("extruder_variant_list", true)->values = std::vector<std::string>(count, "Direct Drive Standard");
            process.option<ConfigOptionInts>("print_extruder_id", true)->values = {1};
            process.option<ConfigOptionStrings>("print_extruder_variant", true)->values = {"Direct Drive Standard"};
            process.option<ConfigOptionFloats>("outer_wall_speed", true)->values = {200.};
            process.option<ConfigOptionFloats>("initial_layer_speed", true)->values = {50.};
            ensure_process_variant_columns(process, printer);
            REQUIRE(process.option<ConfigOptionInts>("print_extruder_id")->size() == size_t(count));
            process.option<ConfigOptionFloats>("outer_wall_speed")->values.back() = 99.;
            process.option<ConfigOptionFloats>("initial_layer_speed")->values.back() = 25.;
            const auto changes = GUI::process_tool_sync_changes(process, {"outer_wall_speed", "initial_layer_speed"}, 0, count-1);
            REQUIRE(changes.keys().size() == 2);
            process.apply(changes);
            REQUIRE_THAT(process.option<ConfigOptionFloats>("outer_wall_speed")->get_at(count-1), Catch::Matchers::WithinAbs(200., 0.000001));
            REQUIRE_THAT(process.option<ConfigOptionFloats>("initial_layer_speed")->get_at(count-1), Catch::Matchers::WithinAbs(50., 0.000001));
            REQUIRE(process.option<ConfigOptionFloats>("outer_wall_speed")->size() == size_t(count));
        }
    }
}

TEST_CASE("Process speed copying reaches every configured destination through twelve tools", "[Config][ProcessSync][ThroughTwelve]")
{
    const int count = GENERATE(2, 6, 8, 12);
    CAPTURE(count);
    DynamicPrintConfig printer, profile;
    printer.option<ConfigOptionStrings>("extruder_variant_list", true)->values.assign(count, "Direct Drive Standard");
    profile.option<ConfigOptionInts>("print_extruder_id", true)->values = {1};
    profile.option<ConfigOptionStrings>("print_extruder_variant", true)->values = {"Direct Drive Standard"};
    const t_config_option_keys page{"initial_layer_speed", "initial_layer_infill_speed", "outer_wall_speed"};
    for (const auto& key : page)
        profile.option<ConfigOptionFloats>(key, true)->values = {30.};
    ensure_process_variant_columns(profile, printer);
    const auto mapping = profile.option<ConfigOptionInts>("print_extruder_id")->values;
    const auto variants = profile.option<ConfigOptionStrings>("print_extruder_variant")->values;
    REQUIRE(mapping.size() == size_t(count));
    for (int tool = 0; tool < count; ++tool)
        REQUIRE(profile.get_index_for_extruder(tool + 1, "print_extruder_id", etDirectDrive,
                                               nvtStandard, "print_extruder_variant") == tool);
    for (size_t k = 0; k < page.size(); ++k) {
        auto& speeds = profile.option<ConfigOptionFloats>(page[k])->values;
        REQUIRE(speeds.size() == size_t(count));
        for (int tool = 0; tool < count; ++tool)
            speeds[tool] = 30. + 50. * k + tool;
    }
    profile.option<ConfigOptionFloats>("nozzle_diameter", true)->values.assign(count, 0.4);
    profile.option<ConfigOptionInts>("nozzle_temperature", true)->values.assign(count, 215);
    profile.option<ConfigOptionFloats>("top_surface_speed", true)->values.assign(count, 24.);
    for (int source = 0; source < count; ++source) {
        for (int target = 0; target < count; ++target) {
            if (source == target)
                continue;
            CAPTURE(source, target);
            const auto changes = GUI::process_tool_sync_changes(profile, page, source, target);
            REQUIRE(changes.keys().size() == page.size());
            DynamicPrintConfig copied = profile;
            copied.apply(changes);
            for (const auto& key : page) {
                for (int tool = 0; tool < count; ++tool) {
                    const double expected = profile.option<ConfigOptionFloats>(key)->get_at(tool == target ? source : tool);
                    REQUIRE_THAT(copied.option<ConfigOptionFloats>(key)->get_at(tool), Catch::Matchers::WithinAbs(expected, 0.000001));
                }
            }
            REQUIRE(copied.option<ConfigOptionInts>("print_extruder_id")->values == mapping);
            REQUIRE(copied.option<ConfigOptionStrings>("print_extruder_variant")->values == variants);
            for (const char* key : {"nozzle_diameter", "nozzle_temperature", "top_surface_speed"})
                REQUIRE(*copied.option(key) == *profile.option(key));
            REQUIRE(GUI::process_tool_sync_changes(copied, page, source, target).empty());
        }
    }
}

TEST_CASE("Process synchronization offers every compatible active tool through twelve tools", "[Config][ProcessSync]")
{
    const int count = GENERATE(1, 2, 4, 6, 8, 12);
    CAPTURE(count);
    const std::vector<int> nozzles(count, nvtStandard);
    const std::vector<int> drives(count, etDirectDrive);
    for (int source = 0; source < count; ++source) {
        CAPTURE(source);
        const auto targets = GUI::process_tool_sync_targets(count, source, nozzles, drives, nvtStandard);
        std::vector<int> expected;
        for (int target = 0; target < count; ++target)
            if (target != source)
                expected.push_back(target);
        REQUIRE(targets == expected);
    }
}


TEST_CASE("Process comparison includes all saved differences in an eight-column four-tool project", "[Config][ProcessSync]")
{
    DynamicPrintConfig config = DynamicPrintConfig::full_print_config();
    ConfigSubstitutionContext substitutions(ForwardCompatibilitySubstitutionRule::Disable);
    std::map<std::string, std::string> metadata;
    std::string reason;
    REQUIRE(config.load_from_json(std::string(TEST_DATA_DIR) + "/process_sync_four_tools.json", substitutions, true, metadata, reason) == 0);
    REQUIRE(reason.empty());
    const DynamicPrintConfig saved = config;
    std::vector<int> slots;
    for (int tool = 1; tool <= 4; ++tool)
        slots.push_back(config.get_index_for_extruder(tool, "print_extruder_id", etDirectDrive, nvtStandard, "print_extruder_variant"));
    REQUIRE(slots == std::vector<int>{0, 2, 4, 6});
    const auto candidates = GUI::process_tool_sync_candidates(config, slots, 0);
    REQUIRE_FALSE(candidates.empty());
    REQUIRE(config.diff(saved).empty());
    for (const char* key : {"initial_layer_speed", "initial_layer_infill_speed", "outer_wall_speed", "default_acceleration"})
        REQUIRE(candidates.has(key));
    REQUIRE_FALSE(candidates.has("top_solid_infill_flow_ratio"));
    REQUIRE_THAT(config.option<ConfigOptionFloats>("initial_layer_speed")->get_at(0), Catch::Matchers::WithinAbs(75., 0.000001));
    REQUIRE_THAT(config.option<ConfigOptionFloats>("outer_wall_speed")->get_at(0), Catch::Matchers::WithinAbs(250., 0.000001));
    DynamicConfig changes;
    for (std::size_t column = 1; column < slots.size(); ++column)
        for (const auto& key : candidates.keys())
            changes = GUI::process_tool_sync_changes(config, {key}, slots[0], slots[column], std::move(changes));
    config.apply(changes);
    for (const auto& key : print_options_with_variant) {
        if (key == "print_extruder_id" || key == "print_extruder_variant")
            continue;
        const auto* before = dynamic_cast<const ConfigOptionVectorBase*>(saved.option(key));
        const auto* after = dynamic_cast<const ConfigOptionVectorBase*>(config.option(key));
        REQUIRE(before != nullptr);
        REQUIRE(after != nullptr);
        const auto original = before->vserialize();
        const auto copied = after->vserialize();
        for (int slot : slots)
            REQUIRE(copied.at(slot < int(copied.size()) ? slot : 0) == original.at(slots[0]));
        for (int slot : {1, 3, 5, 7})
            REQUIRE(copied.at(slot < int(copied.size()) ? slot : 0) == original.at(slot < int(original.size()) ? slot : 0));
    }
    for (const auto& key : saved.keys())
        if (!candidates.has(key))
            REQUIRE(*config.option(key) == *saved.option(key));
    REQUIRE(GUI::process_tool_sync_candidates(config, slots, 0).empty());
}

TEST_CASE("Process comparisons handle missing columns and invalid sources without changing configuration", "[Config][ProcessSync]")
{
    DynamicPrintConfig config;
    config.option<ConfigOptionFloats>("outer_wall_speed", true)->values = {40., 75.};
    config.option<ConfigOptionFloats>("default_acceleration", true)->values = {1000., 2000.};
    config.option<ConfigOptionInts>("print_extruder_id", true)->values = {1, 1, 2, 2};
    const DynamicPrintConfig saved = config;
    REQUIRE(GUI::process_tool_sync_candidates(config, {}, 0).empty());
    REQUIRE(GUI::process_tool_sync_candidates(config, {0, 2}, 2).empty());
    REQUIRE(GUI::process_tool_sync_candidates(config, {-1, 2}, 0).empty());
    REQUIRE(GUI::process_tool_sync_candidates(config, {0, 0}, 0).empty());
    const auto candidates = GUI::process_tool_sync_candidates(config, {1, 3}, 0);
    REQUIRE(candidates.keys() == t_config_option_keys{"default_acceleration", "outer_wall_speed"});
    const auto* values = dynamic_cast<const ConfigOptionVectorBase*>(candidates.option("outer_wall_speed"));
    REQUIRE(values != nullptr);
    REQUIRE(values->size() == 4);
    REQUIRE(values->vserialize().at(3) == "40");
    REQUIRE(config.diff(saved).empty());
}

TEST_CASE("Whole-process comparison copies speed jerk and flow settings from any source column", "[Config][ProcessSync]")
{
    const std::size_t source_column = GENERATE(0u, 1u, 2u, 3u);
    const std::vector<int> slots{0, 2, 4, 6};
    DynamicPrintConfig config;
    for (const char* key : {"initial_layer_speed", "default_jerk", "top_solid_infill_flow_ratio"})
        config.option<ConfigOptionFloats>(key, true)->values = {1., 2., 3., 4., 5., 6., 7., 8.};
    const auto candidates = GUI::process_tool_sync_candidates(config, slots, source_column);
    REQUIRE(candidates.keys().size() == 3);
    DynamicConfig changes;
    for (std::size_t column = 0; column < slots.size(); ++column)
        if (column != source_column)
            changes = GUI::process_tool_sync_changes(config, candidates.keys(), slots[source_column], slots[column], std::move(changes));
    config.apply(changes);
    for (const auto& key : candidates.keys()) {
        const auto* value = config.option<ConfigOptionFloats>(key);
        for (int slot : slots)
            REQUIRE_THAT(value->get_at(slot), Catch::Matchers::WithinAbs(slots[source_column] + 1., 0.000001));
        for (int slot : {1, 3, 5, 7})
            REQUIRE_THAT(value->get_at(slot), Catch::Matchers::WithinAbs(slot + 1., 0.000001));
    }
    REQUIRE(GUI::process_tool_sync_candidates(config, slots, source_column).empty());
}

TEST_CASE("Four-tool project copies preserve unselected values in every direction and destination subset", "[Config][ProcessSync][CopyDirections]")
{
    const int source = GENERATE(0, 1, 2, 3);
    const NozzleVolumeType variant = GENERATE(nvtStandard, nvtHighFlow);
    for (unsigned mask = 1; mask < 16; ++mask) {
        if ((mask & (1u << source)) != 0)
            continue;
        DYNAMIC_SECTION("Source " << source + 1 << ", variant " << int(variant) << ", destination mask " << mask) {
            DynamicPrintConfig config = DynamicPrintConfig::full_print_config();
            ConfigSubstitutionContext substitutions(ForwardCompatibilitySubstitutionRule::Disable);
            std::map<std::string, std::string> metadata;
            std::string reason;
            REQUIRE(config.load_from_json(std::string(TEST_DATA_DIR) + "/process_sync_four_tools.json", substitutions, true, metadata, reason) == 0);
            REQUIRE(reason.empty());
            config.option<ConfigOptionEnumsGeneric>("nozzle_volume_type")->values.assign(4, int(variant));
            const auto targets = GUI::process_tool_sync_targets(4, source,
                config.option<ConfigOptionEnumsGeneric>("nozzle_volume_type")->values,
                config.option<ConfigOptionEnumsGeneric>("extruder_type")->values, variant);
            REQUIRE(targets.size() == 3);
            REQUIRE(std::find(targets.begin(), targets.end(), source) == targets.end());
            const DynamicPrintConfig saved = config;
            std::vector<int> slots;
            for (int tool = 1; tool <= 4; ++tool)
                slots.push_back(config.get_index_for_extruder(tool, "print_extruder_id", etDirectDrive, variant, "print_extruder_variant"));
            const int offset = variant == nvtHighFlow ? 1 : 0;
            REQUIRE(slots == std::vector<int>{offset, offset + 2, offset + 4, offset + 6});
            const auto candidates = GUI::process_tool_sync_candidates(config, slots, source);
            DynamicConfig changes;
            // The dialog returns selected cells by setting and then destination column.
            for (const auto& key : candidates.keys())
                for (int target = 0; target < 4; ++target)
                    if ((mask & (1u << target)) != 0)
                        changes = GUI::process_tool_sync_changes(config, {key}, slots[source], slots[target], std::move(changes));
            config.apply(changes);
            for (const auto& key : print_options_with_variant) {
                if (key == "print_extruder_id" || key == "print_extruder_variant")
                    continue;
                const auto* before = dynamic_cast<const ConfigOptionVectorBase*>(saved.option(key));
                const auto* after = dynamic_cast<const ConfigOptionVectorBase*>(config.option(key));
                REQUIRE(before != nullptr);
                REQUIRE(after != nullptr);
                const auto original = before->vserialize();
                const auto copied = after->vserialize();
                if (original.empty()) {
                    REQUIRE(copied.empty());
                    continue;
                }
                for (int slot = 0; slot < 8; ++slot) {
                    const auto target = std::find(slots.begin(), slots.end(), slot);
                    const bool selected = target != slots.end() && (mask & (1u << (target - slots.begin()))) != 0;
                    const int expected_slot = selected ? slots[source] : slot;
                    REQUIRE(copied.at(slot < int(copied.size()) ? slot : 0) == original.at(expected_slot < int(original.size()) ? expected_slot : 0));
                }
            }
            for (const auto& key : saved.keys())
                if (!changes.has(key))
                    REQUIRE(*config.option(key) == *saved.option(key));
            std::vector<int> selected_slots{slots[source]};
            for (int target = 0; target < 4; ++target)
                if ((mask & (1u << target)) != 0)
                    selected_slots.push_back(slots[target]);
            REQUIRE(GUI::process_tool_sync_candidates(config, selected_slots, 0).empty());
        }
    }
}
