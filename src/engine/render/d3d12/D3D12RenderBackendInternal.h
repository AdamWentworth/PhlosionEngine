#pragma once

#include <algorithm>
#include <array>
#include <bit>
#if defined(_WIN32)
#include <dxgiformat.h>
#endif
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <type_traits>

#include "engine/render/DebugGeometry.h"
#include "engine/render/IRenderBackend.h"

namespace engine::render::d3d12_internal {
#if defined(_WIN32)
inline constexpr std::array<DXGI_FORMAT,6> kWorldSurfaceFormats{
    DXGI_FORMAT_R10G10B10A2_UNORM, DXGI_FORMAT_R10G10B10A2_UNORM,
    DXGI_FORMAT_R8G8B8A8_UNORM, DXGI_FORMAT_R11G11B10_FLOAT,
    DXGI_FORMAT_R16G16B16A16_FLOAT, DXGI_FORMAT_R32G32_UINT};
#endif
inline constexpr std::size_t kDiffuseProbePacketStride=12544u; // diffuse probes, contact and screen reflection, aligned to 256
// Prepared probes use 60 filter views, followed by contact/screen and final views.
inline constexpr std::size_t kDiffuseProbePacketsPerFrame=96u;
inline constexpr unsigned kWorldProbeDistanceAlpha = 1u << 12;

inline constexpr std::uint64_t worldMaterialPipelineKey(float mode, unsigned variant) {
    return (std::uint64_t(std::bit_cast<std::uint32_t>(mode)) << 32) | variant;
}

using DebugVertex = engine::render::debug::Vertex2D;

struct SpriteInstanceData {
    float x;
    float y;
    float w;
    float h;
    float u0;
    float v0;
    float u1;
    float v1;
    float r;
    float g;
    float b;
    float a;
};

struct WorldVertex {
    float x;
    float y;
    float z;
    float u;
    float v;
    float r;
    float g;
    float b;
    float a;
    float nx;
    float ny;
    float nz;
    float joint0;
    float joint1;
    float joint2;
    float joint3;
    float weight0;
    float weight1;
    float weight2;
    float weight3;
    float tx;
    float ty;
    float tz;
    float tw;
    float sourceUv1U;
    float sourceUv1V;
    float sourceUv2U;
    float sourceUv2V;
};

struct WorldInstanceVertexData {
    float model0x;
    float model0y;
    float model0z;
    float model0w;
    float model1x;
    float model1y;
    float model1z;
    float model1w;
    float model2x;
    float model2y;
    float model2z;
    float model2w;
    float model3x;
    float model3y;
    float model3z;
    float model3w;
    float colorR;
    float colorG;
    float colorB;
    float colorA;
    std::uint32_t skinEnabled;
    std::uint32_t skinMatrixCount;
    std::uint32_t skinningMode;
    std::uint32_t skinFloat4Offset;
};

static_assert(
    sizeof(WorldVertex) == sizeof(IRenderBackend::WorldMeshVertex),
    "WorldVertex and WorldMeshVertex layout must match for fast memcpy upload path.");
static_assert(std::is_trivially_copyable_v<WorldVertex>, "WorldVertex must be trivially copyable.");
static_assert(
    std::is_trivially_copyable_v<IRenderBackend::WorldMeshVertex>,
    "WorldMeshVertex must be trivially copyable.");

static_assert(std::is_trivially_copyable_v<SpriteInstanceData>, "SpriteInstanceData must be trivially copyable.");

inline constexpr std::size_t kMaxSpriteQuads = 2048;
inline constexpr std::size_t kMaxDebugQuads = 4096;
inline constexpr std::size_t kMaxDebugLines = 8192;
inline constexpr std::size_t kMaxDebugTriangles = 65536;
inline constexpr std::size_t kMaxDebugVertices = kMaxDebugTriangles * 3;
// Shared world path now also carries large animated capture props (e.g. animated pokeball.glb).
// The previous cap could truncate indexed draws in D3D12, producing corrupted/partial meshes.
inline constexpr std::size_t kMaxWorldTriangles = 900000;
inline constexpr std::size_t kMaxWorldVertices = kMaxWorldTriangles * 3;
inline constexpr std::size_t kMaxWorldIndices = kMaxWorldTriangles * 3;
// D3D12 world-material descriptor blocks consume additional shader-visible SRVs
// beyond the raw texture descriptors, so keep extra headroom for prewarmed
// world materials plus runtime-loaded effects.
// Shared by model materials, environment textures, VFX, and UI. Full-content
// startup prewarm can exceed 4096 before the first frontend sprite is loaded.
inline constexpr std::size_t kMaxSrvDescriptors = 16384;
inline constexpr const char* kFallbackSpriteTextureKey = "__fallback_sprite_texture__";
inline constexpr int kGlRepeat = 10497;
inline constexpr int kGlMirroredRepeat = 33648;
inline constexpr int kGlClampToEdge = 33071;

inline std::size_t alignUp(std::size_t value, std::size_t alignment) {
    if (alignment == 0u) return value;
    const std::size_t mask = alignment - 1u;
    return (value + mask) & ~mask;
}

inline std::size_t frameSliceBase(std::uint32_t frameIndex, std::size_t bytesPerFrame) {
    return static_cast<std::size_t>(frameIndex) * bytesPerFrame;
}

inline std::size_t frameSliceEnd(std::uint32_t frameIndex, std::size_t bytesPerFrame) {
    return frameSliceBase(frameIndex, bytesPerFrame) + bytesPerFrame;
}

inline float sanitizeWrapMode(int wrapMode) {
    if (wrapMode == kGlClampToEdge || wrapMode == kGlMirroredRepeat || wrapMode == kGlRepeat) {
        return static_cast<float>(wrapMode);
    }
    return static_cast<float>(kGlRepeat);
}

// b0 contains object transforms and skin metadata; b4 owns shared view/light data.
// Object, material and outline allocations use separate aligned regions.
inline constexpr std::size_t kWorldViewConstantFloats = 40u;
inline constexpr std::size_t kWorldMaterialConstantOffset = 256u;
inline constexpr std::size_t kWorldOutlineConstantOffset = 512u;
inline constexpr std::size_t kWorldViewConstantStride = 256u;
static_assert(kWorldViewConstantFloats*sizeof(float) <= kWorldMaterialConstantOffset);

struct WorldPsConstants {
    float useTexture = 0.0f;
    float wrapS = static_cast<float>(kGlRepeat);
    float wrapT = static_cast<float>(kGlRepeat);
    float alphaMode = 0.0f;
    float alphaCutoff = 0.5f;
    float alphaWindowMin = 0.0f;
    float alphaWindowMax = 1.0f;
    float vertexColorMulR = 1.0f;
    float vertexColorMulG = 1.0f;
    float vertexColorMulB = 1.0f;
    float vertexColorMulA = 1.0f;
    float materialMode = 0.0f;
    float materialTimeSec = 0.0f;
    float materialFlags = 0.0f;
    float materialAtlasWidth = 0.0f;
    float materialAtlasHeight = 0.0f;
    float materialRect0U = 0.0f;
    float materialRect0V = 0.0f;
    float materialRect0W = 1.0f;
    float materialRect0H = 1.0f;
    float materialRect1U = 0.0f;
    float materialRect1V = 0.0f;
    float materialRect1W = 1.0f;
    float materialRect1H = 1.0f;
    float materialFlipbook0Cols = 1.0f;
    float materialFlipbook0Rows = 1.0f;
    float materialFlipbook0Frames = 1.0f;
    float materialFlipbook0Fps = 0.0f;
    float materialFlipbook1Cols = 1.0f;
    float materialFlipbook1Rows = 1.0f;
    float materialFlipbook1Frames = 1.0f;
    float materialFlipbook1Fps = 0.0f;
    float sceneColorPostEnabled = 0.0f;
    float projectedShadowEnabled = 0.0f;
    float projectedShadowSamplingScale = 1.0f;
    float projectedShadowBias = 0.0f;
    // Projected-shadow coordinates are affine/orthographic, so w is exactly
    // one. Store the three meaningful rows instead of a full float4x4. This
    // preserves the established packed layout for the two cloud projection rows.
    // Material constants now use a CBV instead of 56 root DWORDs.
    std::array<float, 4> projectedShadowRowX{
        1.0f, 0.0f, 0.0f, 0.0f};
    std::array<float, 4> projectedShadowRowY{
        0.0f, 1.0f, 0.0f, 0.0f};
    std::array<float, 4> projectedShadowRowZ{
        0.0f, 0.0f, 1.0f, 0.0f};
    std::array<float, 4> lightProjectionUvRowU{
        1.0f, 0.0f, 0.0f, 0.0f};
    std::array<float, 4> lightProjectionUvRowV{
        0.0f, 1.0f, 0.0f, 0.0f};
    std::array<std::uint32_t,4> layered{};
};

static_assert(
    sizeof(WorldPsConstants) == 60u * sizeof(float),
    "D3D12 material constants must match the shader CBV layout.");

inline WorldPsConstants makeWorldPsConstants(
    const IRenderBackend::WorldTextureData *textureData,
    float useTexture,
    float sceneColorPostEnabled = 0,
    const WorldMaterialProfile *profile = nullptr) {
    WorldPsConstants constants;
    constants.useTexture = useTexture;
    constants.sceneColorPostEnabled = sceneColorPostEnabled;
    if (!textureData) return constants;
    constants.wrapS = sanitizeWrapMode(textureData->wrapS);
    constants.wrapT = sanitizeWrapMode(textureData->wrapT);
    constants.alphaMode = static_cast<float>(std::min<std::uint8_t>(2u, textureData->alphaMode));
    constants.alphaCutoff = std::clamp(textureData->alphaCutoff, 0.0f, 1.0f);
    constants.alphaWindowMin = std::clamp(textureData->alphaWindowMin, 0.0f, 1.0f);
    constants.alphaWindowMax = std::clamp(textureData->alphaWindowMax, 0.0f, 1.0f);
    constants.vertexColorMulR = textureData->vertexColorMulR;
    constants.vertexColorMulG = textureData->vertexColorMulG;
    constants.vertexColorMulB = textureData->vertexColorMulB;
    constants.vertexColorMulA = textureData->vertexColorMulA;
    constants.layered[0]=textureData->layeredMaterialIndex;
    constants.layered[1]=engine::render::backend::packWorldDielectricReflectance(textureData->dielectricReflectance);
    constants.materialMode = static_cast<float>(textureData->materialMode);
    constants.materialTimeSec = textureData->materialTimeSec;
    constants.materialFlags = textureData->materialFlags;
    constants.materialAtlasWidth = (std::max)(0.0f, textureData->materialAtlasWidth);
    constants.materialAtlasHeight = (std::max)(0.0f, textureData->materialAtlasHeight);
    constants.materialRect0U = textureData->materialRect0U;
    constants.materialRect0V = textureData->materialRect0V;
    constants.materialRect0W = textureData->materialRect0W;
    constants.materialRect0H = textureData->materialRect0H;
    constants.materialRect1U = textureData->materialRect1U;
    constants.materialRect1V = textureData->materialRect1V;
    constants.materialRect1W = textureData->materialRect1W;
    constants.materialRect1H = textureData->materialRect1H;
    constants.materialFlipbook0Cols = textureData->materialFlipbook0Cols;
    constants.materialFlipbook0Rows = textureData->materialFlipbook0Rows;
    constants.materialFlipbook0Frames = textureData->materialFlipbook0Frames;
    constants.materialFlipbook0Fps = textureData->materialFlipbook0Fps;
    constants.materialFlipbook1Cols = textureData->materialFlipbook1Cols;
    constants.materialFlipbook1Rows = textureData->materialFlipbook1Rows;
    constants.materialFlipbook1Frames = textureData->materialFlipbook1Frames;
    constants.materialFlipbook1Fps = textureData->materialFlipbook1Fps;
    const auto& shadowMatrix = textureData->projectedShadowMatrix;
    constants.projectedShadowRowX = {
        shadowMatrix[0],
        shadowMatrix[4],
        shadowMatrix[8],
        shadowMatrix[12]};
    constants.projectedShadowRowY = {
        shadowMatrix[1],
        shadowMatrix[5],
        shadowMatrix[9],
        shadowMatrix[13]};
    constants.projectedShadowRowZ = {
        shadowMatrix[2],
        shadowMatrix[6],
        shadowMatrix[10],
        shadowMatrix[14]};
    constants.projectedShadowEnabled =
        textureData->projectedShadowEnabled != 0u &&
        textureData->projectedShadowRgba &&
        textureData->projectedShadowWidth > 0 &&
        textureData->projectedShadowHeight > 0
        ? 1.0f
        : 0.0f;
    constants.projectedShadowSamplingScale =
        (std::max)(textureData->projectedShadowSamplingScale, 0.0f);
    constants.projectedShadowBias =
        (std::max)(textureData->projectedShadowBias, 0.0f);
    constants.lightProjectionUvRowU =
        textureData->lightProjectionUvRowU;
    constants.lightProjectionUvRowV =
        textureData->lightProjectionUvRowV;
    // Engine view passes carry dimensions/inverse projection here, not PBR
    // material factors. Project profiles must not repack their constants.
    if (textureData->materialMode == 239 || textureData->materialMode == 246 || textureData->materialMode == 247 || textureData->materialMode == 248) return constants;
    if (textureData->materialMode >= 2u &&
        (!profile || profile->modes[textureData->materialMode].pbrPacking)) {
        const bool hasNormal =
            textureData->normalRgba && textureData->normalWidth > 0 && textureData->normalHeight > 0;
        const bool hasMetallicRoughness =
            textureData->metallicRoughnessRgba &&
            textureData->metallicRoughnessWidth > 0 &&
            textureData->metallicRoughnessHeight > 0;
        const bool hasOcclusion =
            textureData->occlusionRgba && textureData->occlusionWidth > 0 && textureData->occlusionHeight > 0;
        const bool hasEmissive =
            textureData->emissiveRgba && textureData->emissiveWidth > 0 && textureData->emissiveHeight > 0;

        constexpr std::uint32_t retainedMaterialFlags = 4096u | // contact suppression
            engine::render::backend::kWorldCullMaterialBackFaces |
            engine::render::backend::kWorldMirroredMaterialFacing;
        std::uint32_t pbrFlags = static_cast<std::uint32_t>(textureData->materialFlags) & retainedMaterialFlags;
        if (hasNormal) pbrFlags |= 1u << 0;             // useNormalTexture
        if (hasMetallicRoughness) pbrFlags |= 1u << 1;  // useMetallicRoughnessTexture
        if (hasOcclusion) pbrFlags |= 1u << 2;          // useOcclusionTexture
        if (hasEmissive) pbrFlags |= 1u << 3;           // useEmissiveTexture
        constants.materialFlags = static_cast<float>(pbrFlags);

        // PBR factor packing.
        constants.materialAtlasWidth = (std::max)(0.0f, textureData->normalScale);
        constants.materialAtlasHeight = std::clamp(textureData->metallicFactor, 0.0f, 1.0f);
        constants.materialRect0U = std::clamp(textureData->roughnessFactor, 0.0f, 1.0f);
        constants.materialRect0V = std::clamp(textureData->occlusionStrength, 0.0f,
                                              profile ? profile->modes[textureData->materialMode].occlusionMaximum : 1.0f);
        constants.materialRect0W = (std::max)(0.0f, textureData->emissiveFactorR);
        constants.materialRect0H = (std::max)(0.0f, textureData->emissiveFactorG);
        constants.materialRect1U = (std::max)(0.0f, textureData->emissiveFactorB);

        // Camera packing.
        constants.materialRect1V = textureData->cameraPosX;
        constants.materialRect1W = textureData->cameraPosY;
        constants.materialRect1H = textureData->cameraPosZ;
        constants.materialFlipbook0Cols = textureData->cameraForwardX;
        constants.materialFlipbook0Rows = textureData->cameraForwardY;
        constants.materialFlipbook0Frames = textureData->cameraForwardZ;
        constants.materialFlipbook0Fps = textureData->cameraTargetX;
        constants.materialFlipbook1Cols = textureData->cameraTargetY;
        constants.materialFlipbook1Rows = textureData->cameraTargetZ;
    }
    if (profile) applyWorldMaterialConstantOverrides(*profile, textureData->materialMode, textureData, &constants);

    return constants;
}

} // namespace engine::render::d3d12_internal

