#pragma once

#include <glm/glm.hpp>
#include <vector>

namespace engine::editor {

class IEditorProjectRuntime;

enum class CollisionEdgeKind { Solid, Trigger, Travel };

struct CollisionEdge {
    glm::vec3 a, b;
    CollisionEdgeKind kind = CollisionEdgeKind::Solid;
};

// Optional selection overlay. Query the current draft after rendering Scene.
// Use the project's actual camera, including an orthographic editing view.
struct CollisionPreview {
    glm::mat4 clipFromWorld{1};
    std::vector<CollisionEdge> edges;
};

using InspectCollisionFn = bool (*)(const IEditorProjectRuntime*, const char*, CollisionPreview*);
inline constexpr char kInspectCollisionSymbol[] = "phlosionInspectSceneCollisionV1";

} // namespace engine::editor
