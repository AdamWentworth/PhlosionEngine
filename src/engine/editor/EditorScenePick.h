#pragma once

#include <array>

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

// Optional one-shot Game start. Inspect the rendered Scene without
// changing it. Revalidate the position on the reset runtime before tick one.
struct SceneGameStart {
    std::string label, scenario, blockedReason;
    std::array<float, 3> position{};
    float yawRadians = 0;
};
struct SceneGameStartTools {
    bool (*query)(const IEditorProjectRuntime*, const EditorSceneAssetDrop&, SceneGameStart&);
    bool (*place)(IEditorProjectRuntime*, const SceneGameStart&, std::string*);
};
using GetSceneGameStartToolsFn = const SceneGameStartTools* (*)();
inline constexpr char kSceneGameStartToolsSymbol[] = "phlosionSceneGameStartToolsV1";

} // namespace engine::editor
