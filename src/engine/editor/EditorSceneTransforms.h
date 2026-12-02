#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace engine::editor {

class IEditorProjectRuntime;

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

enum class SceneTransformPreview { Unchanged, Updated, Rejected };

// One per project runtime, on its owning thread. The runtime owns persistence
// and history. Cancel before opening a scene and notify this service on success.
class EditorSceneTransforms {
public:
    explicit EditorSceneTransforms(IEditorProjectRuntime& runtime) : runtime_(runtime) {}
    EditorSceneTransforms(const EditorSceneTransforms&) = delete;
    EditorSceneTransforms& operator=(const EditorSceneTransforms&) = delete;

    void sceneOpened();
    std::optional<SceneTransformTarget> inspect(std::string_view stableId) const;
    bool validate(const SceneTransformTarget& before, const SceneTransform& after, std::string& error) const;
    SceneTransformPreview preview(const SceneTransformTarget& before, const SceneTransform& after, std::string& error);
    bool hasPreview() const { return pending_.has_value(); }
    bool commit(std::string& error);
    void cancel();
    bool apply(const SceneTransformTarget& before, const SceneTransform& after, std::string& error);
    bool undo(std::string& error);
    bool redo(std::string& error);

private:
    struct Pending {
        SceneTransformTarget before;
        SceneTransform after;
        SceneTransformTarget observed;
    };

    IEditorProjectRuntime& runtime_;
    std::uint64_t sceneGeneration_ = 0;
    std::optional<Pending> pending_;
};

} // namespace engine::editor
