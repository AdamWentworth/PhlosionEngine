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

// Placement templates have stable IDs accepted by instantiateAsset.
// Use this category to publish an entry without creating a dedicated shelf.
inline constexpr char kEditorPlaceActorAllClasses[] = "All Classes";

// The project owns the returned entries until the next call to this provider.
struct EditorPlaceActorEntry {
    const char* id;
    const char* name;
    const char* category;
};
struct EditorPlaceActorCatalog {
    const EditorPlaceActorEntry* data = nullptr;
    std::size_t size = 0;
};
inline constexpr char kEditorPlaceActorCatalogSymbol[] = "phlosionEditorPlaceActorCatalogV1";
using EditorPlaceActorCatalogFn = EditorPlaceActorCatalog (*)(const IEditorProjectRuntime*);

std::string scenePlacementLayoutRevision(const IEditorProjectRuntime& runtime);

class GuardedAssetPlacementPlan {
public:
    static GuardedAssetPlacementPlan read(const std::filesystem::path& path);
    bool hasLayoutRevision() const { return !expectedLayoutRevision_.empty(); }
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
