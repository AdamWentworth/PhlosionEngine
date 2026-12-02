#pragma once

#include <filesystem>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace engine::editor {

class IEditorProjectRuntime;
struct WorkspaceAsset;

class GuardedAssetPlacementPlan {
public:
    static GuardedAssetPlacementPlan read(const std::filesystem::path& path);
    const WorkspaceAsset& resolve(std::string_view projectId, std::string_view sceneId,
                                 std::span<const WorkspaceAsset> assets, const IEditorProjectRuntime& runtime) const;

private:
    std::string projectId_;
    std::string sceneId_;
    std::string assetId_;
    std::string assetPath_;
    std::string assetType_;
    std::vector<std::string> expectedObjects_;
};

} // namespace engine::editor
