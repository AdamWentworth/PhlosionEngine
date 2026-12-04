#pragma once

#include "engine/editor/EditorSceneView.h"

#include <optional>

#include <string>
#include <vector>

namespace engine::editor {

struct ProjectCommandField {
    std::string id;
    std::string name;
    std::string description;
    EditorProjectCommandFieldKind kind;
    bool defaultBoolean;
    float defaultFloat;
    float minimum;
    float maximum;
    float step;
};

struct ProjectCommandDefinition {
    std::string id;
    std::string name;
    std::string category;
    std::string description;
    std::string button;
    std::string confirmation;
    bool confirmationRequired;
    std::vector<ProjectCommandField> fields;
};

// Copy the declarations published for the active scene. Invalid declarations
// and repeated command IDs are omitted from the tools that consume this list.
std::vector<ProjectCommandDefinition> projectCommandCatalog(const IEditorProjectRuntime& runtime);

// Actor callbacks reuse the command field ABI. The defaults carry current actor
// values. Copy them before any other call into the plugin.
std::optional<std::vector<ProjectCommandField>> readActorFields(const IEditorProjectRuntime& runtime,
    const EditorSceneActorTools* tools, const char* actorId);

} // namespace engine::editor
