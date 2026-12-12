#pragma once
#include "GltfSceneRenderer.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>
namespace engine::render::gltf::scene {
inline std::size_t gltfSceneLodLevel(float distance, std::span<const float> distances, float scale = 1.0f) {
    std::size_t level = 0;
    while (level < distances.size() && distance >= distances[level] * scale) ++level;
    return level;
}

inline constexpr std::uint8_t kAutomaticSkinnedLod = 255u;

// Owned by one camera/actor pair. Resolve once before preparing any of that
// view's passes. Groups without a named anchor retain posed-bounds selection.
class GltfSkinnedLodState {
public:
    std::span<const std::uint8_t> update(const GltfSceneAsset& asset, const GltfScenePose& pose,
        const glm::mat4& placement, std::array<float, 3> camera, float hysteresis = .08f) {
        return resolve(asset, pose, placement, camera, hysteresis, nullptr);
    }

    std::span<const std::uint8_t> updateForView(const GltfSceneAsset& asset, const GltfScenePose& pose,
        const glm::mat4& placement, const GltfSceneDrawOptions& view, float hysteresis = .08f) {
        return resolve(asset, pose, placement, view.cameraPosition, hysteresis, &view);
    }

    void reset() { levels_.clear(); generation_ = 0; }

private:
    // Dot with a world point to get the model units per vertical pixel at
    // the anchor. Remove the projection shift (including temporal jitter).
    static glm::vec4 unitsPerPixel(const GltfSceneDrawOptions& view, const glm::mat4& placement) {
        const auto& m = view.viewProjectionMatrix;
        const glm::vec4 depth(m[3], m[7], m[11], m[15]);
        const glm::vec3 forward(depth);
        glm::vec3 vertical(m[1], m[5], m[9]);
        const float squared = glm::dot(forward, forward);
        if (squared > 0.f) vertical -= forward * (glm::dot(vertical, forward) / squared);
        const float scale = std::max({glm::length(glm::vec3(placement[0])),
            glm::length(glm::vec3(placement[1])), glm::length(glm::vec3(placement[2]))});
        const float pixels = .5f * static_cast<float>(view.surfaceHeight) * glm::length(vertical) * scale;
        if (!(pixels > 0.f) || !std::isfinite(pixels) || !std::isfinite(squared) ||
            !std::isfinite(depth.w) || (squared == 0.f && depth.w <= 0.f))
            throw std::invalid_argument("glTF skinned LOD projection");
        return depth / pixels;
    }

    std::span<const std::uint8_t> resolve(const GltfSceneAsset& asset, const GltfScenePose& pose,
        const glm::mat4& placement, std::array<float, 3> camera, float hysteresis, const GltfSceneDrawOptions* view) {
        if (!gltfScenePoseMatchesAsset(asset, pose)) throw std::invalid_argument("glTF LOD pose generation");
        if (!std::isfinite(hysteresis) || hysteresis < 0.f || hysteresis > .5f)
            throw std::invalid_argument("glTF skinned LOD hysteresis");
        glm::vec4 projection(0.f);
        if (view && std::ranges::any_of(asset.lodGroups, [](const auto& group) { return group.referenceFocalPixels > 0.f; }))
            projection = unitsPerPixel(*view, placement);
        const bool carry = generation_ == asset.generation && levels_.size() == asset.lodGroups.size();
        if (!carry) levels_.assign(asset.lodGroups.size(), kAutomaticSkinnedLod);
        generation_ = asset.generation;
        const glm::vec3 eye(camera[0], camera[1], camera[2]);
        for (std::size_t i = 0; i < levels_.size(); ++i) {
            const auto& group = asset.lodGroups[i];
            if (group.skinnedPrimitives.empty() || group.distanceAnchor < 0) continue;
            const auto point = glm::vec3(placement * pose.global.at(group.distanceAnchor)[3]);
            // An anchor on or behind the eye plane has no projected size.
            // Keep distance selection for those draws, including shadow casters.
            const float projected = view && group.referenceFocalPixels > 0.f
                ? glm::dot(projection, glm::vec4(point, 1.f)) * group.referenceFocalPixels : 0.f;
            const float distance = projected > 0.f ? projected : glm::distance(eye, point);
            if (!std::isfinite(distance)) {
                levels_[i] = kAutomaticSkinnedLod;
                continue;
            }
            std::size_t level = gltfSceneLodLevel(distance, group.distances);
            if (levels_[i] != kAutomaticSkinnedLod) {
                const auto outward = gltfSceneLodLevel(distance, group.distances, 1.0f + hysteresis);
                const auto inward = gltfSceneLodLevel(distance, group.distances, 1.0f - hysteresis);
                level = std::clamp(std::size_t(levels_[i]), outward, inward);
            }
            levels_[i] = static_cast<std::uint8_t>(level);
        }
        return levels_;
    }

    std::vector<std::uint8_t> levels_;
    std::uint64_t generation_ = 0;
};

// Select exclusions for a view owner. Persistent cached views use their own
// stable anchor; primary-camera LOD must not invalidate world content.
// The last authored mesh persists at distance; there is no cull.
inline void appendGltfSceneLodExclusions(const GltfSceneAsset& asset,const GltfScenePose& pose,
    std::array<float,3> camera,float scale,std::vector<int>& excluded) {
    if(!std::isfinite(scale)||scale<=0||scale>16)throw std::invalid_argument("glTF LOD scale");
    for(float x:camera)if(!std::isfinite(x))throw std::invalid_argument("glTF LOD camera");
    if(!gltfScenePoseMatchesAsset(asset,pose))throw std::invalid_argument("glTF LOD pose generation");
    for(const auto& group:asset.lodGroups){
        // Skinned groups are resolved from the prepared pose during submission.
        if (!group.skinnedPrimitives.empty()) continue;
        glm::vec3 low(std::numeric_limits<float>::max()),high(std::numeric_limits<float>::lowest());
        for(std::size_t level=0;level<group.nodes.size();++level){
            const auto& transform=pose.global.at(group.nodes[level]);
            const auto& minimum=group.boundsMin.at(level);const auto& maximum=group.boundsMax.at(level);
            for(unsigned corner=0;corner<8;++corner){
                const auto point=glm::vec3(transform*glm::vec4(
                    (corner&1)?maximum[0]:minimum[0],
                    (corner&2)?maximum[1]:minimum[1],
                    (corner&4)?maximum[2]:minimum[2],1));
                low=glm::min(low,point);high=glm::max(high,point);
            }
        }
        const auto eye=glm::vec3(camera[0],camera[1],camera[2]);
        const float distance=glm::length(eye-glm::clamp(eye,low,high));
        const auto level = gltfSceneLodLevel(distance, group.distances, scale);
        for(std::size_t i=0;i<group.nodes.size();++i)if(i!=level)excluded.push_back(group.nodes[i]);
    }
}
} // namespace engine::render::gltf::scene
