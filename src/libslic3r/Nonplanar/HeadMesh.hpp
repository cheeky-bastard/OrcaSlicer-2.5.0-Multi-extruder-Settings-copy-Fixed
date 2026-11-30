#pragma once

#include "HeadEnvelope.hpp"
#include "libslic3r/Point.hpp"

#include <cstddef>
#include <memory>
#include <string>
#include <vector>

namespace Slic3r::Nonplanar {

constexpr size_t HeadProfileMaxBytes = 64 * 1024 * 1024;
constexpr size_t HeadMeshMaxFaces = 500000;

struct HeadMeshGeometry
{
    std::vector<Vec3f> vertices;
    std::vector<Vec3i32> triangles;
};

// Geometry and conservative clearance cells are immutable and shared between draft copies.
// Cells are in the rotated/scaled frame; translation never needs to rebuild them.
struct HeadMesh
{
    std::shared_ptr<const HeadMeshGeometry> geometry;
    Vec3d offset = Vec3d::Zero();
    Vec3d rotation = Vec3d::Zero(); // degrees, applied X then Y then Z
    bool local_origin = false; // bottom-center of source geometry instead of CAD origin
    double scale = 1.;
    double resolution = 0.5;
    std::shared_ptr<const std::vector<HeadBox>> cells;
    std::shared_ptr<const std::vector<Vec3f>> vertices; // transformed positions, before translation
    std::shared_ptr<const std::vector<Vec3f>> outline; // bounded display edges, before translation
    Vec3d min = Vec3d::Zero(), max = Vec3d::Zero(); // before translation
};

bool operator==(const HeadMesh &lhs, const HeadMesh &rhs);
HeadBox import_head_stl(const std::string &filename);
void update_head_mesh(HeadBox &component, const HeadMesh &settings);
bool has_head_meshes(const HeadEnvelope &head);
HeadEnvelope collision_head_envelope(const HeadEnvelope &head, std::vector<size_t> *source_indices = nullptr);
std::vector<Vec3f> head_mesh_outline(const HeadBox &component, size_t max_segments = 8000);

}
