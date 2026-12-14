#pragma once

#include "engine/editor/EditorMeshTint.h"
#include <optional>

class QPushButton;
class QWidget;

namespace engine::editor::qt {

void showMeshTintButtons(QPushButton& edit, QPushButton& select, const MeshTintSelection* state, int count);
std::optional<MeshTintEdit> chooseMeshTint(QWidget* owner, const MeshTintSelection& state, int count);

} // namespace engine::editor::qt
