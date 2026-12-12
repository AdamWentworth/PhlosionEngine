#include "engine/render/D3D12RenderBackend.h"
#include "engine/render/WorldDirectionalShadowPolicy.h"

#include <algorithm>
#include <vector>

namespace {

IRenderBackend::WorldTextureData makeWorldSceneTextureData(
    const IRenderBackend::WorldSceneMaterial& material,
    const IRenderBackend::WorldSceneView& view) {
    IRenderBackend::WorldTextureData tex{};
    tex.key = material.textureKey.empty() ? "" : material.textureKey.c_str();
    tex.cacheKey =
        material.textureCacheKey.empty() ? nullptr : material.textureCacheKey.c_str();
    tex.rgba = material.textureRgba;
    tex.width = material.textureWidth;
    tex.height = material.textureHeight;
    tex.mipLevels = material.textureMipLevels;
    tex.mipLevelCount = material.textureMipLevelCount;
    tex.wrapS = material.textureWrapS;
    tex.wrapT = material.textureWrapT;
    tex.textureSrgb = material.textureSrgb;
    tex.normalKey =
        material.normalTextureKey.empty() ? "" : material.normalTextureKey.c_str();
    tex.normalCacheKey = material.normalTextureCacheKey.empty()
        ? nullptr
        : material.normalTextureCacheKey.c_str();
    tex.normalRgba = material.normalTextureRgba;
    tex.normalWidth = material.normalTextureWidth;
    tex.normalHeight = material.normalTextureHeight;
    tex.normalMipLevels = material.normalTextureMipLevels;
    tex.normalMipLevelCount = material.normalTextureMipLevelCount;
    tex.normalWrapS = material.normalTextureWrapS;
    tex.normalWrapT = material.normalTextureWrapT;
    tex.normalTextureSrgb = material.normalTextureSrgb;
    tex.metallicRoughnessKey = material.metallicRoughnessTextureKey.empty()
        ? ""
        : material.metallicRoughnessTextureKey.c_str();
    tex.metallicRoughnessCacheKey = material.metallicRoughnessTextureCacheKey.empty()
        ? nullptr
        : material.metallicRoughnessTextureCacheKey.c_str();
    tex.metallicRoughnessRgba = material.metallicRoughnessTextureRgba;
    tex.metallicRoughnessWidth = material.metallicRoughnessTextureWidth;
    tex.metallicRoughnessHeight = material.metallicRoughnessTextureHeight;
    tex.metallicRoughnessMipLevels =
        material.metallicRoughnessTextureMipLevels;
    tex.metallicRoughnessMipLevelCount =
        material.metallicRoughnessTextureMipLevelCount;
    tex.metallicRoughnessWrapS = material.metallicRoughnessTextureWrapS;
    tex.metallicRoughnessWrapT = material.metallicRoughnessTextureWrapT;
    tex.metallicRoughnessTextureSrgb =
        material.metallicRoughnessTextureSrgb;
    tex.occlusionKey =
        material.occlusionTextureKey.empty() ? "" : material.occlusionTextureKey.c_str();
    tex.occlusionCacheKey = material.occlusionTextureCacheKey.empty()
        ? nullptr
        : material.occlusionTextureCacheKey.c_str();
    tex.occlusionRgba = material.occlusionTextureRgba;
    tex.occlusionWidth = material.occlusionTextureWidth;
    tex.occlusionHeight = material.occlusionTextureHeight;
    tex.occlusionMipLevels = material.occlusionTextureMipLevels;
    tex.occlusionMipLevelCount = material.occlusionTextureMipLevelCount;
    tex.occlusionWrapS = material.occlusionTextureWrapS;
    tex.occlusionWrapT = material.occlusionTextureWrapT;
    tex.occlusionTextureSrgb = material.occlusionTextureSrgb;
    tex.emissiveKey =
        material.emissiveTextureKey.empty() ? "" : material.emissiveTextureKey.c_str();
    tex.emissiveCacheKey = material.emissiveTextureCacheKey.empty()
        ? nullptr
        : material.emissiveTextureCacheKey.c_str();
    tex.emissiveRgba = material.emissiveTextureRgba;
    tex.emissiveWidth = material.emissiveTextureWidth;
    tex.emissiveHeight = material.emissiveTextureHeight;
    tex.emissiveMipLevels = material.emissiveTextureMipLevels;
    tex.emissiveMipLevelCount = material.emissiveTextureMipLevelCount;
    tex.emissiveWrapS = material.emissiveTextureWrapS;
    tex.emissiveWrapT = material.emissiveTextureWrapT;
    tex.emissiveTextureSrgb = material.emissiveTextureSrgb;
    tex.environmentKey = material.environmentTextureKey.empty()
        ? ""
        : material.environmentTextureKey.c_str();
    tex.environmentCacheKey = material.environmentTextureCacheKey.empty()
        ? nullptr
        : material.environmentTextureCacheKey.c_str();
    tex.environmentRgba = material.environmentTextureRgba;
    tex.environmentWidth = material.environmentTextureWidth;
    tex.environmentHeight = material.environmentTextureHeight;
    tex.environmentMipLevels = material.environmentTextureMipLevels;
    tex.environmentMipLevelCount = material.environmentTextureMipLevelCount;
    tex.environmentWrapS = material.environmentTextureWrapS;
    tex.environmentWrapT = material.environmentTextureWrapT;
    tex.environmentTextureSrgb = material.environmentTextureSrgb;
    tex.lightProjectionKey = material.lightProjectionTextureKey.empty()
        ? ""
        : material.lightProjectionTextureKey.c_str();
    tex.lightProjectionCacheKey =
        material.lightProjectionTextureCacheKey.empty()
        ? nullptr
        : material.lightProjectionTextureCacheKey.c_str();
    tex.lightProjectionRgba = material.lightProjectionTextureRgba;
    tex.lightProjectionWidth = material.lightProjectionTextureWidth;
    tex.lightProjectionHeight = material.lightProjectionTextureHeight;
    tex.lightProjectionMipLevels =
        material.lightProjectionTextureMipLevels;
    tex.lightProjectionMipLevelCount =
        material.lightProjectionTextureMipLevelCount;
    tex.lightProjectionWrapS = material.lightProjectionTextureWrapS;
    tex.lightProjectionWrapT = material.lightProjectionTextureWrapT;
    tex.lightProjectionTextureSrgb =
        material.lightProjectionTextureSrgb;
    tex.lightProjectionUvRowU = material.lightProjectionUvRowU;
    tex.lightProjectionUvRowV = material.lightProjectionUvRowV;
    tex.projectedShadowKey = material.projectedShadowTextureKey.empty()
        ? ""
        : material.projectedShadowTextureKey.c_str();
    tex.projectedShadowCacheKey =
        material.projectedShadowTextureCacheKey.empty()
        ? nullptr
        : material.projectedShadowTextureCacheKey.c_str();
    tex.projectedShadowRgba = material.projectedShadowTextureRgba;
    tex.projectedShadowWidth = material.projectedShadowTextureWidth;
    tex.projectedShadowHeight = material.projectedShadowTextureHeight;
    tex.projectedShadowWrapS = material.projectedShadowTextureWrapS;
    tex.projectedShadowWrapT = material.projectedShadowTextureWrapT;
    tex.projectedShadowTextureSrgb =
        material.projectedShadowTextureSrgb;
    tex.projectedShadowEnabled = material.projectedShadowEnabled;
    tex.projectedShadowSamplingScale =
        material.projectedShadowSamplingScale;
    tex.projectedShadowBias = material.projectedShadowBias;
    tex.projectedShadowMatrix = material.projectedShadowMatrix;
    tex.alphaMode = material.alphaMode;
    tex.blendMode = material.blendMode;
    tex.dualSourceBlendEnabled = material.dualSourceBlendEnabled;
    tex.materialMode = material.materialMode;
    tex.directionalShadowCaster = engine::render::worldSceneShadowSwitch(material, engine::render::backend::WorldSceneSourceMaterialSwitchCastShadow);
    tex.directionalShadowReceiver = engine::render::worldSceneShadowSwitch(material, engine::render::backend::WorldSceneSourceMaterialSwitchReceiveShadow);
    tex.clipSpaceDepthBias = material.clipSpaceDepthBias;
    tex.alphaCutoff = material.alphaCutoff;
    tex.normalScale = material.normalScale;
    tex.metallicFactor = material.metallicFactor;
    tex.roughnessFactor = material.roughnessFactor;
    tex.occlusionStrength = material.occlusionStrength;
    tex.dielectricReflectance = material.dielectricReflectance;
    tex.emissiveFactorR = material.emissiveFactorR;
    tex.emissiveFactorG = material.emissiveFactorG;
    tex.emissiveFactorB = material.emissiveFactorB;
    tex.characterInkingEnabled = material.characterInkingEnabled;
    tex.layeredMaterialIndex = material.layeredMaterialIndex;
    tex.materialTimeSec = material.materialTimeSec;
    tex.materialFlags = material.materialFlags;
    tex.materialAtlasWidth = material.materialAtlasWidth;
    tex.materialAtlasHeight = material.materialAtlasHeight;
    tex.materialRect0U = material.materialRect0U;
    tex.materialRect0V = material.materialRect0V;
    tex.materialRect0W = material.materialRect0W;
    tex.materialRect0H = material.materialRect0H;
    tex.materialRect1U = material.materialRect1U;
    tex.materialRect1V = material.materialRect1V;
    tex.materialRect1W = material.materialRect1W;
    tex.materialRect1H = material.materialRect1H;
    tex.materialFlipbook0Cols = material.materialFlipbook0Cols;
    tex.materialFlipbook0Rows = material.materialFlipbook0Rows;
    tex.materialFlipbook0Frames = material.materialFlipbook0Frames;
    tex.materialFlipbook0Fps = material.materialFlipbook0Fps;
    tex.materialFlipbook1Cols = material.materialFlipbook1Cols;
    tex.materialFlipbook1Rows = material.materialFlipbook1Rows;
    tex.materialFlipbook1Frames = material.materialFlipbook1Frames;
    tex.materialFlipbook1Fps = material.materialFlipbook1Fps;
    tex.cameraPosX = view.cameraWorldPos[0];
    tex.cameraPosY = view.cameraWorldPos[1];
    tex.cameraPosZ = view.cameraWorldPos[2];
    tex.cameraForwardX = view.cameraForward[0];
    tex.cameraForwardY = view.cameraForward[1];
    tex.cameraForwardZ = view.cameraForward[2];
    tex.environment = view.environment;
    tex.cameraTargetX = view.cameraTarget[0];
    tex.cameraTargetY = view.cameraTarget[1];
    tex.cameraTargetZ = view.cameraTarget[2];
    return tex;
}

} // namespace

void D3D12RenderBackend::submitWorldScene(const WorldSceneFrame& frame,
                                          const WorldSceneView& view) {
#if defined(_WIN32)
    if (!supportsWorldSceneFastPath() ||
        !view.viewProjectionMatrix4x4 ||
        view.surfaceWidth <= 0 ||
        view.surfaceHeight <= 0 ||
        !view.geometries ||
        !view.materials ||
        !view.renderObjects ||
        frame.drawClasses.empty()) {
        return;
    }

    static thread_local std::vector<WorldMeshInstance> instances;
    const void* registryIdentity =
        static_cast<const void*>(view.materials);
    if (worldSceneMaterialBindingCacheRegistryIdentity_ !=
            registryIdentity ||
        worldSceneMaterialBindingCacheGeneration_ !=
            view.registryGeneration) {
        worldSceneMaterialBindingCache_.clear();
        worldSceneMaterialBindingCacheRegistryIdentity_ =
            registryIdentity;
        worldSceneMaterialBindingCacheGeneration_ = view.registryGeneration;
    }
    std::uint32_t previousGeometryId = 0u;
    std::uint32_t previousMaterialId = 0u;
    bool havePreviousDrawClass = false;

    frameFastSceneDrawClasses_ += static_cast<std::uint32_t>(frame.drawClasses.size());
    frameFastSceneVisibleSkeletons_ += frame.visibleSkeletons;
    frameFastScenePaletteUploadBytes_ += frame.paletteUploadBytes;
    frameFastSceneIndirectCommands_ += frame.indirectCommandCount;

    for (const WorldSceneDrawClass& drawClass : frame.drawClasses) {
        if (!drawClass.objectHandle || drawClass.instances.empty()) continue;
        const std::size_t objectIndex =
            static_cast<std::size_t>(drawClass.objectHandle.id - 1u);
        if (objectIndex >= view.renderObjects->size()) continue;

        const WorldSceneRenderObject& object = (*view.renderObjects)[objectIndex];
        if (!object.geometryHandle || !object.materialHandle) continue;

        const std::size_t geometryIndex =
            static_cast<std::size_t>(object.geometryHandle.id - 1u);
        const std::size_t materialIndex =
            static_cast<std::size_t>(object.materialHandle.id - 1u);
        if (geometryIndex >= view.geometries->size() ||
            materialIndex >= view.materials->size()) {
            continue;
        }

        const WorldSceneGeometry& geometry = (*view.geometries)[geometryIndex];
        const WorldSceneMaterial& material = (*view.materials)[materialIndex];
        if (!geometry.vertices || !geometry.indices ||
            geometry.vertexCount == 0u || geometry.indexCount < 3u ||
            !worldSceneGeometrySourceSemanticsValid(geometry)) {
            continue;
        }

        instances.clear();
        instances.reserve(drawClass.instances.size());
        for (const WorldSceneInstance& instance : drawClass.instances) {
            WorldMeshInstance outInstance{};
            outInstance.modelMatrix = instance.modelMatrix;
            outInstance.vertexColorMulR = instance.vertexColorMulR;
            outInstance.vertexColorMulG = instance.vertexColorMulG;
            outInstance.vertexColorMulB = instance.vertexColorMulB;
            outInstance.vertexColorMulA = instance.vertexColorMulA;
            outInstance.gpuSkinning = instance.gpuSkinning;
            outInstance.gpuSkinningMode = instance.gpuSkinningMode;
            outInstance.skinMatrixCount = instance.skinMatrixCount;
            outInstance.skinMatrices = instance.skinMatrices;
            instances.push_back(std::move(outInstance));
        }

        WorldTextureData textureData = makeWorldSceneTextureData(material, view);
        if (worldSceneMaterialBindingCache_.size() <= materialIndex) {
            worldSceneMaterialBindingCache_.resize(materialIndex + 1u);
        }
        auto& materialBinding = worldSceneMaterialBindingCache_[materialIndex];
        if (!materialBinding.valid) {
            if (!prepareWorldMaterialDescriptorBlock(
                    &textureData,
                    /*logPbrBinding=*/false,
                    materialBinding.descriptorBlockIndex,
                    materialBinding.useTexture)) {
                continue;
            }
            materialBinding.valid = true;
        }

        drawWorldIndexedMeshTexturedCachedPreparedInstanced(
            geometry.geometryCacheKey.empty() ? nullptr : geometry.geometryCacheKey.c_str(),
            geometry.vertices,
            geometry.vertexCount,
            geometry.indices,
            geometry.indexCount,
            materialBinding.descriptorBlockIndex,
            &textureData,
            materialBinding.useTexture,
            instances.data(),
            instances.size(),
            view.viewProjectionMatrix4x4,
            view.surfaceWidth,
            view.surfaceHeight,
            0.0f);

        frameFastSceneInstances_ += static_cast<std::uint32_t>(instances.size());
        ++frameFastSceneMaterialTableBinds_;
        ++frameIndexedOpaqueDraws_;
        ++frameIndexedCachedDraws_;
        ++frameIndexedInstancedDraws_;
        if (material.characterInkingEnabled != 0u &&
            material.materialMode >= 2u) {
            ++frameIndexedOutlineBatches_;
        }
        if (!havePreviousDrawClass || previousGeometryId != object.geometryHandle.id) {
            ++frameIndexedGeometrySwitches_;
        }
        if (!havePreviousDrawClass || previousMaterialId != object.materialHandle.id) {
            ++frameIndexedMaterialSwitches_;
            ++frameIndexedTextureSwitches_;
        }
        previousGeometryId = object.geometryHandle.id;
        previousMaterialId = object.materialHandle.id;
        havePreviousDrawClass = true;
    }
#else
    (void)frame;
    (void)view;
#endif
}
