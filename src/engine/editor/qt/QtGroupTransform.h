#pragma once

#include <array>
#include <span>
#include <string>
#include <vector>

class QString;
class QWidget;

namespace engine::editor {
class EditorSceneTransforms;
class IEditorProjectRuntime;
struct EditorSceneRepeatTools;
struct SceneTransformEdit;
}

namespace engine::editor::qt {

bool showRepeatSelectionDialog(QWidget& owner, const QString& coordinateSystem, std::span<const char* const> ids,
    IEditorProjectRuntime& runtime, const EditorSceneRepeatTools& tools, std::vector<std::string>& created);
bool showTranslateSelectionDialog(QWidget& owner, const QString& coordinateSystem,
    const std::array<bool, 3>& editableAxes, std::span<SceneTransformEdit> edits, EditorSceneTransforms& commands);
bool showArrangeSelectionDialog(QWidget& owner, const QString& coordinateSystem,
    const std::array<bool, 3>& editableAxes, std::span<SceneTransformEdit> edits, EditorSceneTransforms& commands);

} // namespace engine::editor::qt
