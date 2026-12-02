#include "engine/editor/EditorSceneTransformScript.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <fstream>
#include <stdexcept>
#include <utility>

namespace engine::editor {
namespace {

using nlohmann::json;

std::optional<std::array<float, 3>> readVector(const json& step, const char* name) {
    const auto value = step.find(name);
    if (value == step.end()) {
        return std::nullopt;
    }
    if (!value->is_array() || value->size() != 3 || !std::ranges::all_of(*value, &json::is_number)) {
        throw std::runtime_error(std::string(name) + " requires three numbers.");
    }
    const auto vector = value->get<std::array<float, 3>>();
    if (!std::ranges::all_of(vector, [](float component) { return std::isfinite(component); })) {
        throw std::runtime_error(std::string(name) + " requires finite values.");
    }
    return vector;
}

} // namespace

EditorSceneTransformScript EditorSceneTransformScript::read(const std::filesystem::path& path, int frameLimit) {
    if (frameLimit < 1) {
        throw std::runtime_error("A scene transform script requires a positive frame limit.");
    }
    std::ifstream stream(path, std::ios::binary);
    if (!stream) {
        throw std::runtime_error("Could not read scene transform script " + path.generic_string());
    }
    const auto document = json::parse(stream);
    if (document.value("schema", "") != "phlosion-scene-transform-script-v1") {
        throw std::runtime_error("Use the phlosion-scene-transform-script-v1 schema.");
    }
    const auto& steps = document.at("steps");
    if (!steps.is_array() || steps.empty()) {
        throw std::runtime_error("A scene transform script requires at least one step.");
    }
    const std::array operations{
        std::pair{"inspect", Operation::Inspect}, std::pair{"expect", Operation::Expect}, std::pair{"preview", Operation::Preview},
        std::pair{"apply", Operation::Apply}, std::pair{"commit", Operation::Commit},
        std::pair{"cancel", Operation::Cancel}, std::pair{"undo", Operation::Undo}, std::pair{"redo", Operation::Redo}
    };
    EditorSceneTransformScript script;
    script.projectId_ = document.value("project_id", "");
    script.sceneId_ = document.value("scene_id", "");
    if ((document.contains("project_id") && script.projectId_.empty()) ||
        (document.contains("scene_id") && script.sceneId_.empty())) {
        throw std::runtime_error("Scene transform project and scene IDs must be nonempty.");
    }
    auto previousFrame = -1;
    for (const auto& step : steps) {
        const auto& frame = step.at("frame");
        if (!frame.is_number_integer() || frame.get<std::uint64_t>() >= static_cast<std::uint64_t>(frameLimit) ||
            frame.get<int>() <= previousFrame) {
            throw std::runtime_error("Scene transform frames must increase from zero and fit inside --frames.");
        }
        const auto name = step.at("op").get<std::string>();
        const auto operation = std::ranges::find(operations, name, [](const auto& entry) { return entry.first; });
        if (operation == operations.end()) {
            throw std::runtime_error("Unknown scene transform operation " + name);
        }
        Step entry{.frame = frame.get<int>(), .operation = operation->second, .object = step.value("object", "")};
        const bool usesFields = entry.operation == Operation::Expect || entry.operation == Operation::Preview ||
            entry.operation == Operation::Apply;
        if ((usesFields || entry.operation == Operation::Inspect) != !entry.object.empty()) {
            throw std::runtime_error("Inspect, expect, preview and apply require the object's stable ID.");
        }
        for (const auto& field : step.items()) {
            const auto& key = field.key();
            if (key == "frame" || key == "op" || key == "object") {
                continue;
            }
            if (!usesFields || (key != "translation" && key != "rotation_degrees" && key != "scale" && key != "suppressed")) {
                throw std::runtime_error("Unexpected scene transform field " + key + " for " + name);
            }
        }
        if (usesFields) {
            entry.translation = readVector(step, "translation");
            entry.rotationDegrees = readVector(step, "rotation_degrees");
            entry.scale = readVector(step, "scale");
            if (step.contains("suppressed")) {
                entry.suppressed = step.at("suppressed").get<bool>();
            }
            if (!entry.translation && !entry.rotationDegrees && !entry.scale && !entry.suppressed) {
                throw std::runtime_error("Scene transform " + name + " requires at least one transform field.");
            }
        }
        previousFrame = entry.frame;
        script.steps_.push_back(std::move(entry));
    }
    return script;
}

void EditorSceneTransformScript::checkContext(std::string_view projectId, std::string_view sceneId) const {
    if (!projectId_.empty() && projectId_ != projectId) {
        throw std::runtime_error("Scene transform script expects project " + projectId_ + ", opened " + std::string(projectId) + ".");
    }
    if (!sceneId_.empty() && sceneId_ != sceneId) {
        throw std::runtime_error("Scene transform script expects scene " + sceneId_ + ", opened " + std::string(sceneId) + ".");
    }
}

void EditorSceneTransformScript::checkWriteAccess(bool allowWrite) const {
    const bool saves = std::ranges::any_of(steps_, [](const Step& step) {
        return step.operation == Operation::Apply || step.operation == Operation::Commit ||
            step.operation == Operation::Undo || step.operation == Operation::Redo;
    });
    if (saves && !allowWrite) {
        throw std::runtime_error("Saving scene transform commands requires --write.");
    }
    if (saves && (projectId_.empty() || sceneId_.empty())) {
        throw std::runtime_error("A script that saves scene transforms requires project_id and scene_id.");
    }
}

void EditorSceneTransformScript::runFrame(int frame, EditorSceneTransforms& commands) {
    if (next_ == steps_.size() || steps_[next_].frame != frame) {
        return;
    }
    const auto& step = steps_[next_++];
    std::string error;
    const auto fail = [&](std::string_view reason) {
        if (reason.empty()) {
            reason = "The project rejected this scene edit.";
        }
        throw std::runtime_error("Scene transform script frame " + std::to_string(frame) + " failed. " + std::string(reason));
    };
    switch (step.operation) {
    case Operation::Inspect:
    case Operation::Expect:
    case Operation::Preview:
    case Operation::Apply: {
        const auto current = commands.inspect(step.object);
        if (!current) {
            fail("Could not find a unique scene object named " + step.object);
        }
        if (step.operation == Operation::Inspect) {
            inspections_.push_back({frame, *current});
            return;
        }
        const SceneTransform after{
            step.translation.value_or(current->transform.translation),
            step.rotationDegrees.value_or(current->transform.rotationDegrees),
            step.scale.value_or(current->transform.scale),
            step.suppressed.value_or(current->transform.suppressed)
        };
        if (step.operation == Operation::Expect) {
            if (current->transform != after) {
                fail("The scene transform changed for " + step.object + ". Inspect it again before editing.");
            }
            return;
        }
        const auto& before = previewOrigin_ && previewOrigin_->stableId == step.object ? *previewOrigin_ : *current;
        if (step.operation == Operation::Preview) {
            if (commands.preview(before, after, error) == SceneTransformPreview::Rejected) {
                fail(error);
            }
            if (commands.hasPreview()) {
                previewOrigin_ = before;
                return;
            }
        } else if (!commands.apply(before, after, error)) {
            fail(error);
        }
        break;
    }
    case Operation::Commit:
        if (!commands.commit(error)) fail(error);
        break;
    case Operation::Cancel:
        commands.cancel();
        break;
    case Operation::Undo:
        if (!commands.undo(error)) fail(error);
        break;
    case Operation::Redo:
        if (!commands.redo(error)) fail(error);
        break;
    }
    previewOrigin_.reset();
}

void EditorSceneTransformScript::run(EditorSceneTransforms& commands) {
    while (next_ < steps_.size()) {
        runFrame(steps_[next_].frame, commands);
    }
}

json describeSceneTransform(const SceneTransformTarget& target) {
    return {{"id", target.stableId}, {"capabilities", target.capabilities},
        {"translation", target.transform.translation}, {"rotation_degrees", target.transform.rotationDegrees},
        {"scale", target.transform.scale}, {"suppressed", target.transform.suppressed}};
}

json EditorSceneTransformScript::describeInspections() const {
    auto result = json::array();
    for (const auto& inspection : inspections_) {
        auto state = describeSceneTransform(inspection.target);
        state["frame"] = inspection.frame;
        result.push_back(std::move(state));
    }
    return result;
}

} // namespace engine::editor
