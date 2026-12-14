#pragma once

#include "GltfSceneAsset.h"
#include "engine/scene/MeshSurfacePaint.h"

#include <memory>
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

// Include transparent and masked faces for selection through overlapping objects.
std::optional<PaintSurfaceHit> pickRigidSurface(
    const PaintMeshView&, glm::vec3 start, glm::vec3 end);

// Evaluate several picks on one mesh. Each output is replaced, including misses.
struct PaintSurfaceRay {
    glm::vec3 start, end;
    std::optional<PaintSurfaceHit> hit{};
};
void pickPaintSurfaces(const PaintMeshView&, std::span<PaintSurfaceRay> rays);

// Test the box against rigid triangles, including transparent surfaces.
// This detects clipped faces. A box inside a closed solid may miss every face.
bool meshSurfaceIntersectsBox(const PaintMeshView&, glm::vec3 low, glm::vec3 high);

// Snapshot one rigid surface for repeated obstacle queries in the same
// coordinate system. The index does not retain the asset or its pose.
class MeshSurfaceIndex {
public:
    explicit MeshSurfaceIndex(const PaintMeshView&);
    bool crosses(const PaintMeshView&) const;

private:
    struct Data;
    std::shared_ptr<const Data> data_;
};

// Narrow phase after a box hit. Use the index above for multiple queries.
// Touching, coplanar faces and full containment do not count as crossings.
bool meshSurfacesCross(const PaintMeshView& item, const PaintMeshView& obstacle);

engine::scene::MeshPaintStamp makePaintStamp(const PaintSurfaceHit&, const glm::mat4& placement,
    std::string target, std::string source, float radius, float opacity, engine::scene::MeshPaintPigment);

void appendPaintGeometry(const PaintMeshView&, const engine::scene::MeshPaintStamp&,
    std::vector<backend::WorldMeshVertex>& vertices, std::vector<std::uint32_t>& indices);

} // namespace engine::render::gltf::scene
