#pragma once

#include "engine/editor/EditorLandscape.h"

#include <span>
#include <string>
#include <vector>

namespace engine::editor {

enum class EditorFoliageTool { Paint, Erase, Single };

struct EditorFoliageType {
    const char* assetId = nullptr;
    const char* name = nullptr;
    std::size_t instances = 0;
};

struct EditorFoliageInfo {
    std::span<const EditorFoliageType> types;
    bool available = false;
};

struct EditorFoliageBrush {
    EditorFoliageTool tool = EditorFoliageTool::Paint;
    std::vector<std::string> assets;
    float radius = 4;
    float density = .6f; // Instances per square metre, before spacing and surface filters.
    float minimumScale = .75f, maximumScale = 1.25f;
    bool landscape = true, ground = true, randomYaw = true;
};

struct EditorFoliageStroke {
    EditorLandscapeStrokePhase phase = EditorLandscapeStrokePhase::Hover;
    EditorSceneAssetDrop pixel;
    EditorFoliageBrush brush;
};

// Catalog entries are borrowed until the next describe call. Strokes run on the editor thread.
struct EditorFoliageTools {
    EditorFoliageInfo (*describe)(const IEditorProjectRuntime*) = nullptr;
    bool (*stroke)(IEditorProjectRuntime*, const EditorFoliageStroke*, std::string*) = nullptr;
};

inline constexpr char kEditorFoliageToolsSymbol[] = "phlosionEditorFoliageToolsV1";
using EditorFoliageToolsFn = const EditorFoliageTools* (*)();

} // namespace engine::editor
