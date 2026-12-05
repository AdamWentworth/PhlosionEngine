#pragma once

#include "engine/editor/EditorAssetPlacement.h"
#include "engine/scene/LandscapeTerrain.h"

#include <span>

namespace engine::editor {

struct EditorLandscapeInfo {
    bool available = false;
    bool exists = false;
    const char* objectId = nullptr;
    int columns = 0, rows = 0;
    float spacing = 1;
    float origin[3]{};
    float minimum[3]{}, maximum[3]{};
};

struct EditorLandscapeCreate {
    int columns = 33, rows = 33;
    float spacing = 1;
    float origin[3]{};
    const float* heights = nullptr;
    std::size_t heightCount = 0;
};

enum class EditorLandscapeStrokePhase { Hover, Begin, Move, End, Cancel, Leave };

struct EditorLandscapeStroke {
    EditorLandscapeStrokePhase phase = EditorLandscapeStrokePhase::Hover;
    EditorSceneAssetDrop pixel;
    scene::LandscapeBrush brush;
};

// V1 functions run on the editor thread. Imported samples are borrowed during create.
struct EditorLandscapeTools {
    EditorLandscapeInfo (*describe)(const IEditorProjectRuntime*) = nullptr;
    bool (*create)(IEditorProjectRuntime*, const EditorLandscapeCreate*, std::string*) = nullptr;
    bool (*remove)(IEditorProjectRuntime*, std::string*) = nullptr;
    bool (*stroke)(IEditorProjectRuntime*, const EditorLandscapeStroke*, std::string*) = nullptr;
};

inline constexpr char kEditorLandscapeToolsSymbol[] = "phlosionEditorLandscapeToolsV1";
using EditorLandscapeToolsFn = const EditorLandscapeTools* (*)();

// Optional. A null result means the Landscape has no assigned paint material.
inline constexpr char kEditorLandscapeMaterialNameSymbol[] = "phlosionEditorLandscapeMaterialNameV1";
using EditorLandscapeMaterialNameFn = const char* (*)(const IEditorProjectRuntime*);

struct EditorLandscapePlanStroke {
    scene::LandscapeBrush brush;
    std::span<const glm::vec2> points;
};

struct EditorLandscapePlan {
    const char* expectedRevision = nullptr;
    const EditorLandscapeCreate* create = nullptr;
    std::span<const EditorLandscapePlanStroke> strokes;
};

struct EditorLandscapePlanState {
    EditorLandscapeInfo terrain;
    std::string revision;
};

// A plan stages normal terrain operations as one edit. Preview returns the proposed
// state and discards the draft. A failed plan must leave the saved scene untouched.
struct EditorLandscapePlanTools {
    EditorLandscapePlanState (*describe)(const IEditorProjectRuntime*) = nullptr;
    bool (*apply)(IEditorProjectRuntime*, const EditorLandscapePlan&, bool write,
                  EditorLandscapePlanState&, std::string*) = nullptr;
};

inline constexpr char kEditorLandscapePlanToolsSymbol[] = "phlosionEditorLandscapePlanToolsV1";
using EditorLandscapePlanToolsFn = const EditorLandscapePlanTools* (*)();

} // namespace engine::editor
