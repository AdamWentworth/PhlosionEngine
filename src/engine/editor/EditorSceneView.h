#pragma once

#include "engine/editor/EditorProjectPlugin.h"

namespace engine::editor {

struct EditorSceneCameraPose {
    std::array<float, 3> position{0.0f, 2.0f, 6.0f};
    std::array<float, 3> target{};
    float verticalFovDegrees = 45.0f;
    float nearPlane = 0.1f;
    float farPlane = 1'000.0f;
};

struct EditorSceneWorldBounds {
    std::array<float, 3> minimum{};
    std::array<float, 3> maximum{};
};

// A host calls beginSceneView after opening a scene. Returning true supplies
// its starting pose and opts the runtime into the host's Scene render camera.
// Bounds are in that camera's world coordinates, including the current placement.
struct EditorSceneViewExtension {
    std::uint32_t version;
    std::uint32_t structureSize;
    std::uint64_t layoutFingerprint;
    bool (*beginSceneView)(IEditorProjectRuntime*, EditorSceneCameraPose*);
    bool (*worldBounds)(const IEditorProjectRuntime*, const char* stableId, EditorSceneWorldBounds*);
};

inline constexpr char kEditorSceneViewSymbol[] = "phlosionEditorSceneView";
using EditorSceneViewFn = const EditorSceneViewExtension* (*)();

// Optional project-authored plan projection. Perspective uses the host camera.
enum class EditorSceneProjection { Unsupported, Perspective, Plan };
struct EditorSceneProjectionTools {
    EditorSceneProjection (*current)(const IEditorProjectRuntime*);
    bool (*set)(IEditorProjectRuntime*, EditorSceneProjection);
};
inline constexpr char kEditorSceneProjectionToolsSymbol[] = "phlosionEditorSceneProjectionToolsV1";
using EditorSceneProjectionToolsFn = const EditorSceneProjectionTools* (*)();

// Returns the stable ID of the object's current scene parent, or null for a
// root object. The host copies the ID before making another runtime call.
inline constexpr char kEditorSceneParentSymbol[] = "phlosionEditorSceneParentV1";
using EditorSceneParentFn = const char* (*)(const IEditorProjectRuntime*, const char*);

// Optional actor-specific Inspector fields and camera views.
struct EditorSceneActorTools {
    EditorProjectCommand (*details)(const IEditorProjectRuntime*, const char*);
    bool (*setDetail)(IEditorProjectRuntime*, const char*, const EditorProjectCommandValue&, std::string*);
    bool (*cameraPose)(const IEditorProjectRuntime*, const char*, EditorSceneCameraPose*);
    void (*setCameraViewing)(IEditorProjectRuntime*, bool);
};
inline constexpr char kEditorSceneActorToolsSymbol[] = "phlosionEditorSceneActorToolsV1";
using EditorSceneActorToolsFn = const EditorSceneActorTools* (*)();

// Optional richer Inspector. An empty result keeps the actor tools' default
// section. The runtime owns returned strings and fields until its next call.
struct EditorSceneInspectorField {
    const char* section;
    EditorProjectCommandField field;
    const char* textValue = nullptr;
    bool readOnly = false;
};

struct EditorSceneInspectorFields {
    const EditorSceneInspectorField* data = nullptr;
    std::size_t size = 0;
};

inline constexpr char kEditorSceneInspectorSymbol[] = "phlosionEditorSceneInspectorV1";
using EditorSceneInspectorFn = EditorSceneInspectorFields (*)(const IEditorProjectRuntime*, const char*);

// The prefab target uses the existing Inspector read/write callbacks. Returning
// an empty target leaves the ordinary actor Inspector available.
struct EditorSceneActorPrefab {
    const char* targetId = nullptr;
    const char* displayName = nullptr;
    bool hasOverrides = false;
};
inline constexpr char kEditorSceneActorPrefabSymbol[] = "phlosionEditorSceneActorPrefabV1";
inline constexpr char kEditorSceneResetActorOverrides[] = "prefab/reset-instance-overrides";
using EditorSceneActorPrefabFn = EditorSceneActorPrefab (*)(const IEditorProjectRuntime*, const char*);

// Optional scene authoring operations. Links use stable IDs and copyable JSON
// records so each project can supply its own assets and gameplay bindings.
struct EditorSceneActorAuthoring {
    bool (*supports)(const IEditorProjectRuntime*,const char*);
    bool (*describeLinks)(const IEditorProjectRuntime*,const char*,std::string*);
    bool (*setLink)(IEditorProjectRuntime*,const char*,const char*,const char*,std::string*);
    bool (*savePrefab)(IEditorProjectRuntime*,const char* const*,std::size_t,const char*,std::string*);
};
inline constexpr char kEditorSceneActorAuthoringSymbol[]="phlosionEditorSceneActorAuthoringV1";
using EditorSceneActorAuthoringFn=const EditorSceneActorAuthoring* (*)();

inline constexpr std::uint64_t kEditorSceneViewFingerprint = [] {
    auto hash = detail::appendEditorProjectAbiType<EditorSceneViewExtension>(14695981039346656037ull);
    hash = detail::appendEditorProjectAbiType<EditorSceneCameraPose>(hash);
    hash = detail::appendEditorProjectAbiType<EditorSceneWorldBounds>(hash);
    hash = detail::appendEditorProjectAbiValue(hash, offsetof(EditorSceneViewExtension, beginSceneView));
    return detail::appendEditorProjectAbiValue(hash, offsetof(EditorSceneViewExtension, worldBounds));
}();

inline bool validEditorSceneView(const EditorSceneViewExtension* view) {
    return view && view->version == 1 && view->structureSize == sizeof(EditorSceneViewExtension)
        && view->layoutFingerprint == kEditorSceneViewFingerprint && view->beginSceneView;
}

} // namespace engine::editor
