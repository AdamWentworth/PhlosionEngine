#pragma once

#include "engine/editor/EditorLandscape.h"
#include "engine/scene/MeshSurfacePaint.h"

namespace engine::editor {

struct EditorMeshPaintBrush {
    scene::MeshPaintPigment pigment = scene::MeshPaintPigment::Dirt;
    float radius = .65f, opacity = .6f;
    bool erase = false;
};

struct EditorMeshPaintStroke {
    EditorLandscapeStrokePhase phase = EditorLandscapeStrokePhase::Hover;
    EditorSceneAssetDrop pixel;
    EditorMeshPaintBrush brush;
};

struct EditorMeshPaintTools {
    bool (*available)(const IEditorProjectRuntime*) = nullptr;
    bool (*stroke)(IEditorProjectRuntime*, const EditorMeshPaintStroke*, std::string*) = nullptr;
};

inline constexpr char kEditorMeshPaintToolsSymbol[] = "phlosionEditorMeshPaintToolsV1";
using EditorMeshPaintToolsFn = const EditorMeshPaintTools* (*)();

} // namespace engine::editor
