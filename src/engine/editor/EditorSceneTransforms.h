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
    bool operator==(const SceneTransformTarget&) const = default;
};

struct SceneTransformEdit {
    SceneTransformTarget before;
    SceneTransform after;
};

enum class SceneTransformPreview { Unchanged, Updated, Rejected };

// One per project runtime, on its owning thread. The runtime owns persistence
// and history. Cancel before opening a scene and notify this service on success.
class EditorSceneTransforms {
public:
    explicit EditorSceneTransforms(IEditorProjectRuntime& runtime, ApplyEditorSceneTransformsFn applyBatch = nullptr)
        : runtime_(runtime), applyBatch_(applyBatch) {}
    EditorSceneTransforms(const EditorSceneTransforms&) = delete;
    EditorSceneTransforms& operator=(const EditorSceneTransforms&) = delete;

    void sceneOpened();
    std::optional<SceneTransformTarget> inspect(std::string_view stableId) const;
    // Snapshot requested objects in input order with one pass over the layout.
    // Empty, missing or ambiguous IDs have no snapshot.
    std::vector<std::optional<SceneTransformTarget>> inspectBatch(std::span<const std::string_view> stableIds) const;
    bool validate(const SceneTransformTarget& before, const SceneTransform& after, std::string& error) const;
    SceneTransformPreview preview(const SceneTransformTarget& before, const SceneTransform& after, std::string& error);
    bool hasPreview() const { return pending_.has_value(); }
    bool commit(std::string& error);
    void cancel();
    bool apply(const SceneTransformTarget& before, const SceneTransform& after, std::string& error);
    bool applyBatch(std::span<const SceneTransformEdit> edits, std::string& error);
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
    std::uint64_t sceneGeneration_ = 0;
    std::optional<Pending> pending_;
};

} // namespace engine::editor
