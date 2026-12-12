#pragma once

#include "engine/models/ModelData.h"
#include "engine/models/PhlosionTextureDependencyStore.h"

#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace engine::models {

inline constexpr char kCookedRoot[] = "content/phlosion";

struct ModelCookStats {
    std::uint64_t sourceBytes = 0u;
    std::uint64_t cookedBytes = 0u;
    std::uint32_t textureCount = 0u;
};

struct ModelCookSource {
    std::string path;
    std::uint64_t bytes = 0;
    std::uint64_t contentHash = 0;
};

struct ModelCookOptions {
    std::span<const ModelCookSource> sources{};
    bool replaceExisting = true;
    // Publish immutable child files first, then replace the root only if its
    // bytes still match. Existing readers keep access to the prior children.
    std::optional<std::string_view> expectedRoot{};
};

std::string objectPathForModel(
    const std::string& sourceModelPath,
    const std::string& cookedRoot = kCookedRoot);

bool cookModelObject(
    const std::string& sourceModelPath,
    const engine::models::MeshData& source,
    const std::string& cookedRoot,
    std::string_view prefabKind,
    ModelCookStats& outStats,
    std::string* outError = nullptr);

bool cookModelObject(
    const std::string& sourceModelPath,
    const MeshData& source,
    const std::string& cookedRoot,
    std::string_view prefabKind,
    const ModelCookOptions& options,
    ModelCookStats& outStats,
    std::string* outError = nullptr);

bool loadModelObject(
    const std::string& phloPath,
    engine::models::MeshData& out,
    std::string* outError = nullptr);

// Read the revision from the same root as the decoded immutable dependencies.
bool loadStaticModelImport(const std::filesystem::path& path, MeshData& out,
                           std::uint64_t& revision, std::string* outError = nullptr);

// Reads just the mesh and bind pose for lightweight editor previews.
bool loadModelPreviewGeometry(const std::filesystem::path& phloPath, MeshData& out);

bool listModelObjectTextureDependencies(
    const std::string& phloPath,
    std::vector<ModelTextureDependency>& out,
    std::string* outError = nullptr);

struct CookedMaterialTextureBinding {
    std::string channel;
    std::string assetId;
    int width;
    int height;
};

struct CookedMaterialSlot {
    std::vector<CookedMaterialTextureBinding> textures;
};

// Inspects bindings in the same PHMAT payload used by the runtime, without
// decoding the images or opening the texture dependencies.
bool inspectCookedMaterialSlots(const std::vector<std::uint8_t>& bytes,
    std::vector<CookedMaterialSlot>& slots, std::string* error = nullptr);
bool inspectCookedJointNames(const std::vector<std::uint8_t>& bytes, std::uint32_t schemaVersion,
    std::vector<std::string>& joints, std::string* error = nullptr);

} // namespace engine::models
