#include "OrcaPresetImport.hpp"
#include "AppConfig.hpp"
#include "InstanceLock.hpp"
#include "Preset.hpp"
#include "Utils.hpp"

#include <boost/filesystem.hpp>
#include <boost/nowide/fstream.hpp>
#include <boost/system/error_code.hpp>
#include <nlohmann/json.hpp>
#include <array>
#include <exception>
#include <iterator>
#include <ios>
#include <map>
#include <set>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace Slic3r {
namespace fs = boost::filesystem;
namespace {
constexpr const char *import_marker = "nonplanar_orca_presets_imported";

bool single_component(const std::string &name)
{
    return !name.empty() && name != "." && name != ".." &&
           name.find_first_of("/\\:") == std::string::npos && name.find('\0') == std::string::npos;
}

bool unredirected(const fs::path &path, const fs::path &root)
{
    for (fs::path cursor = path; cursor != root; cursor = cursor.parent_path()) {
        if (cursor.empty() || fs::is_symlink(fs::symlink_status(cursor)))
            return false;
    }
    return true;
}

std::set<std::string> preset_names(const fs::path &folder)
{
    std::set<std::string> names;
    if (!fs::is_directory(folder))
        return names;
    for (fs::recursive_directory_iterator entry(folder), end; entry != end; ++entry) {
        if (fs::is_symlink(entry->symlink_status())) {
            if (fs::is_directory(entry->path())) entry.no_push();
            continue;
        }
        if (!fs::is_regular_file(entry->status()) || !is_json_file(entry->path().string()))
            continue;
        boost::nowide::ifstream input(entry->path().string());
        const auto json = nlohmann::json::parse(input, nullptr, false);
        if (json.is_object())
            names.insert(entry->path().stem().string());
    }
    return names;
}

bool write_missing(const fs::path &path, const std::string &bytes, const fs::path &lock_file)
{
    InstanceLock lock(lock_file.string());
    if (!lock.locked())
        throw std::runtime_error("Preset import destination is busy");
    if (fs::exists(path))
        return false;
    fs::create_directories(path.parent_path());
    const fs::path temporary = path.parent_path() / fs::unique_path("orca-import-%%%%%%%%.tmp");
    try {
        boost::nowide::ofstream out(temporary.string(), std::ios::binary);
        out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
        out.close();
        if (!out)
            throw std::runtime_error("Could not write imported preset");
        boost::system::error_code error;
        const bool copied = fs::copy_file(temporary, path, fs::copy_options::none, error);
        fs::remove(temporary);
        if (error && !fs::exists(path))
            throw fs::filesystem_error("Could not import preset", path, error);
        return copied;
    } catch (...) {
        boost::system::error_code ignored;
        fs::remove(temporary, ignored);
        throw;
    }
}
}

OrcaPresetImportResult import_orca_presets(const fs::path &source, const fs::path &destination,
                                         AppConfig &config, bool initial_setup)
{
    OrcaPresetImportResult result;
    if (config.get(import_marker) == "1" || config.get("nonplanar_import_orca_presets") == "false")
        return result;
    try {
        const fs::path source_config = source / "OrcaSlicer.conf";
        if (!fs::is_regular_file(source_config))
            return result;
        if (fs::weakly_canonical(source) == fs::weakly_canonical(destination))
            throw std::runtime_error("Preset import requires separate source and destination directories");
        AppConfig previous;
        previous.set_loading_path(source_config.string());
        result.error = previous.load(true);
        if (!result.error.empty())
            return result;

        const std::string current_folder = config.get("preset_folder");
        std::vector<std::string> destination_users{"default"};
        if (single_component(current_folder) && current_folder != "default")
            destination_users.push_back(current_folder);
        std::vector<std::string> users;
        const std::string previous_user = previous.get("preset_folder");
        if (single_component(previous_user) && previous_user != "default")
            users.push_back(previous_user);
        users.emplace_back("default");
        const std::array<const char *, 5> sections = {"process", "filament", "machine", PRESET_LOCAL_DIR, PRESET_SUBSCRIBED_DIR};

        // Use the same destination lock as ordinary preset saves. No lock file is
        // created in the stock installation, even if its configuration is corrupt.
        if (!unredirected(destination / "user.lock", destination))
            throw std::runtime_error("Preset import destination is redirected");
        fs::create_directories(destination);
        std::map<fs::path, std::set<std::string>> installed_names;
        for (const std::string &user : users) {
            const fs::path user_root = source / PRESET_USER_DIR / user;
            for (const char *section : sections) {
                const fs::path from = user_root / section;
                const bool bundle = std::string(section) == PRESET_LOCAL_DIR || std::string(section) == PRESET_SUBSCRIBED_DIR;
                if (!fs::is_directory(from) || !unredirected(from, source))
                    continue;
                for (fs::recursive_directory_iterator entry(from), end; entry != end; ++entry) {
                    if (fs::is_symlink(entry->symlink_status())) {
                        if (fs::is_directory(entry->path())) entry.no_push();
                        continue;
                    }
                    if (!fs::is_regular_file(entry->status()) || !is_json_file(entry->path().string()))
                        continue;
                    boost::nowide::ifstream input(entry->path().string(), std::ios::binary);
                    const std::string bytes{std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
                    const auto json = nlohmann::json::parse(bytes, nullptr, false);
                    if (!json.is_object()) {
                        ++result.skipped;
                        continue;
                    }
                    for (const std::string &destination_user : destination_users) {
                        const fs::path to = destination / PRESET_USER_DIR / destination_user / section /
                                            entry->path().lexically_relative(from);
                        if (!unredirected(to, destination))
                            throw std::runtime_error("Preset import destination is redirected");
                        std::set<std::string> *names = nullptr;
                        const std::string name = bundle ? std::string() : entry->path().stem().string();
                        if (!bundle) {
                            const fs::path folder = destination / PRESET_USER_DIR / destination_user / section;
                            auto found = installed_names.find(folder);
                            if (found == installed_names.end())
                                found = installed_names.emplace(folder, preset_names(folder)).first;
                            names = &found->second;
                            if (names->count(name) != 0)
                                continue;
                        }
                        if (write_missing(to, bytes, destination / "user.lock")) {
                            ++result.copied;
                            if (names != nullptr) names->insert(name);
                        }
                    }
                }
            }
        }

        auto vendors = config.vendors();
        for (const auto &[vendor, models] : previous.vendors())
            for (const auto &[model, variants] : models)
                vendors[vendor][model].insert(variants.begin(), variants.end());
        config.set_vendors(std::move(vendors));
        if (previous.has_section("filaments"))
            for (const auto &[name, enabled] : previous.get_section("filaments"))
                if (!config.has("filaments", name)) config.set("filaments", name, enabled);
        if (initial_setup) {
            config.set_bool("use_encrypted_token_file", true);
            if (previous.has_section("presets"))
                config.set_section("presets", previous.get_section("presets"));
            for (const auto &[printer, settings] : previous.printer_settings())
                for (const auto &[name, value] : settings)
                    config.set_printer_setting(printer, name, value);
            config.set_filament_presets(previous.get_filament_presets());
            config.set_filament_colors(previous.get_filament_colors());
            for (const char *key : {"language", "dark_color_mode", "user_mode"})
                if (previous.has(key)) config.set(key, previous.get(key));
            if (previous.get("firstguide", "finish") == "true")
                config.set("firstguide", "finish", std::string("true"));
        }
        config.set(import_marker, std::string("1"));
        result.completed = true;
    } catch (const std::exception &error) {
        result.error = error.what();
    }
    return result;
}
}
