#include "LandscapeSceneAsset.h"
#include "GltfSceneAsset.h"
#include "GltfSceneDrawPlan.h"
#include "PrimitiveSceneAssets.h"
#include "engine/scene/LandscapeTerrain.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace engine::render::gltf::scene {
namespace {

float grain(unsigned x, unsigned z) {
    unsigned value = x * 0x45d9f3bu + z * 0x27d4eb2du;
    value ^= value >> 16;
    value *= 0x45d9f3bu;
    return float(value & 255u) / 255.f;
}

GltfSceneTexture paintMap(const engine::scene::LandscapeTerrain& terrain, const std::string& key) {
    constexpr int edge = 256;
    GltfSceneTexture map;
    map.width = map.height = edge;
    map.key = map.cacheKey = key;
    map.authored = true;
    map.wrapS = map.wrapT = 33071; // Clamp the blended texture at the landscape boundary.
    map.rgba.resize(edge * edge * 4);
    const auto max = terrain.upperCorner();
    const auto rgb = [](const std::array<int, 3>& channels) {
        return glm::vec3(float(channels[0]), float(channels[1]), float(channels[2]));
    };
    const auto sandBase = rgb(terrain.surface.sandRgb);
    const auto gravelBase = rgb(terrain.surface.gravelRgb);
    for (int z = 0; z < edge; ++z) for (int x = 0; x < edge; ++x) {
        const glm::vec2 position{std::lerp(terrain.origin.x, max.x, (x + .5f) / edge),
                                 std::lerp(terrain.origin.z, max.z, (z + .5f) / edge)};
        const float grit = grain(x, z);
        const auto sand = sandBase + (13.f * grit);
        const auto stone = gravelBase + (grit > .68f ? 35.f * grit : -13.f * grit);
        const auto color = glm::clamp(glm::mix(sand, stone, terrain.gravelAt(position)), glm::vec3(0), glm::vec3(255));
        const auto offset = (z * edge + x) * 4;
        for (int channel = 0; channel < 3; ++channel) map.rgba[offset + channel] = static_cast<std::uint8_t>(color[channel]);
        map.rgba[offset + 3] = 255;
    }
    return map;
}

} // namespace

std::shared_ptr<const GltfSceneAsset> makeLandscapeSceneAsset(const engine::scene::LandscapeTerrain& terrain) {
    terrain.validate();
    auto asset = std::make_shared<GltfSceneAsset>();
    asset->sourcePath = "Landscape";
    asset->generation = detail::nextGltfSceneAssetGeneration();
    asset->sourceIdentity = "phlosion-landscape/" + std::to_string(asset->generation);

    auto& material = asset->materials.emplace_back();
    material.bindKey = asset->sourceIdentity + "/material";
    material.metallicFactor = 0;
    if (terrain.hasPaintMaterial) {
        material.name = "Landscape Sand and Gravel";
        material.hasBaseColorMap = true;
        material.baseColor = paintMap(terrain, asset->sourceIdentity + "/color");
        material.roughnessFactor = terrain.surface.roughness;
    } else {
        material.name = "Blockout";
        material.baseColorFactor = kBlockoutBaseColor;
        material.roughnessFactor = kBlockoutRoughness;
    }

    auto& node = asset->nodes.emplace_back();
    node.name = "Landscape";
    node.meshIndex = 0;
    asset->sceneRoots = {0};
    asset->nodesDefault = {node.local};
    asset->nodeNames = {node.name};
    asset->nodeChildren.resize(1);

    auto& mesh = asset->primitives.emplace_back();
    mesh.nodeIndex = mesh.meshIndex = mesh.primitiveIndex = mesh.materialIndex = 0;
    mesh.geometryKey = asset->sourceIdentity + "/geometry";
    mesh.indices = terrain.indices();
    mesh.vertices.reserve(terrain.heights.size());
    for (int z = 0; z < terrain.rows; ++z) for (int x = 0; x < terrain.columns; ++x) {
        const auto position = terrain.vertex(x, z);
        const auto tangent = glm::normalize(terrain.vertex(std::min(x + 1, terrain.columns - 1), z) -
                                            terrain.vertex(std::max(x - 1, 0), z));
        const auto across = terrain.vertex(x, std::min(z + 1, terrain.rows - 1)) - terrain.vertex(x, std::max(z - 1, 0));
        const auto normal = glm::normalize(glm::cross(across, tangent));
        auto& vertex = mesh.vertices.emplace_back();
        vertex.x = position.x;
        vertex.y = position.y;
        vertex.z = position.z;
        vertex.u = float(x) / (terrain.columns - 1);
        vertex.v = float(z) / (terrain.rows - 1);
        vertex.nx = normal.x;
        vertex.ny = normal.y;
        vertex.nz = normal.z;
        vertex.tx = tangent.x;
        vertex.ty = tangent.y;
        vertex.tz = tangent.z;
        vertex.tw = -1;
    }
    const auto elevations = std::ranges::minmax_element(terrain.heights);
    const auto high = terrain.upperCorner();
    mesh.boundsMin = {terrain.origin.x, terrain.origin.y + *elevations.min, terrain.origin.z};
    mesh.boundsMax = {high.x, terrain.origin.y + *elevations.max, high.z};
    mesh.boundsValid = true;
    mesh.triangleCount = mesh.indices.size() / 3;
    asset->stats = {.nodeCount=1, .primitiveCount=1, .vertexCount=mesh.vertices.size(),
        .indexCount=mesh.indices.size(), .materialCount=1, .textureCount=terrain.hasPaintMaterial ? 1u : 0u};

    std::string error;
    if (!detail::publishGltfSceneDrawPlan(*asset, &error)) throw std::runtime_error(error);
    return asset;
}

} // namespace engine::render::gltf::scene
