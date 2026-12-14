#pragma once

#include "EditorProjectCommands.h"
#include <span>

namespace engine::editor {

struct SharedPropertyChange {
    std::string actor;
    ActorFieldValue before, after;
};

// Optional multi-object editing. The project stages one field against
// the saved scene. Preview with an empty selection discards its draft.
// Save rechecks the values and indirect edits before writing one undo step.
struct EditorSharedPropertyTools {
    bool (*available)(const IEditorProjectRuntime*, const char* actor);
    bool (*preview)(IEditorProjectRuntime*, const char* field, std::span<const SharedPropertyChange>,
                    std::vector<std::string>* affected, std::string* error);
    bool (*save)(IEditorProjectRuntime*, const char* field, std::span<const SharedPropertyChange>,
                 std::span<const std::string> expectedAffected, std::string* error);
};

using EditorSharedPropertyToolsFn = const EditorSharedPropertyTools* (*)();
inline constexpr char kEditorSharedPropertyToolsSymbol[] = "phlosionEditorSharedPropertiesV1";

} // namespace engine::editor
