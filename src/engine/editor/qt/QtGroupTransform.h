#pragma once

#include "engine/editor/EditorSceneTransforms.h"

#include <array>
#include <span>
#include <string>
#include <vector>

class QString;
class QWidget;

namespace engine::editor::qt {

bool showPlacementCheck(QWidget& owner, std::span<const SceneTransformEdit> selection, EditorSceneTransforms& commands,
    IEditorProjectRuntime& runtime, ResolveEditorSurfaceSnapFn resolve, CheckEditorScenePlacementFn inspect,
    std::vector<std::string>& selectIssues);
bool showRepeatSelectionDialog(QWidget& owner, const QString& coordinateSystem, std::span<const char* const> ids,
    IEditorProjectRuntime& runtime, const EditorSceneRepeatTools& tools, std::vector<std::string>& created,
    MeasureEditorSceneMeshFn measure = nullptr);
bool showTranslateSelectionDialog(QWidget& owner, const QString& coordinateSystem,
    const std::array<bool, 3>& editableAxes, std::span<SceneTransformEdit> edits, EditorSceneTransforms& commands);
bool showArrangeSelectionDialog(QWidget& owner, const QString& coordinateSystem,
    const std::array<bool, 3>& editableAxes, std::span<SceneTransformEdit> edits, EditorSceneTransforms& commands);

} // namespace engine::editor::qt
