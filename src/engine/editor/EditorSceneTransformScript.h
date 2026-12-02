#pragma once

#include "engine/editor/EditorSceneTransforms.h"

#include <nlohmann/json_fwd.hpp>

#include <filesystem>
#include <vector>

namespace engine::editor {

class EditorSceneTransformScript {
public:
    static EditorSceneTransformScript read(const std::filesystem::path& path, int frameLimit);

    void checkContext(std::string_view projectId, std::string_view sceneId) const;
    void checkWriteAccess(bool allowWrite) const;
    void runFrame(int frame, EditorSceneTransforms& commands);
    void run(EditorSceneTransforms& commands);
    nlohmann::json describeInspections() const;

private:
    struct Inspection {
        int frame;
        SceneTransformTarget target;
    };

    enum class Operation { Inspect, Expect, Preview, PreviewBatch, Apply, ApplyBatch, Commit, Cancel, Undo, Redo };

    struct Change {
        std::string object;
        std::optional<std::array<float, 3>> translation;
        std::optional<std::array<float, 3>> rotationDegrees;
        std::optional<std::array<float, 3>> scale;
        std::optional<bool> suppressed;

        SceneTransform applyTo(const SceneTransform& before) const;
    };

    struct BatchEdit {
        Change change;
        std::optional<Change> expected;
    };

    struct Step {
        int frame;
        Operation operation;
        Change change;
        std::vector<BatchEdit> batch;
    };
    static Change readChange(const nlohmann::json& value, std::string_view operation, bool usesFields);

    std::string projectId_;
    std::string sceneId_;
    std::vector<Step> steps_;
    std::vector<Inspection> inspections_;
    std::optional<SceneTransformTarget> previewOrigin_;
    std::size_t next_ = 0;
};

nlohmann::json describeSceneTransform(const SceneTransformTarget& target);

} // namespace engine::editor
