#include "EditorAssetPlacement.h"

#include "engine/editor/EditorAssetBrowser.h"
#include "engine/editor/EditorProjectPlugin.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <fstream>
#include <stdexcept>

namespace engine::editor {

GuardedAssetPlacementPlan GuardedAssetPlacementPlan::read(const std::filesystem::path& path) {
    std::ifstream stream(path, std::ios::binary);
    if (!stream) {
        throw std::runtime_error("Could not read asset placement plan " + path.generic_string() + '.');
    }
    const auto document = nlohmann::json::parse(stream);
    if (!document.is_object() || document.size() != 7 || document.value("schema", "") != "phlosion-asset-placement-plan-v1") {
        throw std::runtime_error("Use the phlosion-asset-placement-plan-v1 schema.");
    }
    GuardedAssetPlacementPlan plan;
    plan.projectId_ = document.at("project_id").get<std::string>();
    plan.sceneId_ = document.at("scene_id").get<std::string>();
    plan.assetId_ = document.at("asset_id").get<std::string>();
    plan.assetPath_ = document.at("asset_path").get<std::string>();
    plan.assetType_ = document.at("asset_type").get<std::string>();
    plan.expectedObjects_ = document.at("expected_object_ids").get<std::vector<std::string>>();
    std::ranges::sort(plan.expectedObjects_);
    if (plan.projectId_.empty() || plan.sceneId_.empty() || plan.assetId_.empty() ||
        (!plan.expectedObjects_.empty() && plan.expectedObjects_.front().empty()) ||
        std::ranges::adjacent_find(plan.expectedObjects_) != plan.expectedObjects_.end()) {
        throw std::runtime_error("Asset placement plans require a project, scene, asset, and distinct existing object IDs.");
    }
    return plan;
}

const WorkspaceAsset& GuardedAssetPlacementPlan::resolve(std::string_view projectId, std::string_view sceneId,
    std::span<const WorkspaceAsset> assets, const IEditorProjectRuntime& runtime) const {
    if (projectId_ != projectId || sceneId_ != sceneId) {
        throw std::runtime_error("The placement plan belongs to a different project or scene.");
    }
    const auto asset = std::ranges::find(assets, assetId_, &WorkspaceAsset::id);
    if (asset == assets.end() || std::ranges::find(asset + 1, assets.end(), assetId_, &WorkspaceAsset::id) != assets.end() ||
        !asset->sceneInstantiable || asset->path != assetPath_ || asset->typeName != assetType_) {
        throw std::runtime_error("The planned asset changed or is unavailable for scene placement. Prepare the plan again.");
    }

    std::vector<std::string> current;
    const auto count = runtime.layoutObjectCount();
    current.reserve(count);
    for (std::size_t index = 0; index < count; ++index) {
        const auto object = runtime.layoutObject(index);
        if (object.stableId && *object.stableId) {
            current.emplace_back(object.stableId);
        }
    }
    std::ranges::sort(current);
    if (current != expectedObjects_) {
        throw std::runtime_error("The scene's object list changed. Prepare the placement plan again.");
    }
    return *asset;
}

} // namespace engine::editor
