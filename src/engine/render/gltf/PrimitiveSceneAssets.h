#pragma once

#include <memory>
#include <string_view>

namespace engine::render::gltf::scene {

struct GltfSceneAsset;

// Five immutable, metre-sized blockout meshes. The origin is at the base.
std::shared_ptr<const GltfSceneAsset> primitiveSceneAsset(std::string_view id);

} // namespace engine::render::gltf::scene
