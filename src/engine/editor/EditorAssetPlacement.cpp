#include "EditorAssetPlacement.h"

#include "engine/assets/phlosion/PhlosionBinaryCodec.h"
#include "engine/assets/phlosion/PhlosionResourceContainer.h"
#include "engine/editor/EditorAssetBrowser.h"
#include "engine/editor/EditorProjectPlugin.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <format>
#include <fstream>
#include <stdexcept>

namespace engine::editor {

std::string scenePlacementLayoutRevision(const IEditorProjectRuntime& runtime) {
    struct LayoutState {
        std::string id;
        std::array<float, 3> translation;
        std::array<float, 3> rotation;
        std::array<float, 3> scale;
        bool suppressed;
    };
    const auto count = runtime.layoutObjectCount();
    std::vector<LayoutState> objects;
    objects.reserve(count);
    for (std::size_t index = 0; index < count; ++index) {
        const auto object = runtime.layoutObject(index);
        if (object.stableId && *object.stableId) {
            objects.push_back({object.stableId, object.translation, object.rotationDegrees,
                               object.scale, object.suppressed});
        }
    }
    std::ranges::sort(objects, {}, &LayoutState::id);
    assets::phrc::BinaryWriter writer;
    for (const auto& object : objects) {
        writer.string(object.id);
        for (const auto& vector : {object.translation, object.rotation, object.scale}) {
            for (const float value : vector) writer.f32(value == 0.0f ? 0.0f : value);
        }
        writer.u8(object.suppressed);
    }
    return std::format("v1-{:016x}", assets::phrc::contentHash64(writer.take()));
}

GuardedAssetPlacementPlan GuardedAssetPlacementPlan::read(const std::filesystem::path& path) {
    std::ifstream stream(path, std::ios::binary);
    if (!stream) {
        throw std::runtime_error("Could not read asset placement plan " + path.generic_string() + '.');
    }
    const auto document = nlohmann::json::parse(stream);
    const bool hasLayoutRevision = document.contains("expected_layout_revision");
    if (!document.is_object() || document.size() != (hasLayoutRevision ? 8u : 7u) ||
        document.value("schema", "") != "phlosion-asset-placement-plan-v1") {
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
    if (hasLayoutRevision) {
        plan.expectedLayoutRevision_ = document.at("expected_layout_revision").get<std::string>();
        const std::string_view revision = plan.expectedLayoutRevision_;
        if (!revision.starts_with("v1-") || revision.size() != 19 ||
            revision.find_first_not_of("0123456789abcdef", 3) != std::string_view::npos) {
            throw std::runtime_error("Invalid layout revision. Prepare the placement plan again.");
        }
    }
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
    if (!expectedLayoutRevision_.empty() && expectedLayoutRevision_ != scenePlacementLayoutRevision(runtime)) {
        throw std::runtime_error("The scene layout changed after review. Prepare the placement plan again.");
    }
    return *asset;
}

} // namespace engine::editor
