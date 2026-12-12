#pragma once

#include "engine/render/RenderBackendTypes.h"
#include "engine/render/WorldMaterialProfile.h"
#include <cmath>

namespace engine::render {

inline bool worldDirectionalShadowCaster(const backend::WorldTextureData* texture) {
    if (!texture) return true;
    const float mode = texture->materialMode;
    return texture->directionalShadowCaster != 0 && !texture->environment.skyDraw &&
        texture->depthTestEnabled != 0 && texture->alphaMode != 2 &&
        texture->blendMode == 0 && texture->vertexColorMulA >= .999f &&
        !(mode > 2.5f && mode < 3.5f) && !(mode > 26.5f && mode < 27.5f) && mode < 249.5f;
}

// Only a project that owns the shader can promise it has no additional
// opaque discard or pixel depth rules. Keep the material pass for cutouts.
enum class WorldShadowRaster { Material, TwoSided, CullBack, CullFront };
inline constexpr std::array solidShadowRasters{
    WorldShadowRaster::TwoSided, WorldShadowRaster::CullBack, WorldShadowRaster::CullFront
};
template<class Pipeline>
using WorldShadowPipelines = std::array<Pipeline, 1 + solidShadowRasters.size()>;

inline WorldShadowRaster worldShadowRaster(const backend::WorldTextureData* t,
                                           const WorldMaterialProfile& profile) {
    if (!t || !profile.modes[t->materialMode].opaqueShadowDepthOnly || !worldDirectionalShadowCaster(t) ||
        t->alphaMode || t->alphaWindowMin != 0.f || t->alphaWindowMax != 1.f ||
        t->dualSourceBlendEnabled || t->characterInkingEnabled || t->projectedShadowEnabled ||
        t->clipSpaceDepthBias != 0.f || !(t->materialFlags >= 0.f && t->materialFlags <= 65535.f) ||
        std::trunc(t->materialFlags) != t->materialFlags)
        return WorldShadowRaster::Material;
    const auto flags = static_cast<std::uint32_t>(t->materialFlags);
    if (!(flags & backend::kWorldCullMaterialBackFaces)) return WorldShadowRaster::TwoSided;
    return flags & backend::kWorldMirroredMaterialFacing ? WorldShadowRaster::CullFront : WorldShadowRaster::CullBack;
}

inline bool worldSceneShadowSwitch(const backend::WorldSceneMaterial& material,
                                  std::uint32_t bit) {
    return (material.sourceSwitchMask & bit) == 0 ||
           (material.sourceEnabledSwitchMask & bit) != 0;
}

} // namespace engine::render
