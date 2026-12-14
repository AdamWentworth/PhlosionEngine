#pragma once

#include "engine/editor/EditorSceneAttachments.h"

#include <optional>

class QWidget;

namespace engine::editor::qt {

std::optional<std::string> chooseSceneParent(QWidget* parent, const SceneAttachmentSelection& selection);

} // namespace engine::editor::qt
