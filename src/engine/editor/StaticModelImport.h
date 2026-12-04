#pragma once

#include "ProjectDescriptor.h"
#include "engine/models/PhlosionModelObject.h"

namespace engine::editor {

struct StaticModelImportRequest {
    std::string mountId;
    std::string assetId;
    std::filesystem::path source;
    std::optional<std::uint64_t> expectedCookedHash;
};

struct StaticModelImportResult {
    std::string assetPath;
    std::uint32_t vertices = 0;
    std::uint32_t triangles = 0;
    models::ModelCookStats bytes;
};

std::string suggestStaticModelImportId(std::string_view name);
std::optional<std::uint64_t> parseStaticModelCookedHash(std::string_view value);

std::vector<std::string> staticModelImportMounts(const ProjectDescriptor& project, const AssetBrowserSources& sources);

// An expected cooked hash requests a guarded update to a previous Forge import.
// The source stays where it was and the cooked package records its input hashes.
bool importStaticModel(const std::filesystem::path& projectRoot, const ProjectDescriptor& project,
    const AssetBrowserSources& sources, const StaticModelImportRequest& request,
    StaticModelImportResult& result, std::string* error = nullptr);

} // namespace engine::editor
