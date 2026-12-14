#pragma once

#include "engine/editor/EditorMeshMaterial.h"

class QWidget;

namespace engine::editor::qt {

std::optional<MeshMaterialEdit> chooseMeshMaterial(QWidget* parent, const MeshMaterialSelection& selection);

} // namespace engine::editor::qt
