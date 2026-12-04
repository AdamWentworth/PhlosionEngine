#pragma once

#include "ProjectDescriptor.h"
#include "engine/models/PhlosionModelObject.h"

namespace engine::editor {

struct StaticModelImportResult {
    std::string assetPath;
    std::uint32_t vertices = 0;
    std::uint32_t triangles = 0;
    models::ModelCookStats bytes;
};

std::string suggestStaticModelImportId(std::string_view name);

std::vector<std::string> staticModelImportMounts(const ProjectDescriptor& project, const AssetBrowserSources& sources);

// Imports one glTF scene into a new model package on a project-owned mount.
// The source stays where it was and the cooked package records its input hashes.
// Outputs are assigned on success only.
bool importStaticModel(const std::filesystem::path& projectRoot, const ProjectDescriptor& project,
    const AssetBrowserSources& sources, std::string_view mountId, std::string_view assetId,
    const std::filesystem::path& sourcePath, StaticModelImportResult& result, std::string* error = nullptr);

} // namespace engine::editor
