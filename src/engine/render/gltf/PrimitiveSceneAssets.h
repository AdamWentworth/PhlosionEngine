#pragma once

#include <array>
#include <memory>
#include <string_view>

namespace engine::render::gltf::scene {

struct GltfSceneAsset;
inline constexpr std::array<float, 4> kBlockoutBaseColor{.77f, .81f, .86f, 1};
inline constexpr float kBlockoutRoughness = .74f;

// Five immutable, metre-sized blockout meshes. The origin is at the base.
std::shared_ptr<const GltfSceneAsset> primitiveSceneAsset(std::string_view id);

} // namespace engine::render::gltf::scene
