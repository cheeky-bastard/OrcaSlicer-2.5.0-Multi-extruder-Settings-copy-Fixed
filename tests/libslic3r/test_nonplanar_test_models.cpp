#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "libslic3r/BoundingBox.hpp"
#include "libslic3r/Exception.hpp"
#include "libslic3r/Format/ProjectStrategy.hpp"
#include "libslic3r/Model.hpp"
#include "libslic3r/Nonplanar/TestModels.hpp"
#include "libslic3r/Point.hpp"
#include "libslic3r/TriangleMesh.hpp"

#include <boost/filesystem/path.hpp>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <string>
#include <utility>
#include <vector>

using namespace Slic3r;

namespace {

boost::filesystem::path model_directory()
{
    return boost::filesystem::path(std::string(PROFILES_DIR)) / ".." / "nonplanar" / "test_models";
}

nlohmann::json single_model_catalog(const std::string &file)
{
    const auto models = nlohmann::json::array({{{"label", "30 degrees"}, {"file", file}}});
    return {{"schema", "orca.nonplanar_test_models.v1"},
            {"groups", nlohmann::json::array({{{"label", "Clearance tests"}, {"models", models}}})}};
}

} // namespace

TEST_CASE("Test model catalogs retain contributed groups and portable geometry filenames", "[Nonplanar][TestModels]")
{
    const auto catalog = Nonplanar::parse_test_model_catalog(single_model_catalog("clearance/angle-30.STL").dump());
    REQUIRE(catalog.size() == 1);
    CHECK(catalog.front().label == "Clearance tests");
    REQUIRE(catalog.front().models.size() == 1);
    CHECK(catalog.front().models.front().label == "30 degrees");
    CHECK(catalog.front().models.front().file == "clearance/angle-30.STL");
}

TEST_CASE("Test model catalogs reject paths outside the geometry directory and unsupported files", "[Nonplanar][TestModels]")
{
    const std::string file = GENERATE("../head.stl", "/head.stl", "C:/head.stl", "folder\\head.stl",
                                      "folder/../../head.stl", "./head.stl", "head.py", "");
    CAPTURE(file);
    CHECK_THROWS_AS(Nonplanar::parse_test_model_catalog(single_model_catalog(file).dump()), RuntimeError);
}

TEST_CASE("Test model catalogs reject unsupported schemas and ambiguous menu labels", "[Nonplanar][TestModels]")
{
    auto catalog = single_model_catalog("angle.stl");
    SECTION("Unsupported schema") {
        catalog["schema"] = "unknown";
        CHECK_THROWS_AS(Nonplanar::parse_test_model_catalog(catalog.dump()), RuntimeError);
    }
    SECTION("Repeated group label") {
        catalog["groups"].push_back(catalog["groups"][0]);
        CHECK_THROWS_AS(Nonplanar::parse_test_model_catalog(catalog.dump()), RuntimeError);
    }
    SECTION("Repeated model label") {
        auto &models = catalog["groups"][0]["models"];
        models.push_back(models[0]);
        CHECK_THROWS_AS(Nonplanar::parse_test_model_catalog(catalog.dump()), RuntimeError);
    }
    SECTION("Malformed JSON") {
        CHECK_THROWS_AS(Nonplanar::parse_test_model_catalog("{"), RuntimeError);
    }
}

TEST_CASE("The bundled catalog retains every Pancake non-planar sample variant", "[Nonplanar][TestModels]")
{
    const auto catalog = Nonplanar::load_test_model_catalog((model_directory() / "catalog.json").string());
    const std::vector<std::pair<std::string, std::vector<int>>> expected{
        {"Serpentine waves", {10, 15, 27, 43, 47}}, {"Four pyramids", {10, 15, 27, 43}},
        {"Chevron ridges", {10, 15, 27, 43}}, {"Ripple cylinder", {10, 15, 27, 43}},
        {"Wavy cylinder", {10, 15, 20, 27, 43}}};
    for (const auto &entry : expected) {
        const auto &label = entry.first;
        const auto &angles = entry.second;
        CAPTURE(label);
        const auto group = std::find_if(catalog.begin(), catalog.end(), [&](const auto &g) { return g.label == label; });
        REQUIRE(group != catalog.end());
        for (int angle : angles) {
            const std::string name = std::to_string(angle) + "°";
            CAPTURE(name);
            CHECK(std::any_of(group->models.begin(), group->models.end(), [&](const auto &m) { return m.label == name; }));
        }
    }
}

TEST_CASE("Every bundled non-planar test model imports with finite vertices and nonzero volume", "[Nonplanar][TestModels]")
{
    const auto catalog = Nonplanar::load_test_model_catalog((model_directory() / "catalog.json").string());
    REQUIRE_FALSE(catalog.empty());
    for (const auto &group : catalog)
        for (const auto &entry : group.models)
            DYNAMIC_SECTION(group.label << " " << entry.label) {
                const auto file = model_directory() / entry.file;
                const Model model = Model::read_from_file(file.string(), nullptr, nullptr, LoadStrategy::LoadModel);
                REQUIRE_FALSE(model.objects.empty());
                for (const ModelObject *object : model.objects) {
                    REQUIRE_FALSE(object->volumes.empty());
                    for (const ModelVolume *volume : object->volumes) {
                        const TriangleMesh &mesh = volume->mesh();
                        REQUIRE(mesh.facets_count() > 0);
                        CHECK(std::all_of(mesh.its.vertices.begin(), mesh.its.vertices.end(),
                                          [](const Vec3f &point) { return point.allFinite(); }));
                        const BoundingBoxf3 box = mesh.bounding_box();
                        CHECK(box.size().x() > 0.);
                        CHECK(box.size().y() > 0.);
                        CHECK(box.size().z() > 0.);
                        const double volume_mm3 = its_volume(mesh.its);
                        CHECK(std::isfinite(volume_mm3));
                        CHECK(std::abs(volume_mm3) > 0.);
                    }
                }
            }
}
