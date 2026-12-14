#pragma once

#include <string>

class QString;
class QWidget;

namespace engine::editor {
class EditorSceneTransforms;
class GuardedSceneTransformPlan;
}

namespace engine::editor::qt {

bool reviewSceneTransformPlan(QWidget& owner, const GuardedSceneTransformPlan& plan,
                              const std::string& projectId, const std::string& sceneId,
                              EditorSceneTransforms& commands, QString& error);

} // namespace engine::editor::qt
