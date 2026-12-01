#include "EditorAssetBrowser.h"

#include "EditorProjectPlugin.h"

namespace engine::editor {

void appendProjectAssets(const IEditorProjectRuntime& runtime, std::vector<WorkspaceAsset>& assets) {
    const auto count = runtime.assetCount();
    assets.reserve(assets.size() + count);
    for (std::size_t index = 0; index < count; ++index) {
        const auto asset = runtime.asset(index);
        if (!asset.id || !asset.displayName || !asset.typeName || !asset.path) {
            continue;
        }
        const std::string description = asset.description ? asset.description : "";
        assets.push_back({
            .id = asset.id,
            .displayName = asset.displayName,
            .typeName = asset.typeName,
            .category = asset.category ? asset.category : "Project Assets",
            .path = asset.path,
            .previewable3d = asset.previewable,
            .sceneInstantiable = asset.sceneInstantiable,
            .properties = {
                {"Asset type", asset.typeName},
                {"Contains", description.empty() ? "Project-defined runtime asset" : description},
                {"Format", "Project runtime"},
                {"Project path", asset.path}
            },
            .projectRuntimeAsset = true
        });
    }
    std::stable_sort(assets.begin(), assets.end(), [](const WorkspaceAsset& left, const WorkspaceAsset& right) {
        if (left.category != right.category) {
            return left.category < right.category;
        }
        if (left.displayName != right.displayName) {
            return left.displayName < right.displayName;
        }
        return left.path < right.path;
    });
}

std::string resolveAssetPreviewPath(const std::filesystem::path& projectRoot, const WorkspaceAsset& asset) {
    return asset.path.find("://") != std::string::npos
        ? asset.path : (projectRoot / asset.path).lexically_normal().string();
}

} // namespace engine::editor
