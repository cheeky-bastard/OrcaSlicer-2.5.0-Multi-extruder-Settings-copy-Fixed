#pragma once

#include "libslic3r/Config.hpp"
#include "libslic3r/PrintConfig.hpp"
#include <algorithm>
#include <cstddef>
#include <memory>
#include <string>
#include <vector>

namespace Slic3r { namespace GUI {

// Return compatible active destinations; profile arrays may retain inactive trailing slots.
inline std::vector<int> process_tool_sync_targets(int count, int source,
                                                 const std::vector<int>& nozzles,
                                                 const std::vector<int>& drives,
                                                 NozzleVolumeType selected_nozzle)
{
    if (count < 2 || source < 0 || source >= count ||
        nozzles.size() < static_cast<std::size_t>(count) || drives.size() < static_cast<std::size_t>(count))
        return {};
    std::vector<int> targets;
    for (int target = 0; target < count; ++target) {
        if (target == source || drives[target] != drives[source])
            continue;
        if (nozzles[source] == nozzles[target] || nozzles[target] == nvtHybrid ||
            (nozzles[source] == nvtHybrid && selected_nozzle == nozzles[target]))
            targets.push_back(target);
    }
    return targets;
}

// Build the complete process comparison from configuration, independent of which
// page is open or which fields have been constructed. Positions are variant slots,
// not physical tool numbers (e.g. four dual-variant tools use slots 0, 2, 4, 6).
inline DynamicConfig process_tool_sync_candidates(const DynamicPrintConfig& config,
                                                  const std::vector<int>& positions,
                                                  std::size_t source_column)
{
    DynamicConfig candidates;
    if (source_column >= positions.size() || positions[source_column] < 0)
        return candidates;
    const int from = positions[source_column];
    const int last = *std::max_element(positions.begin(), positions.end());
    for (const auto& key : print_options_with_variant) {
        if (key == "print_extruder_id" || key == "print_extruder_variant")
            continue;
        const auto* original = dynamic_cast<const ConfigOptionVectorBase*>(config.option(key));
        if (!original || original->empty())
            continue;
        std::unique_ptr<ConfigOptionVectorBase> values(static_cast<ConfigOptionVectorBase*>(original->clone()));
        if (values->size() <= static_cast<std::size_t>(last))
            values->set_at(values.get(), static_cast<std::size_t>(last), static_cast<std::size_t>(last));
        const auto serialized = values->vserialize();
        const bool differs = std::any_of(positions.begin(), positions.end(), [&](int to) {
            return to >= 0 && serialized[static_cast<std::size_t>(to)] != serialized[static_cast<std::size_t>(from)];
        });
        if (differs)
            candidates.set_key_value(key, values.release());
    }
    return candidates;
}

// Copy selected process values, including saved/default values.
// The caller supplies selected keys; printer, filament and routing keys are excluded here.
inline DynamicConfig process_tool_sync_changes(const DynamicPrintConfig& config,
                                               const t_config_option_keys& page_keys,
                                               int source, int target, DynamicConfig changes = {})
{
    if (source < 0 || target < 0 || source == target)
        return changes;
    for (const auto& key : page_keys) {
        if (print_options_with_variant.count(key) == 0 ||
            key == "print_extruder_id" || key == "print_extruder_variant")
            continue;
        const auto* option = dynamic_cast<const ConfigOptionVectorBase*>(
            changes.has(key) ? changes.option(key) : config.option(key));
        if (!option || option->empty())
            continue;
        std::unique_ptr<ConfigOptionVectorBase> copied(static_cast<ConfigOptionVectorBase*>(option->clone()));
        copied->set_at(config.option(key), static_cast<std::size_t>(target), static_cast<std::size_t>(source));
        if (*option != *copied)
            changes.set_key_value(key, copied.release());
    }
    return changes;
}

}} // namespace Slic3r::GUI
