#pragma once
#include "engine/render/IWorldSurfaceBuffer.h"
#include "engine/render/IWorldDepthControl.h"
#include <algorithm>
#include <cstring>
namespace engine::render {
// Standard PBR and enrolled leaf materials share primary opaque composition.
// Shader exports independently confirm participation for this exact view.
inline bool worldSurfaceCompositionMaterial(const IRenderBackend::WorldTextureData* t,bool foliage=false) {
    return t && (t->materialMode==2 || foliage) && t->environment.enabled && !t->environment.skyDraw &&
        t->directionalShadowReceiver && t->depthTestEnabled && t->alphaMode<2 &&
        !t->blendMode && !t->dualSourceBlendEnabled && !t->characterInkingEnabled &&
        !t->projectedShadowEnabled && t->clipSpaceDepthBias==0 &&
        std::abs(t->cameraForwardX*t->cameraForwardX+t->cameraForwardY*t->cameraForwardY+
            t->cameraForwardZ*t->cameraForwardZ-1.f)<.005f;
}
inline bool worldSurfaceCompositionEnvironmentMatches(const WorldEnvironmentLighting& a,
                                                     const WorldEnvironmentLighting& b,bool reflection=true) {
    const auto x=packWorldEnvironment(a),y=packWorldEnvironment(b);
    if (!std::equal(x.begin(),x.begin()+12,y.begin()) || x[18][2]!=y[18][2] || x[18][3]!=y[18][3] ||
        (reflection && packWorldReflectionResponse(a)!=packWorldReflectionResponse(b))) return false;

    // Most materials copy the view lights verbatim. A byte match proves
    // identical packing. Padding, inactive sources or equal clamped values
    // can differ in memory, so only the packed comparison can reject them.
    const bool samePoints=a.lightChannels==b.lightChannels && a.lightChannels<=255 &&
        std::memcmp(&a.pointLights,&b.pointLights,sizeof(a.pointLights))==0 &&
        std::ranges::all_of(a.pointLights,[](const auto& p){return p.channels<=255 && p.participation<=255;});
    if (!samePoints && packWorldPointLights(a,x)!=packWorldPointLights(b,y)) return false;
    return std::memcmp(&a.rectLights,&b.rectLights,sizeof(a.rectLights))==0 ||
        packWorldRectLights(a,x)==packWorldRectLights(b,y);
}
inline bool worldSurfaceCompositionLightingMatches(const WorldClusteredLightingView& a,
                                                   const WorldClusteredLightingView& b) {
    return a.camera==b.camera && a.forward==b.forward &&
        worldSurfaceCompositionEnvironmentMatches(a.environment,b.environment);
}
inline bool worldSurfaceCompositionMaterial(const IRenderBackend::WorldTextureData* t,
                                           const WorldClusteredLightingView& lighting,bool foliage=false) {
    return worldSurfaceCompositionMaterial(t,foliage) &&
        std::array{t->cameraPosX,t->cameraPosY,t->cameraPosZ}==lighting.camera &&
        std::array{t->cameraForwardX,t->cameraForwardY,t->cameraForwardZ}==lighting.forward &&
        worldSurfaceCompositionEnvironmentMatches(t->environment,lighting.environment,
            // Neutral response is carried per pixel. Active tuning must match the view.
            packWorldReflectionResponse(t->environment)[1][0]>0.f);
}
// Weather needs the full opaque scene even when a later effects layer has
// cleared the floor from the live depth attachment. Forward-only views still
// have the regular attachment snapshot.
inline bool bindWorldOpaqueDepthSnapshot(IRenderBackend& renderer, const float* matrix, int width, int height) {
    if (!matrix || width <= 0 || height <= 0) return false;
    if (auto* surface = dynamic_cast<IWorldSurfaceBuffer*>(&renderer);
        surface && surface->bindWorldSurfaceDepthSnapshot(packWorldContactVisibility(matrix, width, height, .8f, .015f)))
        return true;
    auto* depth = dynamic_cast<IWorldDepthControl*>(&renderer);
    return depth && depth->captureWorldDepthSnapshot();
}

// Scope covers the identical primary geometry submission used for surface capture.
// Transparent/specialized draws still execute; later effects are outside the scope.
class WorldSurfaceComposition {
    IWorldSurfaceBuffer* surface_=nullptr;
public:
    WorldSurfaceComposition(IRenderBackend& renderer, bool enabled,
        const WorldContactUniforms& view, const WorldClusteredLightingView& lighting) {
        if(!enabled)return;
        surface_=dynamic_cast<IWorldSurfaceBuffer*>(&renderer);
        if(!surface_ || !surface_->beginWorldSurfaceComposition(view,lighting))
            throw std::runtime_error("Primary surface composition unavailable");
    }
    ~WorldSurfaceComposition(){if(surface_)surface_->endWorldSurfaceComposition();}
    WorldSurfaceComposition(const WorldSurfaceComposition&)=delete;
    WorldSurfaceComposition& operator=(const WorldSurfaceComposition&)=delete;
};
}
