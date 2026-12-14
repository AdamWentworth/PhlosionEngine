#pragma once

#include <filesystem>
#include <memory>
#include <string>
#include <vector>
#include <glm/vec3.hpp>

namespace engine::render::gltf::scene {

struct GltfSceneAsset;

struct CookedStaticScene {
    std::shared_ptr<const GltfSceneAsset> asset;
    glm::vec3 minimum{}, maximum{};
    // Per-slot fingerprint of ordered triangle positions and UVs. A material
    // revision can change maps and baked colors without moving the surface.
    std::vector<std::string> slotGeometry{};
};

// Resolves only cooked Forge static models. Failure preserves the previous scene.
bool loadCookedStaticScene(const std::filesystem::path& path, CookedStaticScene& out,
                           std::string* error = nullptr);

} // namespace engine::render::gltf::scene
