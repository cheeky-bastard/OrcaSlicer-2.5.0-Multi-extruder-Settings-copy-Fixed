#pragma once

#include <memory>
#include <string>

namespace Slic3r {
class DynamicPrintConfig;
class Model;

namespace Nonplanar {
bool is_setting(const std::string &key);
bool enabled(const DynamicPrintConfig &config);
void apply_planar_settings(DynamicPrintConfig &config);
std::unique_ptr<Model> planar_model(const Model &model, const Model *previous = nullptr);
}
}
