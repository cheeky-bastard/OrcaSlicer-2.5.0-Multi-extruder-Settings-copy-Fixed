#include "TestModels.hpp"

#include "libslic3r/Exception.hpp"

#include <boost/algorithm/string/predicate.hpp>
#include <boost/filesystem/path.hpp>
#include <boost/nowide/fstream.hpp>
#include <nlohmann/json.hpp>

#include <initializer_list>
#include <set>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace Slic3r::Nonplanar {

static bool portable_model_path(const std::string &file)
{
    if (file.empty() || file.find_first_of("\\:") != std::string::npos)
        return false;
    const boost::filesystem::path path(file);
    if (path.has_root_path())
        return false;
    for (const auto &part : path)
        if (part == ".." || part == ".")
            return false;
    const std::string extension = path.extension().string();
    for (const char *allowed : {".drc", ".stl", ".3mf", ".obj"})
        if (boost::algorithm::iequals(extension, allowed))
            return true;
    return false;
}

std::vector<TestModelGroup> parse_test_model_catalog(const std::string &json_text)
{
    try {
        const auto root = nlohmann::json::parse(json_text);
        if (root.at("schema") != "orca.nonplanar_test_models.v1" || !root.at("groups").is_array())
            throw RuntimeError("Unsupported non-planar test model catalog.");
        std::vector<TestModelGroup> groups;
        std::set<std::string> group_labels;
        for (const auto &entry : root.at("groups")) {
            TestModelGroup group;
            group.label = entry.at("label").get<std::string>();
            if (group.label.empty() || !group_labels.insert(group.label).second || !entry.at("models").is_array())
                throw RuntimeError("Test model groups need distinct non-empty labels and a models array.");
            std::set<std::string> model_labels;
            for (const auto &item : entry.at("models")) {
                TestModel model{item.at("label").get<std::string>(), item.at("file").get<std::string>()};
                if (model.label.empty() || !model_labels.insert(model.label).second)
                    throw RuntimeError("Test models need distinct non-empty labels within their group.");
                if (!portable_model_path(model.file))
                    throw RuntimeError("Test model files must be relative geometry paths inside the model directory.");
                group.models.push_back(std::move(model));
            }
            if (group.models.empty())
                throw RuntimeError("A test model group must contain at least one model.");
            groups.push_back(std::move(group));
        }
        return groups;
    } catch (const nlohmann::json::exception &error) {
        throw RuntimeError(std::string("Invalid non-planar test model catalog: ") + error.what());
    }
}

std::vector<TestModelGroup> load_test_model_catalog(const std::string &filename)
{
    boost::nowide::ifstream input(filename);
    if (!input)
        throw RuntimeError("Could not open the non-planar test model catalog.");
    std::stringstream text;
    text << input.rdbuf();
    return parse_test_model_catalog(text.str());
}

} // namespace Slic3r::Nonplanar
