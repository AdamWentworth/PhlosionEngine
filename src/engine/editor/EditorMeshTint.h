#pragma once

#include "engine/editor/EditorProjectPlugin.h"

#include <array>
#include <span>
#include <string>
#include <vector>

namespace engine::editor {

// Colors are linear RGB multipliers. The project owns membership and persistence.
using MeshTintColor = std::array<float, 3>;
struct SharedMeshTint {
    std::string name;
    MeshTintColor color;
    std::size_t users = 0;
    bool operator==(const SharedMeshTint&) const = default;
};

struct MeshTintSelection {
    MeshTintColor color{1, 1, 1};
    std::string sharedName;
    bool mixedColor = false;
    bool mixedSource = false;
    std::vector<SharedMeshTint> choices;
    std::vector<std::string> sameMeshIds;
    bool operator==(const MeshTintSelection&) const = default;
};

enum class MeshTintOperation { SetLocal, Create, Assign, EditShared, Unlink };
struct MeshTintEdit {
    MeshTintOperation operation = MeshTintOperation::SetLocal;
    MeshTintColor color{1, 1, 1};
    std::string name;
};

// Optional project extension. An edit is a single undo step across all affected actors.
using MeshTintTargets = std::span<const char* const>;
struct EditorMeshTintTools {
    bool (*inspect)(const IEditorProjectRuntime*, MeshTintTargets, MeshTintSelection*) = nullptr;
    bool (*apply)(IEditorProjectRuntime*, MeshTintTargets, const MeshTintEdit&, std::string*) = nullptr;
};
inline constexpr char kEditorMeshTintToolsSymbol[] = "phlosionEditorMeshTintToolsV1";
using EditorMeshTintToolsFn = const EditorMeshTintTools* (*)();

} // namespace engine::editor
