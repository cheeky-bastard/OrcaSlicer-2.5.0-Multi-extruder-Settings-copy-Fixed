#pragma once

#include <string>
#include <vector>

namespace Slic3r::Nonplanar {

struct TestModel
{
    std::string label;
    std::string file;
};

struct TestModelGroup
{
    std::string label;
    std::vector<TestModel> models;
};

std::vector<TestModelGroup> parse_test_model_catalog(const std::string &json_text);
std::vector<TestModelGroup> load_test_model_catalog(const std::string &filename);

} // namespace Slic3r::Nonplanar
