#pragma once

#include <span>
#include <string>
#include <vector>

namespace engine::editor {

class IEditorProjectRuntime;

struct SceneAttachmentObject {
    std::string id;
    std::string name;
    std::string parent;
    bool operator==(const SceneAttachmentObject&) const = default;
};

struct SceneAttachmentSelection {
    // Relink the highest selected objects only. Keep links inside each subtree.
    std::vector<SceneAttachmentObject> roots;
    std::vector<SceneAttachmentObject> descendants;
    std::vector<SceneAttachmentObject> candidates;
    bool operator==(const SceneAttachmentSelection&) const = default;
};

// Inspect once on demand. With null output, check selection eligibility only.
// Apply rechecks the hierarchy and preserves world transforms in one undo step.
// An empty parent detaches the roots.
using SceneAttachmentIds = std::span<const char* const>;
struct EditorSceneAttachmentTools {
    bool (*inspect)(const IEditorProjectRuntime*, SceneAttachmentIds, SceneAttachmentSelection*, std::string*);
    bool (*apply)(IEditorProjectRuntime*, SceneAttachmentIds, const SceneAttachmentSelection&,
                  const char* parent, std::string*);
};
using EditorSceneAttachmentToolsFn = const EditorSceneAttachmentTools* (*)();
inline constexpr char kEditorSceneAttachmentToolsSymbol[] = "phlosionEditorSceneAttachmentToolsV1";

} // namespace engine::editor
