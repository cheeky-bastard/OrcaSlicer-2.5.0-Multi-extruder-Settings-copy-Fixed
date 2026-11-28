#pragma once

#include <boost/filesystem/path.hpp>
#include <cstddef>
#include <string>

namespace Slic3r {
class AppConfig;

struct OrcaPresetImportResult {
    std::size_t copied = 0;
    std::size_t skipped = 0;
    bool completed = false;
    std::string error;
};

// Seed this installation from an existing Orca profile directory once. Source
// files remain read-only; existing destination presets and selections take priority.
OrcaPresetImportResult import_orca_presets(const boost::filesystem::path &source,
                                         const boost::filesystem::path &destination,
                                         AppConfig &config, bool initial_setup);
}
