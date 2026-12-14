#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace engine::editor {

class IEditorProjectRuntime;
struct EditorProjectLayoutEdit;

// Optional plugin entry point. Apply every edit in one save and one history
// entry, or leave the scene and its history as they were.
inline constexpr char kApplyEditorSceneTransformsSymbol[] = "phlosionApplyEditorSceneTransformsV1";
using ApplyEditorSceneTransformsFn = bool (*)(IEditorProjectRuntime*, const EditorProjectLayoutEdit*,
                                             std::size_t, std::string*);

// Optional plugin entry point. Stage all edits for rendering and inspection
// without changing saved content or history. On failure leave the scene alone.
// A null edit pointer and zero count discard the staged batch without failing.
inline constexpr char kPreviewEditorSceneTransformsSymbol[] = "phlosionPreviewEditorSceneTransformsV1";
using PreviewEditorSceneTransformsFn = bool (*)(IEditorProjectRuntime*, const EditorProjectLayoutEdit*,
                                               std::size_t, std::string*);

// Optional project tools for copying a selection at regular intervals. Offsets
// are in the selection's coordinate system. A null preview request cancels it.
// Apply creates all copies in one history entry and returns their stable IDs.
struct EditorSceneRepeat {
    const char* const* objects;
    std::size_t count;
    std::uint32_t copies;
    std::array<float, 3> offset;
};
struct EditorSceneRepeatTools {
    std::uint32_t (*maxCopies)(const IEditorProjectRuntime*, const char* const*, std::size_t);
    bool (*preview)(IEditorProjectRuntime*, const EditorSceneRepeat*, std::string*);
    bool (*apply)(IEditorProjectRuntime*, const EditorSceneRepeat&, std::vector<std::string>*, std::string*);
};
inline constexpr char kEditorSceneRepeatToolsSymbol[] = "phlosionEditorSceneRepeatToolsV1";
using EditorSceneRepeatToolsFn = const EditorSceneRepeatTools* (*)();

// Optional, on-demand geometry measurements in the same coordinate system
// as the editable translation. Pick handles and collision boxes need not match.
struct SceneMeshBounds {
    std::array<float, 3> minimum{};
    std::array<float, 3> maximum{};
    bool operator==(const SceneMeshBounds&) const = default;
};
using MeasureEditorSceneMeshFn = bool (*)(const IEditorProjectRuntime*, const char*, SceneMeshBounds*);
inline constexpr char kMeasureEditorSceneMeshSymbol[] = "phlosionMeasureEditorSceneMeshV1";

// Pure placement query. Resolve every ID against the same scene, producing
// one absolute translation each. A null output requests an eligibility check
// only, without measuring or casting rays.
using ResolveEditorSurfaceSnapFn = bool (*)(const IEditorProjectRuntime*, const char* const*, std::size_t,
                                            std::array<float, 3>*, std::string*);
inline constexpr char kResolveEditorSurfaceSnapSymbol[] = "phlosionResolveEditorSurfaceSnapV1";

// Read the current scene or its active transform preview. A project can check
// the shape of the support and flag clearance risks without changing the scene.
struct ScenePlacementConflict {
    std::string stableId, name, reason;
    bool operator==(const ScenePlacementConflict&) const = default;
};
struct ScenePlacementCheck {
    std::string name, supportId, supportName;
    // Empty for no stable center support. The project reports resting contact as zero.
    std::optional<float> gap;
    std::uint32_t supported = 0, samples = 0;
    std::vector<ScenePlacementConflict> conflicts;
    bool operator==(const ScenePlacementCheck&) const = default;
};
using CheckEditorScenePlacementFn = bool (*)(const IEditorProjectRuntime*, const char* const*, std::size_t,
                                             ScenePlacementCheck*, std::string*);
inline constexpr char kCheckEditorScenePlacementSymbol[] = "phlosionCheckEditorScenePlacementV1";

struct SceneTransform {
    std::array<float, 3> translation{};
    std::array<float, 3> rotationDegrees{};
    std::array<float, 3> scale{1.0f, 1.0f, 1.0f};
    bool suppressed = false;
    bool operator==(const SceneTransform&) const = default;
};

struct SceneTransformTarget {
    std::string stableId;
    SceneTransform transform;
    std::uint32_t capabilities = 0;
    std::uint64_t sceneGeneration = 0;
    std::string coordinateSystem{};
    bool usesGridTranslation = false;
    bool operator==(const SceneTransformTarget&) const = default;
};

struct SceneTransformEdit {
    SceneTransformTarget before;
    SceneTransform after;
    bool operator==(const SceneTransformEdit&) const = default;
};

enum class ScenePositionArrangement {
    AlignMinimum, AlignCenter, AlignMaximum, Distribute,
    AlignLowEdge, AlignBoundsCenter, AlignHighEdge, EqualGaps, FixedGap
};

constexpr bool needsMeshBounds(ScenePositionArrangement arrangement) {
    using Mode = ScenePositionArrangement;
    return arrangement == Mode::AlignLowEdge || arrangement == Mode::AlignBoundsCenter ||
           arrangement == Mode::AlignHighEdge || arrangement == Mode::EqualGaps || arrangement == Mode::FixedGap;
}

// Build an arrangement from the original object positions in a shared coordinate system.
// Edge modes take one measured bound per edit, in the same order. EqualGaps
// preserves the outside span. FixedGap keeps the low edge and grows towards
// the positive axis. On failure, leave the proposed edits untouched.
bool arrangeScenePositions(std::span<SceneTransformEdit> edits, std::size_t axis,
                           ScenePositionArrangement arrangement, std::string& error,
                           std::span<const SceneMeshBounds> bounds = {}, double gap = 0.0);
std::optional<float> sceneRepeatDistance(std::span<const SceneMeshBounds> bounds, std::size_t axis, double gap);

enum class SceneTransformPreview { Unchanged, Updated, Rejected };

// One per project runtime, on its owning thread. The runtime owns persistence
// and history. Cancel before opening a scene and notify this service on success.
class EditorSceneTransforms {
public:
    explicit EditorSceneTransforms(IEditorProjectRuntime& runtime, ApplyEditorSceneTransformsFn applyBatch = nullptr,
                                   PreviewEditorSceneTransformsFn previewBatch = nullptr,
                                   MeasureEditorSceneMeshFn measure = nullptr)
        : runtime_(runtime), applyBatch_(applyBatch), previewBatch_(previewBatch), measure_(measure) {}
    EditorSceneTransforms(const EditorSceneTransforms&) = delete;
    EditorSceneTransforms& operator=(const EditorSceneTransforms&) = delete;

    void sceneOpened();
    std::optional<SceneTransformTarget> inspect(std::string_view stableId) const;
    // Snapshot requested objects in input order with one pass over the layout.
    // Empty, missing or ambiguous IDs have no snapshot.
    std::vector<std::optional<SceneTransformTarget>> inspectBatch(std::span<const std::string_view> stableIds) const;
    std::optional<SceneMeshBounds> measureMesh(const std::string& stableId) const;
    std::vector<SceneMeshBounds> measure(std::span<const SceneTransformEdit> edits) const;
    bool validate(const SceneTransformTarget& before, const SceneTransform& after, std::string& error) const;
    bool validateBatch(std::span<const SceneTransformEdit> edits, std::string& error) const;
    SceneTransformPreview preview(const SceneTransformTarget& before, const SceneTransform& after, std::string& error);
    bool previewBatch(std::span<const SceneTransformEdit> edits, std::string& error);
    // Stage a reviewable batch and report other objects moved by the project.
    // Reject a draft that would move a stationary anchor or change a requested result.
    bool previewWithDependents(std::span<const SceneTransformEdit> edits, std::vector<SceneTransformEdit>& dependents,
                               std::string& error);
    bool supportsBatchPreview() const { return previewBatch_ != nullptr; }
    bool hasPreview() const { return pending_.has_value() || batchPreviewActive_; }
    bool commit(std::string& error);
    void cancel();
    bool apply(const SceneTransformTarget& before, const SceneTransform& after, std::string& error);
    bool applyBatch(std::span<const SceneTransformEdit> edits, std::string& error);
    // Resolve and validate the complete proposal without staging or saving it.
    std::optional<std::vector<SceneTransformEdit>> proposeSurfaceSnap(std::span<const SceneTransformEdit> selection,
        ResolveEditorSurfaceSnapFn resolve, std::string& error) const;
    std::optional<std::size_t> snapToSurface(std::span<const SceneTransformEdit> selection,
                                            ResolveEditorSurfaceSnapFn resolve, std::string& error);
    bool undo(std::string& error);
    bool redo(std::string& error);

private:
    struct Pending {
        SceneTransformTarget before;
        SceneTransform after;
        SceneTransformTarget observed;
    };

    IEditorProjectRuntime& runtime_;
    ApplyEditorSceneTransformsFn applyBatch_;
    PreviewEditorSceneTransformsFn previewBatch_;
    MeasureEditorSceneMeshFn measure_;
    std::uint64_t sceneGeneration_ = 0;
    std::optional<Pending> pending_;
    bool batchPreviewActive_ = false;
};

} // namespace engine::editor
