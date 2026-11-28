#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include "libslic3r/AppConfig.hpp"
#include "libslic3r/OrcaPresetImport.hpp"
#include "libslic3r/Thread.hpp"
#include "libslic3r/Utils.hpp"
#include "../slic3rutils/plugin_test_utils.hpp"

#include <boost/filesystem.hpp>
#include <nlohmann/json.hpp>
#include <fstream>
#include <iterator>
#include <ios>
#include <string>

using namespace Slic3r;
namespace fs = boost::filesystem;
using json = nlohmann::json;

namespace {
void write_text(const fs::path &path, const std::string &text)
{
    fs::create_directories(path.parent_path());
    std::ofstream file(path.string(), std::ios::binary);
    REQUIRE(file.is_open());
    file << text;
    file.close();
    REQUIRE(file.good());
}

std::string read_text(const fs::path &path)
{
    std::ifstream file(path.string(), std::ios::binary);
    REQUIRE(file.is_open());
    return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

json configuration()
{
    return {{"app", {{"preset_folder", "account-one"}, {"access_token", "source-only"}}},
            {"firstguide", {{"finish", true}}},
            {"models", {{{"vendor", "Snapmaker"}, {"model", "Snapmaker U1"}, {"nozzle_diameter", "0.4"}}}},
            {"filaments", {"Generic PLA @System"}},
            {"presets", {{"machine", "Existing printer"}, {"filaments", {"Existing filament"}}}},
            {"orca_presets", {{{"machine", "Existing printer"}, {"process", "Existing process"}, {"filament", "Existing filament"}}}}};
}

std::string preset(const std::string &name, int density)
{
    return json{{"name", name}, {"type", "process"}, {"from", "user"},
                {"inherits", "0.20mm Standard"}, {"sparse_infill_density", std::to_string(density) + "%"}}.dump();
}
}

TEST_CASE("Existing Orca presets are copied once without replacing fork edits", "[PresetImport]")
{
    ScopedDataDir data("preset-import-preservation");
    const fs::path root(Slic3r::data_dir()), source = root / "stock", destination = root / "fork";
    write_text(source / "OrcaSlicer.conf", configuration().dump());
    write_text(source / "user/account-one/process/Active.json", preset("Active", 10));
    write_text(source / "user/default/process/Active.json", preset("Active", 20));
    write_text(source / "user/default/process/Default.json", preset("Default", 15));
    write_text(source / "user/account-one/process/Keep.json", preset("Keep", 10));
    write_text(source / "user/default/process/Broken.json", "{");
    write_text(source / "user/account-one/process/Active.info", "sync metadata");
    write_text(source / "plugins/plugin.py", "plugin payload");
    write_text(destination / "user/default/process/Keep.JSON", preset("An old stored name", 40));
    const std::string original = read_text(source / "OrcaSlicer.conf");
    AppConfig config;
    config.set("presets", "machine", std::string("Fork printer"));
    auto result = import_orca_presets(source, destination, config, false);
    REQUIRE(result.completed);
    CHECK(result.error.empty());
    CHECK(result.copied == 2);
    CHECK(result.skipped == 1);
    CHECK(read_text(destination / "user/default/process/Active.json") == preset("Active", 10));
    CHECK(read_text(destination / "user/default/process/Default.json") == preset("Default", 15));
    CHECK(read_text(destination / "user/default/process/Keep.JSON") == preset("An old stored name", 40));
    std::size_t matching_names = 0;
    for (const auto &entry : fs::directory_iterator(destination / "user/default/process"))
        if (entry.path().stem() == "Keep") ++matching_names;
    CHECK(matching_names == 1);
    CHECK(config.get("presets", "machine") == "Fork printer");
    CHECK(read_text(source / "OrcaSlicer.conf") == original);
    CHECK_FALSE(fs::exists(source / "user.lock"));
    CHECK_FALSE(fs::exists(destination / "user/default/process/Active.info"));
    CHECK_FALSE(fs::exists(destination / "plugins"));
    write_text(source / "user/default/process/Later.json", preset("Later", 25));
    result = import_orca_presets(source, destination, config, false);
    CHECK(result.copied == 0);
    CHECK_FALSE(fs::exists(destination / "user/default/process/Later.json"));
}

TEST_CASE("Fresh fork setup retains enabled models and preset selections without login state", "[PresetImport]")
{
    ScopedDataDir data("preset-import-selection");
    const fs::path root(Slic3r::data_dir()), source = root / "stock", destination = root / "fork";
    write_text(source / "OrcaSlicer.conf", configuration().dump());
    AppConfig config;
    config.set("access_token", std::string("destination-only"));
    config.set_variant("Custom", "My printer", "0.6", true);
    const auto result = import_orca_presets(source, destination, config, true);
    REQUIRE(result.completed);
    CHECK(config.get_variant("Snapmaker", "Snapmaker U1", "0.4"));
    CHECK(config.get_variant("Custom", "My printer", "0.6"));
    CHECK(config.get_bool("filaments", "Generic PLA @System"));
    CHECK(config.get("presets", "machine") == "Existing printer");
    CHECK(config.get_printer_setting("Existing printer", "process") == "Existing process");
    CHECK(config.get_printer_setting("Existing printer", "filament") == "Existing filament");
    CHECK(config.get("access_token") == "destination-only");
    CHECK(config.get_bool("use_encrypted_token_file"));
    CHECK(config.get("preset_folder").empty());
    CHECK(config.get("firstguide", "finish") == "true");
}

TEST_CASE("Imported local and subscribed bundles keep their profile layout", "[PresetImport]")
{
    ScopedDataDir data("preset-import-bundles");
    const fs::path root(Slic3r::data_dir()), source = root / "stock", destination = root / "fork";
    write_text(source / "OrcaSlicer.conf", configuration().dump());
    for (const std::string section : {"_local", "_subscribed"}) {
        write_text(source / "user/account-one" / section / "bundle-one/bundle_metadata.json", json{{"id", "bundle-one"}}.dump());
        write_text(source / "user/account-one" / section / "bundle-one/process/Bundle.json", preset("Bundle", 20));
    }
    AppConfig config;
    REQUIRE(import_orca_presets(source, destination, config, true).completed);
    for (const std::string section : {"_local", "_subscribed"}) {
        CHECK(fs::is_regular_file(destination / "user/default" / section / "bundle-one/bundle_metadata.json"));
        CHECK(read_text(destination / "user/default" / section / "bundle-one/process/Bundle.json") == preset("Bundle", 20));
    }
}

TEST_CASE("Imported presets stay available if a saved cloud session has expired", "[PresetImport]")
{
    ScopedDataDir data("preset-import-account");
    const fs::path root(Slic3r::data_dir()), source = root / "stock", destination = root / "fork";
    write_text(source / "OrcaSlicer.conf", configuration().dump());
    write_text(source / "user/account-one/process/Account.json", preset("Account", 20));
    AppConfig config;
    config.set("preset_folder", std::string("fork-account"));
    REQUIRE(import_orca_presets(source, destination, config, false).completed);
    CHECK(read_text(destination / "user/default/process/Account.json") == preset("Account", 20));
    CHECK(read_text(destination / "user/fork-account/process/Account.json") == preset("Account", 20));
}

TEST_CASE("Preset import confines copies to the destination and can be disabled", "[PresetImport]")
{
    ScopedDataDir data("preset-import-boundaries");
    const fs::path root(Slic3r::data_dir()), source = root / "stock", destination = root / "fork";
    write_text(source / "OrcaSlicer.conf", configuration().dump());
    write_text(source / "user/default/process/Stock.json", preset("Stock", 20));
    AppConfig config;
    SECTION("The source cannot also be the destination") {
        const auto result = import_orca_presets(source, source, config, true);
        CHECK_FALSE(result.completed);
        CHECK_FALSE(result.error.empty());
        CHECK(read_text(source / "user/default/process/Stock.json") == preset("Stock", 20));
    }
    SECTION("Explicit opt out leaves the destination untouched") {
        config.set_bool("nonplanar_import_orca_presets", false);
        CHECK_FALSE(import_orca_presets(source, destination, config, true).completed);
        CHECK_FALSE(fs::exists(destination));
    }
    SECTION("An invalid source config can be retried without changing it") {
        write_text(source / "OrcaSlicer.conf", "{");
        CHECK_FALSE(import_orca_presets(source, destination, config, true).completed);
        CHECK(read_text(source / "OrcaSlicer.conf") == "{");
        write_text(source / "OrcaSlicer.conf", configuration().dump());
        CHECK(import_orca_presets(source, destination, config, true).completed);
    }
    SECTION("A redirected target never writes into stock presets") {
        fs::create_directories(destination / "user");
        boost::system::error_code error;
        fs::create_directory_symlink(source / "user/default", destination / "user/default", error);
        if (error) {
            SUCCEED("Creating directory links is not permitted in this environment");
        } else {
            const auto result = import_orca_presets(source, destination, config, true);
            CHECK_FALSE(result.completed);
            CHECK_FALSE(result.error.empty());
            CHECK(read_text(source / "user/default/process/Stock.json") == preset("Stock", 20));
        }
    }
}

#ifdef _WIN32
TEST_CASE("Read-only config recovery never repairs or deletes source files", "[AppConfig][PresetImport]")
{
    ScopedDataDir data("read-only-config-recovery");
    save_main_thread_id();
    AppConfig original;
    original.set("language", std::string("de_DE"));
    original.save();
    const fs::path source = fs::path(Slic3r::data_dir()) / "stock/OrcaSlicer.conf";
    write_text(source, "{");
    const bool valid_backup = GENERATE(true, false);
    const std::string backup = valid_backup ? read_text(original.config_path()) : "{";
    write_text(source.string() + ".bak", backup);
    AppConfig reader;
    reader.set_loading_path(source.string());
    const auto error = reader.load(true);
    CHECK(error.empty() == valid_backup);
    if (valid_backup) CHECK(reader.get("language") == "de_DE");
    CHECK(read_text(source) == "{");
    CHECK(read_text(source.string() + ".bak") == backup);
}
#endif
