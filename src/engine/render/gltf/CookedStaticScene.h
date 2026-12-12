#pragma once

#include <filesystem>
#include <memory>
#include <string>
#include <glm/vec3.hpp>

namespace engine::render::gltf::scene {

struct GltfSceneAsset;

struct CookedStaticScene {
    std::shared_ptr<const GltfSceneAsset> asset;
    glm::vec3 minimum{}, maximum{};
};

// Resolves only cooked Forge static models. Failure preserves the previous scene.
bool loadCookedStaticScene(const std::filesystem::path& path, CookedStaticScene& out,
                           std::string* error = nullptr);

} // namespace engine::render::gltf::scene
