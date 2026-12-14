#pragma once

#include "GltfSceneAsset.h"
#include "engine/scene/MeshSurfacePaint.h"

#include <optional>
#include <span>

namespace engine::render::gltf::scene {

struct PaintMeshView {
    const GltfSceneAsset* asset = nullptr;
    std::span<const glm::mat4> global;
    glm::mat4 placement{1};
    std::span<const int> excludedNodes;
};

struct PaintSurfaceHit {
    glm::vec3 position, normal;
    float fraction;
    int nodeIndex;
};

std::optional<PaintSurfaceHit> pickPaintSurface(
    const PaintMeshView&, glm::vec3 start, glm::vec3 end);

// Test the box against rigid triangles, including transparent surfaces.
// This finds surface crossings, not containment inside a closed solid.
bool meshSurfaceIntersectsBox(const PaintMeshView&, glm::vec3 low, glm::vec3 high);

engine::scene::MeshPaintStamp makePaintStamp(const PaintSurfaceHit&, const glm::mat4& placement,
    std::string target, std::string source, float radius, float opacity, engine::scene::MeshPaintPigment);

void appendPaintGeometry(const PaintMeshView&, const engine::scene::MeshPaintStamp&,
    std::vector<backend::WorldMeshVertex>& vertices, std::vector<std::uint32_t>& indices);

} // namespace engine::render::gltf::scene
