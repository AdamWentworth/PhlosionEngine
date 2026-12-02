#pragma once

#include <span>

class QString;
class QWidget;

namespace engine::editor {
class EditorSceneTransforms;
struct SceneTransformEdit;
}

namespace engine::editor::qt {

bool reviewSceneTransformPlan(QWidget& owner, std::span<const SceneTransformEdit> edits,
                              EditorSceneTransforms& commands, QString& error);

} // namespace engine::editor::qt
