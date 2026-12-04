#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace engine::assets::phrc { struct Dependency; }

namespace engine::models {

struct ModelTextureDependency {
    std::string assetId;
    std::string physicalPath;
    std::uint64_t expectedContentHash = 0u;
    std::uint64_t byteCount = 0u;
};

namespace texture_dependency_store {

// Shared texture identities partition byte-identical KTX2 payloads when their
// sampling or material semantics are incompatible.
std::string sharedAssetId(
    const std::vector<std::uint8_t>& bytes,
    std::uint64_t semanticHash);

bool publishShared(
    const std::filesystem::path& cookedRoot,
    std::string_view assetId,
    const std::vector<std::uint8_t>& bytes,
    std::uint64_t semanticHash,
    std::string* outError = nullptr);

// Resolves the same shared and legacy layouts used by the loader without
// opening the image. Catalogs can inspect bindings independently of the payload.
bool resolveDependencyPath(const std::filesystem::path& materialDirectory, std::string_view assetId,
    std::filesystem::path& outPhysicalPath, std::string* outError = nullptr);

// Reads both the shared layout and the schema-1 private texture layout so old
// cooked objects remain loadable while runtime GLB compatibility is retired.
bool readDependency(
    const std::filesystem::path& materialDirectory,
    std::string_view assetId,
    std::filesystem::path& outPhysicalPath,
    std::vector<std::uint8_t>& outBytes,
    std::string* outError = nullptr);

bool verifyDependency(const std::filesystem::path& materialDirectory,
    const assets::phrc::Dependency& dependency, ModelTextureDependency& out,
    std::string* outError = nullptr);

} // namespace texture_dependency_store
} // namespace engine::models
