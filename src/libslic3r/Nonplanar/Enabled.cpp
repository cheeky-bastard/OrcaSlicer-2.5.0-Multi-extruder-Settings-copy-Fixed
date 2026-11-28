#include "Enabled.hpp"

#include "libslic3r/Model.hpp"
#include "libslic3r/PrintConfig.hpp"

#include <utility>

namespace Slic3r::Nonplanar {

bool is_setting(const std::string &key)
{
    return key.rfind("nonplanar_", 0) == 0 || key.rfind("rotary_", 0) == 0 ||
           key.rfind("multiplanar_", 0) == 0 || key.rfind("wave_overhang_", 0) == 0 ||
           key == "wave_overhangs" || key == "top_texture" || key.rfind("top_texture_", 0) == 0;
}

bool enabled(const DynamicPrintConfig &config)
{
    const auto *option = config.option<ConfigOptionBool>("nonplanar_enabled");
    return option != nullptr && option->value;
}

void apply_planar_settings(DynamicPrintConfig &config)
{
    const FullPrintConfig &defaults = FullPrintConfig::defaults();
    for (const std::string &key : config.keys()) {
        if (key == "nonplanar_enabled" || !is_setting(key))
            continue;
        const ConfigOption *value = defaults.option(key);
        if (value != nullptr && *config.option(key) != *value)
            config.set_key_value(key, value->clone());
    }
}

std::unique_ptr<Model> planar_model(const Model &model, const Model *previous)
{
    const auto has_overrides = [](const ModelConfig &config) {
        for (const std::string &key : config.keys())
            if (is_setting(key))
                return true;
        return false;
    };
    bool changed = false;
    for (const ModelObject *object : model.objects) {
        changed |= has_overrides(object->config);
        for (const ModelVolume *volume : object->volumes)
            changed |= has_overrides(volume->config);
        for (const auto &range : object->layer_config_ranges)
            changed |= has_overrides(range.second);
    }
    if (!changed)
        return {};
    auto copy = std::make_unique<Model>(model);
    const auto clear = [](ModelConfig &config, const ModelConfig *old) {
        DynamicPrintConfig sanitized = config.get();
        for (const std::string &key : sanitized.keys())
            if (is_setting(key))
                sanitized.erase(key);
        if (old != nullptr && sanitized == old->get())
            config.assign_config(*old);
        else
            config.assign_config(std::move(sanitized));
    };
    for (ModelObject *object : copy->objects) {
        const ModelObject *old_object = nullptr;
        if (previous != nullptr)
            for (const ModelObject *candidate : previous->objects)
                if (candidate->id() == object->id()) {
                    old_object = candidate;
                    break;
                }
        clear(object->config, old_object ? &old_object->config : nullptr);
        for (ModelVolume *volume : object->volumes) {
            const ModelConfig *old_config = nullptr;
            if (old_object != nullptr)
                for (const ModelVolume *candidate : old_object->volumes)
                    if (candidate->id() == volume->id()) {
                        old_config = &candidate->config;
                        break;
                    }
            clear(volume->config, old_config);
        }
        for (auto &range : object->layer_config_ranges) {
            const ModelConfig *old_config = nullptr;
            if (old_object != nullptr) {
                const auto found = old_object->layer_config_ranges.find(range.first);
                if (found != old_object->layer_config_ranges.end())
                    old_config = &found->second;
            }
            clear(range.second, old_config);
        }
    }
    return copy;
}

}
