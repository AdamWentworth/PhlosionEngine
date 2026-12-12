#pragma once

#include "engine/render/LandscapePalette.h"

#include <cstdint>
#include <vector>
#include <utility>
#include <memory>

namespace engine::scene { struct LandscapeTerrain; }

namespace engine::render { struct WorldLayerMaterialSet; }

namespace engine::render::gltf::scene {
struct GltfSceneAsset;

struct LandscapeProjectMaterialSource {
    std::vector<LandscapeSurfaceSource> layers;
    std::uint64_t geometryGroup = 0;

    LandscapeProjectMaterialSource(std::vector<LandscapeSurfaceSource> sources, std::uint64_t group = 0)
        : layers(std::move(sources)), geometryGroup(group) {}
    LandscapeProjectMaterialSource(const std::shared_ptr<const WorldLayerMaterialSet>& set,
        std::size_t material, std::span<const int> indices, std::uint64_t group = 0)
        : geometryGroup(group) {
        layers.reserve(indices.size());
        for (int index : indices)
            layers.push_back(index < 0 ? LandscapeSurfaceSource{} :
                LandscapeSurfaceSource{set,material,static_cast<std::size_t>(index)});
    }
    LandscapeProjectMaterialSource(const std::shared_ptr<const WorldLayerMaterialSet>& set,
        std::size_t material, std::initializer_list<int> indices, std::uint64_t group = 0)
        : LandscapeProjectMaterialSource(set,material,std::span(indices.begin(),indices.size()),group) {}
};

std::shared_ptr<const GltfSceneAsset> makeLandscapeSceneAsset(
    const engine::scene::LandscapeTerrain&, const LandscapeProjectMaterialSource* source = nullptr);

} // namespace engine::render::gltf::scene
