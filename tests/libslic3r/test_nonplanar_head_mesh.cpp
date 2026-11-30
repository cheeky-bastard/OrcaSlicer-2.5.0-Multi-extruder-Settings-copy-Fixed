#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include "libslic3r/BoundingBox.hpp"
#include "libslic3r/Config.hpp"
#include "libslic3r/Exception.hpp"
#include "libslic3r/Format/STL.hpp"
#include "libslic3r/Format/bbs_3mf.hpp"
#include "libslic3r/Model.hpp"
#include "libslic3r/Preset.hpp"
#include "libslic3r/Semver.hpp"
#include "libslic3r/GCode/ClearanceVerifier.hpp"
#include "libslic3r/GCode/GCodeProcessor.hpp"
#include "libslic3r/GCode/ToolKinematics.hpp"
#include "libslic3r/Nonplanar/HeadEnvelope.hpp"
#include "libslic3r/Nonplanar/HeadMesh.hpp"
#include "libslic3r/Nonplanar/HeadPreview.hpp"
#include "libslic3r/Point.hpp"
#include "libslic3r/PrintConfig.hpp"
#include "libslic3r/TriangleMesh.hpp"
#include "test_utils.hpp"

#include <nlohmann/json.hpp>
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <memory>
#include <string>
#include <vector>

using namespace Slic3r;
using namespace Slic3r::Nonplanar;
using Catch::Matchers::WithinAbs;

namespace {
HeadBox wedge()
{
    auto geometry = std::make_shared<HeadMeshGeometry>();
    geometry->vertices = {{0,0,2}, {6,0,8}, {6,2,8}, {0,2,2}, {0,0,10}, {6,0,10}, {6,2,10}, {0,2,10}};
    geometry->triangles = {{0,2,1}, {0,3,2}, {4,5,6}, {4,6,7}, {0,1,5}, {0,5,4},
                           {1,2,6}, {1,6,5}, {2,3,7}, {2,7,6}, {3,0,4}, {3,4,7}};
    HeadMesh mesh;
    mesh.geometry = geometry;
    mesh.resolution = 1.;
    HeadBox box;
    box.name = "Sloping fan duct";
    box.duct = true;
    update_head_mesh(box, mesh);
    return box;
}
HeadEnvelope head_with_mesh()
{
    HeadEnvelope head;
    head.id = "test-mesh-head"; head.name = "Component mesh head";
    head.margin = head.lateral_margin = 0.;
    HeadBox body;
    body.name = "Body"; body.min = Vec3d(20, 20, 12); body.max = Vec3d(24, 24, 18);
    head.boxes = {body, wedge()};
    return head;
}
PrintConfig embedded_config(const HeadEnvelope &head)
{
    PrintConfig config;
    config.nonplanar_head.value = head.id;
    config.nonplanar_head_snapshot.value = nlohmann::json{{"reference", head.id}, {"envelope", nlohmann::json::parse(save_head_envelope(head))}}.dump();
    config.nonplanar_collision_tolerance.value = 0.;
    config.nonplanar_duct_graze_limit.value = 0;
    return config;
}
}

TEST_CASE("STL head components preserve original model coordinates", "[Nonplanar][NonplanarHeadMesh]")
{
    const bool binary = GENERATE(false, true);
    const HeadBox source = wedge();
    indexed_triangle_set its;
    its.vertices = source.mesh->geometry->vertices;
    its.indices = source.mesh->geometry->triangles;
    TriangleMesh mesh(its);
    ScopedTemporaryFile file(".stl");
    REQUIRE(store_stl(file.string().c_str(), &mesh, binary));
    const HeadBox imported = import_head_stl(file.string());
    REQUIRE(imported.mesh);
    CHECK_THAT(imported.min.x(), WithinAbs(0., 1e-6));
    CHECK_THAT(imported.min.z(), WithinAbs(2., 1e-6));
    CHECK_THAT(imported.max.x(), WithinAbs(6., 1e-6));
    CHECK_THAT(imported.max.y(), WithinAbs(2., 1e-6));
    CHECK_THAT(imported.max.z(), WithinAbs(10., 1e-6));
    CHECK(imported.name.find(file.path().parent_path().string()) == std::string::npos);
}

TEST_CASE("Head mesh placement transforms both preview and clearance geometry", "[Nonplanar][NonplanarHeadMesh]")
{
    HeadBox box = wedge();
    HeadMesh placement = *box.mesh;
    placement.rotation.z() = 90.; placement.scale = 2.; placement.offset = Vec3d(10, -5, 3);
    update_head_mesh(box, placement);
    CHECK_THAT(box.min.x(), WithinAbs(6., 1e-6));
    CHECK_THAT(box.max.x(), WithinAbs(10., 1e-6));
    CHECK_THAT(box.min.y(), WithinAbs(-5., 1e-6));
    CHECK_THAT(box.max.y(), WithinAbs(7., 1e-6));
    CHECK_THAT(box.min.z(), WithinAbs(7., 1e-6));
    CHECK_THAT(box.max.z(), WithinAbs(23., 1e-6));
    HeadEnvelope head; head.boxes = {box};
    const auto outline = head_preview_outline(head);
    REQUIRE(!outline.empty());
    for (const Vec3f &point : outline) {
        CHECK(point.x() >= 6. - 1e-5); CHECK(point.x() <= 10. + 1e-5);
        CHECK(point.y() >= -5. - 1e-5); CHECK(point.y() <= 7. + 1e-5);
        CHECK(point.z() >= 7. - 1e-5); CHECK(point.z() <= 23. + 1e-5);
    }
    const auto collision = collision_head_envelope(head);
    REQUIRE(!collision.boxes.empty());
    for (const auto &part : collision.boxes) {
        CHECK_FALSE(part.mesh); CHECK(part.duct);
        CHECK(part.min.x() >= box.min.x() - 1e-6);
        CHECK(part.max.x() <= box.max.x() + 1e-6);
    }
}

TEST_CASE("Mesh clearance follows the underside instead of the component bounding box", "[Nonplanar][NonplanarHeadMesh]")
{
    const HeadEnvelope head = head_with_mesh();
    CHECK_THAT(head.underside_height(Vec2d(0.5, 1.)), WithinAbs(2., 1e-6));
    CHECK_THAT(head.underside_height(Vec2d(5.5, 1.)), WithinAbs(7., 1e-6));
    MaterialColumns columns(BoundingBoxf(Vec2d(-5,-5), Vec2d(30,30)), 0.1);
    columns.deposit(Vec3d(5.3, 1, 6), Vec3d(5.7, 1, 6), 0.2);
    CHECK(columns.clearance(Vec3d::Zero(), head) > 0.);
    HeadEnvelope bounding = head;
    bounding.boxes[1].mesh.reset();
    CHECK(columns.clearance(Vec3d::Zero(), bounding) < 0.);
}

TEST_CASE("Every sampled mesh surface is covered by its conservative clearance envelope", "[Nonplanar][NonplanarHeadMesh]")
{
    HeadBox component = wedge();
    HeadMesh settings = *component.mesh;
    settings.rotation = Vec3d(17, -23, 31);
    settings.offset = Vec3d(2, 3, 4);
    settings.resolution = GENERATE(0.25, 0.5, 1.);
    update_head_mesh(component, settings);
    HeadEnvelope head; head.boxes = {component};
    const auto cells = collision_head_envelope(head).boxes;
    // Preview vertices are transformed from the same source coordinates. Cover points
    // along every displayed triangle edge, including rotated and vertical surfaces.
    const auto edges = head_mesh_outline(component);
    for (size_t i = 0; i + 1 < edges.size(); i += 2)
        for (int n = 0; n <= 10; ++n) {
            const Vec3d p = (edges[i].cast<double>() * (10 - n) + edges[i + 1].cast<double>() * n) / 10.;
            const bool covered = std::any_of(cells.begin(), cells.end(), [&](const HeadBox &box) {
                return (p.array() >= box.min.array() - 1e-5).all() && (p.array() <= box.max.array() + 1e-5).all();
            });
            REQUIRE(covered);
        }
}

TEST_CASE("Ignoring the duct removes only the STL component marked as a duct", "[Nonplanar][NonplanarHeadMesh]")
{
    const HeadEnvelope source = head_with_mesh();
    PrintConfig config = embedded_config(source);
    const HeadEnvelope included = resolve_head_envelope(config);
    REQUIRE(included.boxes.size() > 1);
    MaterialColumns columns(BoundingBoxf(Vec2d(-5,-5), Vec2d(30,30)), 0.1);
    columns.deposit(Vec3d(5.3, 1, 9), Vec3d(5.7, 1, 9), 0.2);
    std::string component;
    CHECK(columns.clearance(Vec3d::Zero(), included, &component) < 0.);
    CHECK(component == "Sloping fan duct");
    config.nonplanar_ignore_duct.value = true;
    const HeadEnvelope excluded = resolve_head_envelope(config);
    REQUIRE(excluded.boxes.size() == 1);
    CHECK(excluded.boxes.front().name == "Body");
    CHECK(columns.clearance(Vec3d::Zero(), excluded) > 0.);
    CHECK(clearance_override_active(config));
    const HeadEnvelope preview = resolve_full_head_envelope(config);
    REQUIRE(preview.boxes.size() == 2);
    CHECK(bool(preview.boxes[1].mesh));
}

TEST_CASE("Mesh head profiles round trip without a source STL path", "[Nonplanar][NonplanarHeadMesh]")
{
    HeadEnvelope head = head_with_mesh();
    HeadMesh placement = *head.boxes[1].mesh;
    placement.offset = Vec3d(2, -3, 7); placement.rotation.y() = 20.; placement.scale = 1.2;
    update_head_mesh(head.boxes[1], placement);
    const std::string text = save_head_envelope(head);
    CHECK(nlohmann::json::parse(text).at("schema") == "orca.head_envelope.v2");
    const HeadEnvelope restored = load_head_envelope(text);
    REQUIRE(restored == head);
    CHECK(head_preview_outline(restored) == head_preview_outline(head));
    CHECK(collision_head_envelope(restored).boxes == collision_head_envelope(head).boxes);
    CHECK_FALSE(nlohmann::json::parse(text).at("boxes")[1].at("mesh").contains("path"));
    head.boxes[1].mesh.reset();
    CHECK(nlohmann::json::parse(save_head_envelope(head)).at("schema") == "orca.head_envelope.v1");
}

TEST_CASE("Invalid mesh placements and indices leave the original component intact", "[Nonplanar][NonplanarHeadMesh]")
{
    const int invalid = GENERATE(0, 1, 2, 3);
    HeadBox box = wedge();
    const HeadBox original = box;
    HeadMesh bad = *box.mesh;
    if (invalid == 0) bad.scale = 0.;
    if (invalid == 1) bad.resolution = 0.;
    if (invalid == 2) bad.offset.x() = 20000.;
    if (invalid == 3) {
        auto geometry = std::make_shared<HeadMeshGeometry>(*bad.geometry);
        geometry->triangles.front()[0] = -1;
        bad.geometry = geometry;
    }
    CHECK_THROWS_AS(update_head_mesh(box, bad), RuntimeError);
    CHECK(box == original);
}

TEST_CASE("A mesh cannot be silently embedded in an older head profile schema", "[Nonplanar][NonplanarHeadMesh]")
{
    auto json = nlohmann::json::parse(save_head_envelope(head_with_mesh()));
    json["schema"] = "orca.head_envelope.v1";
    CHECK_THROWS_AS(load_head_envelope(json.dump()), RuntimeError);
}

TEST_CASE("Changing an embedded mesh under the same head ID refreshes clearance geometry", "[Nonplanar][NonplanarHeadMesh]")
{
    HeadEnvelope head = head_with_mesh();
    PrintConfig config = embedded_config(head);
    const auto first = resolve_head_envelope(config);
    HeadMesh placement = *head.boxes[1].mesh;
    placement.offset.x() = 10.;
    update_head_mesh(head.boxes[1], placement);
    config = embedded_config(head);
    const auto changed = resolve_head_envelope(config);
    CHECK_FALSE(first.boxes == changed.boxes);
    CHECK_THAT(resolve_full_head_envelope(config).boxes[1].min.x(), WithinAbs(10., 1e-6));
}

TEST_CASE("G-code clearance reports the imported duct and honors its exclusion", "[Nonplanar][NonplanarHeadMesh]")
{
    GCodeProcessorResult result;
    const std::vector<Vec3d> path{{5.3, 1, 9}, {5.7, 1, 9}, {0, 0, 0}, {-0.5, 0, 0}};
    for (size_t i = 0; i < path.size(); ++i) {
        GCodeProcessorResult::MoveVertex move;
        move.position = path[i].cast<float>();
        move.type = i == 1 ? EMoveType::Extrude : EMoveType::Travel;
        move.width = 0.2f; move.height = 0.2f; move.gcode_id = unsigned(i + 1);
        move.extrusion_role = erPerimeter;
        result.moves.push_back(move);
        result.joints.push_back({path[i], {0., 0.}});
    }
    PrintConfig config = embedded_config(head_with_mesh());
    ClearanceParams params;
    params.head = resolve_full_head_envelope(config);
    const auto included = verify_clearance(result, params, ThreeAxisKinematics());
    REQUIRE(included.hit_moves > 0);
    REQUIRE_FALSE(included.worst.empty());
    CHECK(included.worst.front().component == "Sloping fan duct");
    CHECK(included.worst.front().duct);
    config.nonplanar_ignore_duct.value = true;
    params.head = resolve_head_envelope(config);
    CHECK(verify_clearance(result, params, ThreeAxisKinematics()).passed());
}

TEST_CASE("Local mesh coordinates rotate around the component instead of its CAD placement", "[Nonplanar][NonplanarHeadMesh]")
{
    HeadBox component = wedge();
    HeadMesh placement = *component.mesh;
    placement.local_origin = true;
    placement.rotation.z() = 90.;
    update_head_mesh(component, placement);
    CHECK_THAT(component.min.x(), WithinAbs(-1., 1e-6));
    CHECK_THAT(component.max.x(), WithinAbs(1., 1e-6));
    CHECK_THAT(component.min.y(), WithinAbs(-3., 1e-6));
    CHECK_THAT(component.max.y(), WithinAbs(3., 1e-6));
    CHECK_THAT(component.min.z(), WithinAbs(0., 1e-6));
    CHECK_THAT(component.max.z(), WithinAbs(8., 1e-6));
    HeadEnvelope head = head_with_mesh();
    head.boxes[1] = component;
    CHECK(load_head_envelope(save_head_envelope(head)) == head);
    placement.local_origin = false;
    update_head_mesh(component, placement);
    CHECK_THAT(component.min.x(), WithinAbs(-2., 1e-6));
    CHECK_THAT(component.min.y(), WithinAbs(0., 1e-6));
    CHECK_THAT(component.min.z(), WithinAbs(2., 1e-6));
}

TEST_CASE("Large STL head definitions survive 3MF even when the duct is ignored", "[Nonplanar][NonplanarHeadMesh][HeadSnapshot]")
{
    HeadEnvelope head = head_with_mesh();
    auto geometry = std::make_shared<HeadMeshGeometry>(*head.boxes[1].mesh->geometry);
    const auto original = geometry->triangles;
    geometry->triangles.reserve(150000);
    while (geometry->triangles.size() < 150000)
        geometry->triangles.push_back(original[geometry->triangles.size() % original.size()]);
    HeadMesh placement = *head.boxes[1].mesh;
    placement.geometry = geometry;
    placement.local_origin = true;
    update_head_mesh(head.boxes[1], placement);
    REQUIRE(save_head_envelope(head).size() > 1024 * 1024);
    DynamicPrintConfig config = DynamicPrintConfig::full_print_config();
    const auto authored = embedded_config(head);
    config.set_key_value("nonplanar_head", new ConfigOptionString(head.id));
    config.set_key_value("nonplanar_head_snapshot", new ConfigOptionString(authored.nonplanar_head_snapshot.value));
    config.set_key_value("nonplanar_ignore_duct", new ConfigOptionBool(true));
    ScopedTemporaryDir backup("orca_head_mesh_3mf");
    Model model;
    model.set_backup_path(backup.string());
    auto *object = model.add_object();
    object->add_volume(make_cube(10, 10, 2)); object->add_instance();
    ScopedTemporaryFile file(".3mf");
    StoreParams params;
    params.path = file.string(); params.model = &model; params.config = &config;
    params.strategy = SaveStrategy::Zip64 | SaveStrategy::Silence;
    REQUIRE(store_bbs_3mf(params));
    ScopedTemporaryDir imported_backup("orca_head_mesh_import");
    Model imported;
    imported.set_backup_path(imported_backup.string());
    DynamicPrintConfig restored;
    ConfigSubstitutionContext substitutions{ForwardCompatibilitySubstitutionRule::Enable};
    struct Resources {
        PlateDataPtrs plates;
        std::vector<Preset*> presets;
        ~Resources() { release_PlateData_list(plates); for (auto *preset : presets) delete preset; }
    } resources;
    bool bbs = false, orca = false;
    Semver version;
    REQUIRE(load_bbs_3mf(file.string().c_str(), &restored, &substitutions, &imported, &resources.plates,
                         &resources.presets, &bbs, &orca, &version, nullptr, LoadStrategy::LoadModel | LoadStrategy::LoadConfig));
    const auto snapshot = nlohmann::json::parse(restored.opt_string("nonplanar_head_snapshot"));
    CHECK(snapshot.at("reference") == head.id);
    const auto retained = load_head_envelope(snapshot.at("envelope").dump());
    REQUIRE(retained.boxes.size() == 2);
    REQUIRE(retained.boxes[1].mesh);
    CHECK(retained.boxes[1].duct);
    CHECK(retained.boxes[1].mesh->local_origin);
    CHECK(retained.boxes[1].mesh->geometry->triangles.size() == 150000);
    CHECK(*retained.boxes[1].mesh == *head.boxes[1].mesh);
}
