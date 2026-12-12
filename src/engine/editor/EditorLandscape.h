#pragma once

#include "engine/editor/EditorAssetPlacement.h"
#include "engine/scene/LandscapeTerrain.h"

#include <span>

namespace engine::editor {

struct EditorLandscapeInfo {
    bool available = false;
    bool exists = false;
    const char* objectId = nullptr;
    int columns = 0, rows = 0;
    float spacing = 1;
    float origin[3]{};
    float minimum[3]{}, maximum[3]{};
};

struct EditorLandscapeCreate {
    int columns = 33, rows = 33;
    float spacing = 1;
    float origin[3]{};
    const float* heights = nullptr;
    std::size_t heightCount = 0;
};

enum class EditorLandscapeStrokePhase { Hover, Begin, Move, End, Cancel, Leave };

struct EditorLandscapeStroke {
    EditorLandscapeStrokePhase phase = EditorLandscapeStrokePhase::Hover;
    EditorSceneAssetDrop pixel;
    scene::LandscapeBrush brush;
};

// V1 functions run on the editor thread. Imported samples are borrowed during create.
struct EditorLandscapeTools {
    EditorLandscapeInfo (*describe)(const IEditorProjectRuntime*) = nullptr;
    bool (*create)(IEditorProjectRuntime*, const EditorLandscapeCreate*, std::string*) = nullptr;
    bool (*remove)(IEditorProjectRuntime*, std::string*) = nullptr;
    bool (*stroke)(IEditorProjectRuntime*, const EditorLandscapeStroke*, std::string*) = nullptr;
};

inline constexpr char kEditorLandscapeToolsSymbol[] = "phlosionEditorLandscapeToolsV1";
using EditorLandscapeToolsFn = const EditorLandscapeTools* (*)();

// Optional. A null result means the Landscape has no assigned paint material.
inline constexpr char kEditorLandscapeMaterialNameSymbol[] = "phlosionEditorLandscapeMaterialNameV1";
using EditorLandscapeMaterialNameFn = const char* (*)(const IEditorProjectRuntime*);

enum class EditorLandscapePaintMaterial { None, SandAndGravel, Custom, ProjectMaterials };
enum class EditorLandscapePaintOperation { Material, Blend, Fill, Clear, LayerName, LayerColor,
    Albedo, Relief, Roughness, ProjectMaterial, AssignRecipe, SaveRecipe, AddTarget, RemoveTarget,
    MoveTargetUp, MoveTargetDown, TargetScale, TargetOverlay, ImportPalette, ExportPalette, ImportSurface };

struct EditorLandscapePaintLayer {
    const char* name = nullptr;
    std::array<int, 3> color{};
    bool hasAlbedo = false, hasRelief = false;
};

struct EditorLandscapePaintInfo {
    EditorLandscapePaintMaterial material = EditorLandscapePaintMaterial::None;
    scene::LandscapeBlend blend = scene::LandscapeBlend::Weight;
    float roughness = .91f;
    std::array<EditorLandscapePaintLayer, 2> layers;
};

struct EditorLandscapeSurfaceImage {
    int width = 0, height = 0;
    std::span<const std::uint8_t> pixels;
};

struct EditorLandscapePaintEdit {
    EditorLandscapePaintOperation operation;
    std::size_t layer = 0;
    EditorLandscapePaintMaterial material = EditorLandscapePaintMaterial::None;
    scene::LandscapeBlend blend = scene::LandscapeBlend::Weight;
    const char* name = nullptr;
    std::array<int, 3> color{};
    std::span<const std::uint8_t> pixels;
    float roughness = .91f;
    float scale = 1;
    bool overlay = false;
    std::array<EditorLandscapeSurfaceImage, 4> surfaceImages;
};

struct EditorLandscapePaintTools {
    EditorLandscapePaintInfo (*describe)(const IEditorProjectRuntime*) = nullptr;
    bool (*apply)(IEditorProjectRuntime*, const EditorLandscapePaintEdit&, std::string*) = nullptr;
};

inline constexpr char kEditorLandscapePaintToolsSymbol[] = "phlosionEditorLandscapePaintToolsV1";
inline constexpr char kEditorLandscapePaletteToolsSymbol[] = "phlosionEditorLandscapePaintToolsV2";
using EditorLandscapePaintToolsFn = const EditorLandscapePaintTools* (*)();

struct EditorLandscapeProjectMaterials {
    std::span<const scene::LandscapeMaterialChoice> catalog;
    std::array<const char*, 3> assigned{};
};

inline constexpr char kEditorLandscapeProjectMaterialsSymbol[] = "phlosionEditorLandscapeProjectMaterialsV1";
using EditorLandscapeProjectMaterialsFn = EditorLandscapeProjectMaterials (*)(const IEditorProjectRuntime*);

struct EditorLandscapeTarget {
    const char* id = nullptr;
    const char* name = nullptr;
    const char* material = nullptr;
    scene::LandscapeBlend blend = scene::LandscapeBlend::Weight;
    bool overlay = false;
    float scale = 1;
    std::array<int, 3> tint{255, 255, 255};
};

struct EditorLandscapeMaterialStack {
    std::span<const scene::LandscapeMaterialChoice> catalog, recipes;
    std::span<const EditorLandscapeTarget> targets;
    const char* recipe = nullptr;
};

inline constexpr char kEditorLandscapeMaterialStackSymbol[] = "phlosionEditorLandscapeMaterialStackV1";
using EditorLandscapeMaterialStackFn = EditorLandscapeMaterialStack (*)(const IEditorProjectRuntime*);

struct EditorLandscapePlanStroke {
    scene::LandscapeBrush brush;
    std::span<const glm::vec2> points;
};

struct EditorLandscapePlan {
    const char* expectedRevision = nullptr;
    const EditorLandscapeCreate* create = nullptr;
    std::span<const EditorLandscapePlanStroke> strokes;
    const char* materialRecipe = nullptr;
};

struct EditorLandscapePlanState {
    EditorLandscapeInfo terrain;
    std::string revision;
};

// A plan stages normal terrain operations as one edit. Preview returns the proposed
// state and discards the draft. A failed plan must leave the saved scene untouched.
struct EditorLandscapePlanTools {
    EditorLandscapePlanState (*describe)(const IEditorProjectRuntime*) = nullptr;
    bool (*apply)(IEditorProjectRuntime*, const EditorLandscapePlan&, bool write,
                  EditorLandscapePlanState&, std::string*) = nullptr;
};

inline constexpr char kEditorLandscapePlanToolsSymbol[] = "phlosionEditorLandscapePlanToolsV1";
inline constexpr char kEditorLandscapePlanRecipeToolsSymbol[] = "phlosionEditorLandscapePlanToolsV2";
using EditorLandscapePlanToolsFn = const EditorLandscapePlanTools* (*)();

} // namespace engine::editor
