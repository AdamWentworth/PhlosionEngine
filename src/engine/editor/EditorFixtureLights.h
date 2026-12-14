#pragma once

#include <array>
#include <span>
#include <string>
#include <vector>

namespace engine::editor {

class IEditorProjectRuntime;

struct SceneLightValues {
    float intensity = 0, range = 1;
    std::array<float, 3> color{1, 1, 1};
    bool operator==(const SceneLightValues&) const = default;
};

struct SceneLightOwner {
    std::string id, name;
    bool operator==(const SceneLightOwner&) const = default;
};

struct SceneFixtureLight {
    std::string id, name, type;
    bool enabled = true;
    SceneLightValues values;
    // Start at the physical emitter and walk up to the outermost fixture.
    std::vector<SceneLightOwner> owners;
    bool operator==(const SceneFixtureLight&) const = default;
};

struct SceneFixtureLightEdit {
    SceneFixtureLight before;
    SceneLightValues after;
};

// Optional. A null inspection output asks only whether the scene supports
// light editing. An empty preview cancels a previous draft. Apply checks the
// original values and owner paths, then saves the batch as one undo step.
struct EditorFixtureLightTools {
    bool (*inspect)(const IEditorProjectRuntime*, std::vector<SceneFixtureLight>*);
    bool (*preview)(IEditorProjectRuntime*, std::span<const SceneFixtureLightEdit>, std::string*);
    bool (*apply)(IEditorProjectRuntime*, std::span<const SceneFixtureLightEdit>, std::string*);
};
using EditorFixtureLightToolsFn = const EditorFixtureLightTools* (*)();
inline constexpr char kEditorFixtureLightToolsSymbol[] = "phlosionEditorFixtureLightToolsV1";

} // namespace engine::editor
