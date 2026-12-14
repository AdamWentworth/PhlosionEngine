#pragma once

#include "engine/editor/EditorMeshTint.h"

#include <optional>

namespace engine::editor {

// Sources refer to authored slots, never to another placement's overrides.
struct MeshMaterialLink {
    std::string asset;
    std::uint32_t slot = 0;
    bool baseColorOnly = false;
    bool needsReview = false; // The stored assignment is dormant after a reimport.
    bool operator==(const MeshMaterialLink&) const = default;
};
struct MeshMaterialSource {
    std::string asset;
    std::string revision;
    std::uint32_t slot = 0;
    std::string label;
    bool hasBaseColorMap = false;
    std::vector<std::uint8_t> preview; // Same RGB layout as MeshSlotTint.
    bool operator==(const MeshMaterialSource&) const = default;
};
struct MeshMaterialSlot {
    std::uint32_t index = 0;
    std::string label;
    bool editable = true; // A missing or incompatible slot can still be restored.
    std::vector<std::optional<MeshMaterialLink>> assignments; // In target order.
    bool operator==(const MeshMaterialSlot&) const = default;
};
struct MeshMaterialSelection {
    std::string asset;
    std::string revision;
    std::vector<std::string> targets;
    std::vector<MeshMaterialSlot> slotsByIndex;
    std::vector<MeshMaterialSource> sources;
    bool operator==(const MeshMaterialSelection&) const = default;
};
struct MeshMaterialEdit {
    std::uint32_t slot = 0;
    std::optional<MeshMaterialLink> assignment; // Empty restores the imported material.
};

// Inspect on demand. The project must revalidate the selection and sources
// before applying one undoable edit. Older projects omit this extension.
struct EditorMeshMaterialTools {
    bool (*available)(const IEditorProjectRuntime*, MeshTintTargets) = nullptr;
    bool (*inspect)(const IEditorProjectRuntime*, MeshTintTargets, MeshMaterialSelection*) = nullptr;
    bool (*apply)(IEditorProjectRuntime*, MeshTintTargets, const MeshMaterialSelection&,
                  const MeshMaterialEdit&, std::string*) = nullptr;
};
inline constexpr char kEditorMeshMaterialToolsSymbol[] = "phlosionEditorMeshMaterialToolsV2";
using EditorMeshMaterialToolsFn = const EditorMeshMaterialTools* (*)();

// Optional library for projects that can read a published mesh without an
// instance. A null output checks the catalog ID only. On assignment the host
// appends this mesh's inspected slots to the selection for apply to verify.
using InspectPublishedMaterialsFn = bool (*)(const IEditorProjectRuntime*, const char* asset,
    std::vector<MeshMaterialSource>* sources, std::string* error);
inline constexpr char kInspectPublishedMaterialsSymbol[] = "phlosionInspectPublishedMaterialsV1";

} // namespace engine::editor
