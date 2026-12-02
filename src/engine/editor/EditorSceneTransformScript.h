#pragma once

#include "engine/editor/EditorSceneTransforms.h"

#include <filesystem>
#include <span>
#include <vector>

namespace engine::editor {

class EditorSceneTransformScript {
public:
    struct Inspection {
        int frame;
        SceneTransformTarget target;
    };

    static EditorSceneTransformScript read(const std::filesystem::path& path, int frameLimit);

    void runFrame(int frame, EditorSceneTransforms& commands);
    std::span<const Inspection> inspections() const { return inspections_; }

private:
    enum class Operation { Inspect, Preview, Apply, Commit, Cancel, Undo, Redo };

    struct Step {
        int frame;
        Operation operation;
        std::string object;
        std::optional<std::array<float, 3>> translation;
        std::optional<std::array<float, 3>> rotationDegrees;
        std::optional<std::array<float, 3>> scale;
        std::optional<bool> suppressed;
    };

    std::vector<Step> steps_;
    std::vector<Inspection> inspections_;
    std::optional<SceneTransformTarget> previewOrigin_;
    std::size_t next_ = 0;
};

} // namespace engine::editor
