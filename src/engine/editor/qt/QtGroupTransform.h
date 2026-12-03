#pragma once

#include <array>
#include <span>

class QString;
class QWidget;

namespace engine::editor {
class EditorSceneTransforms;
struct SceneTransformEdit;
}

namespace engine::editor::qt {

bool showTranslateSelectionDialog(QWidget& owner, const QString& coordinateSystem,
    const std::array<bool, 3>& editableAxes, std::span<SceneTransformEdit> edits, EditorSceneTransforms& commands);
bool showArrangeSelectionDialog(QWidget& owner, const QString& coordinateSystem,
    const std::array<bool, 3>& editableAxes, std::span<SceneTransformEdit> edits, EditorSceneTransforms& commands);

} // namespace engine::editor::qt
