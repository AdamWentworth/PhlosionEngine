#pragma once

#include "engine/editor/EditorMeshMaterial.h"

class QWidget;

namespace engine::editor::qt {

struct PublishedMeshMaterials {
    const IEditorProjectRuntime* runtime = nullptr;
    InspectPublishedMaterialsFn inspect = nullptr;
    std::vector<std::string> assets;
    std::vector<MeshMaterialSource> chosen;
};

std::optional<MeshMaterialEdit> chooseMeshMaterial(QWidget* parent, const MeshMaterialSelection& selection,
                                                   PublishedMeshMaterials* library = nullptr);

} // namespace engine::editor::qt
