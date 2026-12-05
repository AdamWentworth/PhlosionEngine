#pragma once

#include <memory>

namespace engine::scene { struct LandscapeTerrain; }

namespace engine::render::gltf::scene {
struct GltfSceneAsset;

std::shared_ptr<const GltfSceneAsset> makeLandscapeSceneAsset(const engine::scene::LandscapeTerrain&);

} // namespace engine::render::gltf::scene
