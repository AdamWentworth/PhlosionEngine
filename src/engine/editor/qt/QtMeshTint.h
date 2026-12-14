#pragma once

#include "engine/editor/EditorMeshTint.h"
#include <optional>

class QPushButton;
class QWidget;

namespace engine::editor::qt {

void showMeshTintButtons(QPushButton& edit, QPushButton& select, const MeshTintSelection* state, int count);
struct MeshTintChoice {
    MeshTintEdit edit;
    std::optional<std::uint32_t> slot;
};
std::optional<MeshTintChoice> chooseMeshTint(QWidget* owner, const MeshTintSelection& whole, int count,
                                             const MeshTintSurfaces& surfaces = {});

} // namespace engine::editor::qt
