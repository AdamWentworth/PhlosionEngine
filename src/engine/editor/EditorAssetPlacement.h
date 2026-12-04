#pragma once

#include <filesystem>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace engine::editor {

class IEditorProjectRuntime;
struct WorkspaceAsset;

// Coordinates are relative to the last rendered native Scene surface, in physical pixels.
struct EditorSceneAssetDrop {
    float x = 0;
    float y = 0;
    int width = 0;
    int height = 0;
};

using DropEditorSceneAssetFn = bool (*)(IEditorProjectRuntime*, const char*, const EditorSceneAssetDrop*,
                                       std::string*, std::string*);
inline constexpr char kDropEditorSceneAssetSymbol[] = "phlosionDropEditorSceneAssetV1";

std::string scenePlacementLayoutRevision(const IEditorProjectRuntime& runtime);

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
    std::string expectedLayoutRevision_;
};

} // namespace engine::editor
