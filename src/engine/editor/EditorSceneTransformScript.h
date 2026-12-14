#pragma once

#include "engine/editor/EditorSceneTransforms.h"

#include <nlohmann/json_fwd.hpp>

#include <filesystem>
#include <map>
#include <vector>

namespace engine::editor {

struct SceneTransformChange {
    std::string object;
    std::optional<std::array<float, 3>> translation;
    std::optional<std::array<float, 3>> rotationDegrees;
    std::optional<std::array<float, 3>> scale;
    std::optional<bool> suppressed;

    SceneTransform applyTo(const SceneTransform& before) const;
};

struct SceneTransformBatchEdit {
    SceneTransformChange change;
    std::optional<SceneTransformChange> expected;
};

class GuardedSceneTransformPlan {
public:
    static GuardedSceneTransformPlan read(const std::filesystem::path& path);
    static GuardedSceneTransformPlan parse(const nlohmann::json& document);
    std::vector<SceneTransformEdit> resolve(std::string_view projectId, std::string_view sceneId,
                                           const EditorSceneTransforms& commands) const;

    bool preview(std::span<const SceneTransformEdit> edits, EditorSceneTransforms& commands,
                 std::vector<SceneTransformEdit>& dependents, std::string& error) const;

private:
    struct Arrangement {
        std::string coordinateSystem;
        std::size_t axis;
        ScenePositionArrangement mode;
        double gap = 0;
        std::vector<SceneMeshBounds> expectedBounds;
    };

    std::string projectId_;
    std::string sceneId_;
    std::vector<SceneTransformBatchEdit> edits_;
    std::optional<std::map<std::string, SceneTransform>> expectedDependents_;
    std::optional<Arrangement> arrangement_;
};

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

    enum class Operation { Inspect, Expect, Preview, PreviewBatch, PreviewPlan, Apply, ApplyBatch, Commit, Cancel, Undo, Redo };

    struct Step {
        int frame;
        Operation operation;
        SceneTransformChange change;
        std::vector<SceneTransformBatchEdit> batch;
        std::optional<GuardedSceneTransformPlan> plan;
    };

    std::string projectId_;
    std::string sceneId_;
    std::vector<Step> steps_;
    std::vector<Inspection> inspections_;
    std::optional<SceneTransformTarget> previewOrigin_;
    std::size_t next_ = 0;
};

nlohmann::json describeSceneTransform(const SceneTransformTarget& target);

} // namespace engine::editor
