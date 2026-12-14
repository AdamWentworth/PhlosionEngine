#pragma once

#include "EditorAssetPlacement.h"

namespace engine::editor {

enum class ScenePickKind { Surface, PassThrough, Marker };

struct ScenePick {
    std::string id, name;
    ScenePickKind kind = ScenePickKind::Surface;
};

// Query on clicks only. Return one entry per object in front-to-back order.
// Projects can include the nearest projected marker where appropriate.
// False requests ordinary marker picking. True with no entries is a miss.
using PickEditorSceneFn = bool (*)(const IEditorProjectRuntime*, const EditorSceneAssetDrop*,
                                   const char* marker, std::vector<ScenePick>*);
inline constexpr char kPickEditorSceneSymbol[] = "phlosionPickEditorSceneV1";

} // namespace engine::editor
