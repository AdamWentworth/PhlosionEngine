#include "engine/render/WorldPlanarCapture.h"
#include "engine/render/D3D12RenderBackend.h"
#include "engine/render/d3d12/D3D12RenderBackendInternal.h"
#include "engine/core/Environment.h"

#include <cstring>
#include <limits>
#include <string>

#if defined(_WIN32)
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <d3d12.h>
#endif

#if defined(_WIN32)
using namespace engine::render::d3d12_internal;
#endif

#if defined(_WIN32)

namespace {

bool worldMeshCacheUseDefaultHeap() {
    static const bool enabled = []() -> bool {
        const auto env = engine::env::get("PHLOSION_D3D12_MESH_CACHE_DEFAULT_HEAP");
        if (!env.has_value()) return true;
        const std::string raw = *env;
        if (raw == "0" || raw == "false" || raw == "FALSE" || raw == "off" || raw == "OFF") {
            return false;
        }
        return true;
    }();
    return enabled;
}

} // namespace

#endif

void D3D12RenderBackend::drawWorldIndexedMeshCached(const char* geometryKey,
                                                    const WorldMeshVertex* vertices,
                                                    std::size_t vertexCount,
                                                    const std::uint32_t* indices,
                                                    std::size_t indexCount,
                                                    const float* viewProjectionMatrix4x4,
                                                    int surfaceWidth,
                                                    int surfaceHeight) {
#if defined(_WIN32)
    flushWorldDrawPackets();
#endif
#if defined(_WIN32)
    if (!geometryKey || geometryKey[0] == '\0') {
        drawWorldIndexedMesh(
            vertices,
            vertexCount,
            indices,
            indexCount,
            viewProjectionMatrix4x4,
            surfaceWidth,
            surfaceHeight);
        return;
    }
    CachedWorldMesh* cached = ensureCachedWorldMesh(geometryKey, vertices, vertexCount, indices, indexCount);
    if (!cached || !cached->valid) {
        if (worldScopes_.active()) return;
        drawWorldIndexedMesh(
            vertices,
            vertexCount,
            indices,
            indexCount,
            viewProjectionMatrix4x4,
            surfaceWidth,
            surfaceHeight);
        return;
    }
    drawWorldIndexedMeshCachedInternal(*cached, viewProjectionMatrix4x4, surfaceWidth, surfaceHeight);
#else
    (void)geometryKey;
    (void)vertices;
    (void)vertexCount;
    (void)indices;
    (void)indexCount;
    (void)viewProjectionMatrix4x4;
    (void)surfaceWidth;
    (void)surfaceHeight;
#endif
}

void D3D12RenderBackend::prewarmWorldIndexedMeshCached(const char* geometryKey,
                                                       const WorldMeshVertex* vertices,
                                                       std::size_t vertexCount,
                                                       const std::uint32_t* indices,
                                                       std::size_t indexCount) {
#if defined(_WIN32)
    (void)ensureCachedWorldMesh(geometryKey, vertices, vertexCount, indices, indexCount);
#else
    (void)geometryKey;
    (void)vertices;
    (void)vertexCount;
    (void)indices;
    (void)indexCount;
#endif
}

void D3D12RenderBackend::prewarmWorldTextureData(const WorldTextureData* texture) {
#if defined(_WIN32)
    if (!texture) return;

    std::uint32_t descriptorBlockIndex = 0u;
    float useTexture = 0.0f;
    (void)prepareWorldMaterialDescriptorBlock(
        texture,
        /*logPbrBinding=*/false,
        descriptorBlockIndex,
        useTexture);
    if (!texture->environment.skyDraw) {
        // Resolve profile overrides just as the eventual draw does. Prewarm both
        // scene-color modes so pass activation cannot introduce compilation.
        for (const bool sceneColor : {false, true}) {
            const float mode = makeWorldPsConstants(texture, useTexture, sceneColor, &worldMaterialProfile_).materialMode;
            const bool portableEffect = mode >= 250.0f && mode <= 255.0f;
            if (mode >= 1.5f && (mode < 249.5f || portableEffect) && !(mode > 2.5f && mode < 3.5f))
                (void)ensureWorldPointLightPipeline(mode, worldPipelineVariant(texture), sceneColor);
        }
    }
#else
    (void)texture;
#endif
}

// Keep static vertices and indices out of the per-frame dynamic buffers.
#if defined(_WIN32)
D3D12RenderBackend::CachedWorldMesh* D3D12RenderBackend::ensureCachedWorldMesh(
    const char* geometryKey,
    const WorldMeshVertex* vertices,
    std::size_t vertexCount,
    const std::uint32_t* indices,
    std::size_t indexCount) {
    engine::render::WorldResourceScopeState::AssetResources assets(worldScopes_);
    engine::render::WorldResourceScopeState::AllocationAttempt attempt(worldScopes_);
    if (!worldScopes_.admitted()) return nullptr;
    if (!geometryKey || geometryKey[0] == '\0' || !vertices || !indices || vertexCount == 0 || indexCount < 3u) {
        return nullptr;
    }
    if (!device_) return nullptr;

    std::uint64_t payloadBytes = 0;
    if (!engine::render::worldGeometryPayload(vertexCount, sizeof(WorldVertex), indexCount, payloadBytes)) return nullptr;
    const std::string key = worldScopes_.key(geometryKey);
    const std::size_t vertexBytes = vertexCount * sizeof(WorldVertex);
    const std::size_t indexBytes = indexCount * sizeof(std::uint32_t);
    constexpr auto maxView = (std::numeric_limits<UINT>::max)();
    if (vertexBytes > maxView || indexBytes > maxView || payloadBytes > (std::numeric_limits<std::size_t>::max)())
        return nullptr;

    auto existing = cachedWorldMeshes_.find(key);
    if (existing != cachedWorldMeshes_.end()) {
        CachedWorldMesh& mesh = existing->second;
        if (mesh.valid &&
            mesh.vertexCount == vertexCount &&
            mesh.indexCount == indexCount &&
            mesh.vertexBytes == vertexBytes &&
            mesh.indexBytes == indexBytes) {
            attempt.success();
            return &mesh;
        }
        if (worldScopes_.active()) return nullptr;
        cachedWorldMeshes_.erase(existing);
    }

    if (!worldScopes_.admit(payloadBytes)) return nullptr;
    const auto createBuffer = [&](D3D12_HEAP_TYPE heapType,
                                  std::size_t sizeBytes,
                                  D3D12_RESOURCE_STATES initialState,
                                  Microsoft::WRL::ComPtr<ID3D12Resource>& outRes) -> bool {
        D3D12_HEAP_PROPERTIES heapProps{};
        heapProps.Type = heapType;
        heapProps.CPUPageProperty = D3D12_CPU_PAGE_PROPERTY_UNKNOWN;
        heapProps.MemoryPoolPreference = D3D12_MEMORY_POOL_UNKNOWN;
        heapProps.CreationNodeMask = 1;
        heapProps.VisibleNodeMask = 1;

        D3D12_RESOURCE_DESC desc{};
        desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        desc.Alignment = 0;
        desc.Width = static_cast<UINT64>(sizeBytes);
        desc.Height = 1;
        desc.DepthOrArraySize = 1;
        desc.MipLevels = 1;
        desc.Format = DXGI_FORMAT_UNKNOWN;
        desc.SampleDesc.Count = 1;
        desc.SampleDesc.Quality = 0;
        desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        desc.Flags = D3D12_RESOURCE_FLAG_NONE;

        return SUCCEEDED(device_->CreateCommittedResource(
            &heapProps,
            D3D12_HEAP_FLAG_NONE,
            &desc,
            initialState,
            nullptr,
            IID_PPV_ARGS(outRes.ReleaseAndGetAddressOf())));
    };

    CachedWorldMesh mesh{};
    mesh.scope = worldScopes_.active();
    // Cached geometry is immutable. Keep it in GPU-local memory for scoped
    // scenes too; reading large static meshes from the upload heap every pass
    // adds PCIe traffic. The copy completes before temporary uploads are freed,
    // and scope collection waits for the queue before releasing these buffers.
    const bool canUseDefaultHeapCache =
        worldMeshCacheUseDefaultHeap() &&
        device_ && commandQueue_ && fence_ && fenceEvent_;

    // Both ranges are immutable for the same lifetime, use the same
    // resource state, and can share one allocation and one upload.
    static_assert(sizeof(WorldVertex) % sizeof(std::uint32_t) == 0);
    const auto bytes = static_cast<std::size_t>(payloadBytes);
    Microsoft::WRL::ComPtr<ID3D12Resource> upload;
    if (!createBuffer(D3D12_HEAP_TYPE_UPLOAD, bytes, D3D12_RESOURCE_STATE_GENERIC_READ, upload)) return nullptr;
    void* mapped = nullptr;
    D3D12_RANGE readRange{0, 0};
    if (FAILED(upload->Map(0, &readRange, &mapped)) || !mapped) return nullptr;
    std::memcpy(mapped, vertices, vertexBytes);
    std::memcpy(static_cast<unsigned char*>(mapped) + vertexBytes, indices, indexBytes);
    D3D12_RANGE written{0, bytes};
    upload->Unmap(0, &written);

    if (canUseDefaultHeapCache) {
        // Buffers start in COMMON. The first copy promotes this one to COPY_DEST.
        if (!createBuffer(D3D12_HEAP_TYPE_DEFAULT, bytes, D3D12_RESOURCE_STATE_COMMON, mesh.geometry)) return nullptr;
        Microsoft::WRL::ComPtr<ID3D12CommandAllocator> copyAllocator;
        if (FAILED(device_->CreateCommandAllocator(
                D3D12_COMMAND_LIST_TYPE_DIRECT,
                IID_PPV_ARGS(copyAllocator.ReleaseAndGetAddressOf()))) ||
            !copyAllocator) {
            return nullptr;
        }
        Microsoft::WRL::ComPtr<ID3D12GraphicsCommandList> copyList;
        if (FAILED(device_->CreateCommandList(
                0,
                D3D12_COMMAND_LIST_TYPE_DIRECT,
                copyAllocator.Get(),
                nullptr,
                IID_PPV_ARGS(copyList.ReleaseAndGetAddressOf()))) ||
            !copyList) {
            return nullptr;
        }

        copyList->CopyBufferRegion(mesh.geometry.Get(), 0, upload.Get(), 0, bytes);
        D3D12_RESOURCE_BARRIER barrier{};
        barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        barrier.Transition.pResource = mesh.geometry.Get();
        barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
        barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_DEST;
        barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_GENERIC_READ;
        copyList->ResourceBarrier(1, &barrier);

        if (FAILED(copyList->Close())) return nullptr;
        ID3D12CommandList* lists[] = {copyList.Get()};
        commandQueue_->ExecuteCommandLists(1, lists);

        const std::uint64_t signalValue = ++fenceValue_;
        if (FAILED(commandQueue_->Signal(fence_.Get(), signalValue))) return nullptr;
        if (fence_->GetCompletedValue() < signalValue) {
            if (FAILED(fence_->SetEventOnCompletion(signalValue, static_cast<HANDLE>(fenceEvent_)))) {
                return nullptr;
            }
            WaitForSingleObject(static_cast<HANDLE>(fenceEvent_), INFINITE);
        }
    } else {
        mesh.geometry = std::move(upload);
    }

    mesh.vertexGpuAddress = mesh.geometry->GetGPUVirtualAddress();
    mesh.indexGpuAddress = mesh.vertexGpuAddress + vertexBytes;
    mesh.vertexCount = vertexCount;
    mesh.indexCount = indexCount;
    mesh.vertexBytes = vertexBytes;
    mesh.indexBytes = indexBytes;
    mesh.valid = true;

    auto [it, _] = cachedWorldMeshes_.emplace(key, std::move(mesh));
    engine::render::WorldResourceCounts counts;
    counts.geometryBuffers = 1;
    counts.payloadBytes = payloadBytes;
    const auto geometryDesc = it->second.geometry->GetDesc();
    counts.apiAllocationBytes = device_->GetResourceAllocationInfo(0, 1, &geometryDesc).SizeInBytes;
    worldScopes_.commit(counts);
    attempt.success();
    return &it->second;
}

void D3D12RenderBackend::drawWorldIndexedMeshCachedInternal(const CachedWorldMesh& mesh,
                                                            const float* viewProjectionMatrix4x4,
                                                            int surfaceWidth,
                                                            int surfaceHeight) {
#if defined(_WIN32)
    flushWorldDrawPackets();
#endif
    if (worldPlanarReflection_[4][3]<0 && !worldShadowActive_) {
        viewProjectionMatrix4x4=worldPlanarReflectionView_.viewProjection.data();
        surfaceWidth=worldPlanarReflectionView_.width; surfaceHeight=worldPlanarReflectionView_.heightPixels;
    }
    if (!recording_ || !viewProjectionMatrix4x4) return;
    if (!mesh.valid || !mesh.geometry || mesh.indexCount < 3u) return;
    if (surfaceWidth <= 0 || surfaceHeight <= 0) return;
    if (!worldPipelineState_ ||
        !worldRootSignature_ ||
        !worldVsConstantBuffer_ ||
        !worldSkinMatrixBuffer_ ||
        !commandList_ ||
        !srvHeap_) {
        return;
    }
    if (!worldVsConstantMappedData_) return;
    std::uint32_t materialDescriptorBlockIndex = 0u;
    float useTexture = 0.0f;
    if (!prepareWorldMaterialDescriptorBlock(
            nullptr,
            /*logPbrBinding=*/false,
            materialDescriptorBlockIndex,
            useTexture)) {
        return;
    }

    D3D12_VIEWPORT vp{};
    vp.TopLeftX = 0.0f;
    vp.TopLeftY = 0.0f;
    vp.Width = static_cast<float>(surfaceWidth);
    vp.Height = static_cast<float>(surfaceHeight);
    vp.MinDepth = 0.0f;
    vp.MaxDepth = 1.0f;
    D3D12_RECT scissor{0, 0, surfaceWidth, surfaceHeight};
    if(!worldShadowActive_ && worldPlanarReflection_[4][3]<0) {
        const auto bounds=worldHazeActive_
            ? engine::render::worldPlanarHazeScissor(worldPlanarScissor_,worldPlanarReflectionView_,surfaceWidth,surfaceHeight)
            : worldPlanarScissor_;
        scissor={bounds[0],bounds[1],bounds[2],bounds[3]};
    }

    commandList_->RSSetViewports(1, &vp);
    commandList_->RSSetScissorRects(1, &scissor);

    ID3D12DescriptorHeap* heaps[] = {srvHeap_.Get()};
    commandList_->SetDescriptorHeaps(1, heaps);
    commandList_->SetGraphicsRootSignature(worldRootSignature_.Get());
    if(worldSurfaceActive_)bindWorldSurfaceMotion();
    bindWorldDiffuseProbes();
    static constexpr float kIdentity[16] = {
        1.0f, 0.0f, 0.0f, 0.0f,
        0.0f, 1.0f, 0.0f, 0.0f,
        0.0f, 0.0f, 1.0f, 0.0f,
        0.0f, 0.0f, 0.0f, 1.0f};
    const auto& preparedView = resolvePreparedWorldView(nullptr);
    const std::size_t vsConstantsWriteOffset =
        alignUp(static_cast<std::size_t>(worldVsConstantFrameOffset_), 256u);
    const std::size_t vsConstantsFrameEnd =
        static_cast<std::size_t>(worldVsConstantFrameBaseOffset_) +
        static_cast<std::size_t>(worldVsConstantBufferBytesPerFrame_);
    if (vsConstantsWriteOffset + kWorldViewConstantStride > vsConstantsFrameEnd) return;
    float vsConstants[kWorldViewConstantFloats] = {};
    std::memcpy(vsConstants, viewProjectionMatrix4x4, sizeof(float) * 16u);
    std::memcpy(vsConstants + 16u, kIdentity, sizeof(float) * 16u);
    vsConstants[32] = 0.0f;
    vsConstants[33] = 0.0f;
    vsConstants[34] = 0.0f;
    vsConstants[35] = 0.0f;
    std::memcpy(
        worldVsConstantMappedData_ + vsConstantsWriteOffset,
        vsConstants,
        sizeof(vsConstants));
    commandList_->SetGraphicsRootConstantBufferView(24, preparedView.address);
    commandList_->SetGraphicsRootConstantBufferView(
        0,
        worldVsConstantBufferGpuAddress_ + static_cast<std::uint64_t>(vsConstantsWriteOffset));
    commandList_->SetGraphicsRootShaderResourceView(
        2,
        worldSkinMatrixBufferGpuAddress_ +
            static_cast<std::uint64_t>(worldSkinMatrixFrameBaseOffset_));
    commandList_->SetGraphicsRootShaderResourceView(
        4,
        worldInstanceBufferGpuAddress_ +
            static_cast<std::uint64_t>(worldInstanceFrameBaseOffset_));
    const WorldPsConstants worldPs = makeWorldPsConstants(
        nullptr, useTexture, worldSceneColorPassActive_, &worldMaterialProfile_);
    bindWorldMaterialConstants(&worldPs, vsConstantsWriteOffset);
    D3D12_GPU_DESCRIPTOR_HANDLE materialHandle = srvHeap_->GetGPUDescriptorHandleForHeapStart();
    materialHandle.ptr += static_cast<SIZE_T>(materialDescriptorBlockIndex) *
                          static_cast<SIZE_T>(srvDescriptorSize_);
    commandList_->SetGraphicsRootDescriptorTable(3, materialHandle);
    D3D12_GPU_DESCRIPTOR_HANDLE displacementHandle = materialHandle;
    displacementHandle.ptr += static_cast<SIZE_T>(srvDescriptorSize_);
    commandList_->SetGraphicsRootDescriptorTable(5, displacementHandle);
    frameIndexedD3d12DescriptorTableSets_ += 1u;
    commandList_->SetPipelineState(worldLocalReflection_[0][3]==engine::render::worldLocalReflectionGeometryMode
        ? ensureWorldPointLightPipeline(worldPs.materialMode, 0) : worldPipelineState_.Get());
    ++frameIndexedD3d12PsoSets_;
    commandList_->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);

    D3D12_VERTEX_BUFFER_VIEW vbv{};
    vbv.BufferLocation = mesh.vertexGpuAddress;
    vbv.StrideInBytes = worldVertexStride_;
    vbv.SizeInBytes = static_cast<UINT>(mesh.vertexBytes);
    commandList_->IASetVertexBuffers(0, 1, &vbv);

    D3D12_INDEX_BUFFER_VIEW ibv{};
    ibv.BufferLocation = mesh.indexGpuAddress;
    ibv.Format = DXGI_FORMAT_R32_UINT;
    ibv.SizeInBytes = static_cast<UINT>(mesh.indexBytes);
    commandList_->IASetIndexBuffer(&ibv);
    commandList_->DrawIndexedInstanced(static_cast<UINT>(mesh.indexCount), 1, 0, 0, 0);
    ++frameDrawCalls_;
    frameTriangles_ += static_cast<std::uint64_t>(mesh.indexCount / 3u);
    worldVsConstantFrameOffset_ = std::max(worldVsConstantFrameOffset_,static_cast<UINT>(vsConstantsWriteOffset + kWorldViewConstantStride));
}
#endif
