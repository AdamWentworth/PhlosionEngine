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

bool transformField(std::string_view name) {
    return name == "translation" || name == "rotation_degrees" || name == "scale" || name == "suppressed";
}

} // namespace

SceneTransform EditorSceneTransformScript::Change::applyTo(const SceneTransform& before) const {
    return {translation.value_or(before.translation), rotationDegrees.value_or(before.rotationDegrees),
            scale.value_or(before.scale), suppressed.value_or(before.suppressed)};
}

EditorSceneTransformScript::Change EditorSceneTransformScript::readChange(
    const json& value, std::string_view operation, bool usesFields) {
    Change change;
    change.object = value.value("object", "");
    if (usesFields) {
        change.translation = readVector(value, "translation");
        change.rotationDegrees = readVector(value, "rotation_degrees");
        change.scale = readVector(value, "scale");
        if (value.contains("suppressed")) {
            change.suppressed = value.at("suppressed").get<bool>();
        }
        if (!change.translation && !change.rotationDegrees && !change.scale && !change.suppressed) {
            throw std::runtime_error("Scene transform " + std::string(operation) + " requires at least one transform field.");
        }
    }
    return change;
}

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
        std::pair{"preview_batch", Operation::PreviewBatch}, std::pair{"apply", Operation::Apply},
        std::pair{"apply_batch", Operation::ApplyBatch},
        std::pair{"commit", Operation::Commit},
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
        Step entry{.frame = frame.get<int>(), .operation = operation->second, .change = {}, .batch = {}};
        const bool batch = entry.operation == Operation::ApplyBatch || entry.operation == Operation::PreviewBatch;
        const bool usesFields = entry.operation == Operation::Expect || entry.operation == Operation::Preview ||
            entry.operation == Operation::Apply;
        for (const auto& field : step.items()) {
            const auto& key = field.key();
            if (key == "frame" || key == "op" || (batch && key == "edits") || (!batch && key == "object")) {
                continue;
            }
            if (!usesFields || !transformField(key)) {
                throw std::runtime_error("Unexpected scene transform field " + key + " for " + name);
            }
        }
        if (batch) {
            const auto edits = step.find("edits");
            if (edits == step.end() || !edits->is_array() || edits->empty()) {
                throw std::runtime_error("Scene transform " + name + " requires a nonempty edits array.");
            }
            entry.batch.reserve(edits->size());
            for (const auto& edit : *edits) {
                for (const auto& field : edit.items()) {
                    if (field.key() != "object" && field.key() != "expect" && !transformField(field.key())) {
                        throw std::runtime_error("Unexpected scene transform field " + field.key() + " in batch edit.");
                    }
                }
                auto change = readChange(edit, name, true);
                if (change.object.empty()) {
                    throw std::runtime_error("Each scene transform batch edit requires an object's stable ID.");
                }
                std::optional<Change> guard;
                if (const auto expected = edit.find("expect"); expected != edit.end()) {
                    if (!expected->is_object()) {
                        throw std::runtime_error("A scene transform batch guard must be an object.");
                    }
                    for (const auto& field : expected->items()) {
                        if (!transformField(field.key())) {
                            throw std::runtime_error("Unexpected scene transform field " + field.key() + " in batch guard.");
                        }
                    }
                    guard = readChange(*expected, "batch guard", true);
                }
                entry.batch.push_back({std::move(change), std::move(guard)});
            }
        } else {
            entry.change = readChange(step, name, usesFields);
            if ((usesFields || entry.operation == Operation::Inspect) != !entry.change.object.empty()) {
                throw std::runtime_error("Inspect, expect, preview and apply require the object's stable ID.");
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
        return step.operation == Operation::Apply || step.operation == Operation::ApplyBatch || step.operation == Operation::Commit ||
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
    const auto inspect = [&](const std::string& object) {
        auto current = commands.inspect(object);
        if (!current) {
            fail("Could not find a unique scene object named " + object);
        }
        return std::move(*current);
    };
    switch (step.operation) {
    case Operation::Inspect:
    case Operation::Expect:
    case Operation::Preview:
    case Operation::Apply: {
        const auto current = inspect(step.change.object);
        if (step.operation == Operation::Inspect) {
            inspections_.push_back({frame, current});
            return;
        }
        const SceneTransform after = step.change.applyTo(current.transform);
        if (step.operation == Operation::Expect) {
            if (current.transform != after) {
                fail("The scene transform changed for " + step.change.object + ". Inspect it again before editing.");
            }
            return;
        }
        const auto& before = previewOrigin_ && previewOrigin_->stableId == step.change.object ? *previewOrigin_ : current;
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
    case Operation::ApplyBatch:
    case Operation::PreviewBatch: {
        std::vector<std::string_view> ids;
        ids.reserve(step.batch.size());
        for (const auto& edit : step.batch) {
            ids.emplace_back(edit.change.object);
        }
        auto current = commands.inspectBatch(ids);
        std::vector<SceneTransformEdit> edits;
        edits.reserve(step.batch.size());
        for (std::size_t index = 0; index < step.batch.size(); ++index) {
            const auto& edit = step.batch[index];
            auto& before = current[index];
            if (!before) {
                fail("Could not find a unique scene object named " + edit.change.object);
            }
            if (edit.expected && edit.expected->applyTo(before->transform) != before->transform) {
                fail("The scene transform changed for " + edit.change.object + ". Inspect it again before editing.");
            }
            const auto after = edit.change.applyTo(before->transform);
            edits.push_back({std::move(*before), after});
        }
        if (step.operation == Operation::PreviewBatch) {
            if (!commands.previewBatch(edits, error)) fail(error);
            auto previewed = commands.inspectBatch(ids);
            for (std::size_t index = 0; index < ids.size(); ++index) {
                if (!previewed[index]) {
                    commands.cancel();
                    fail("The project lost the scene object during the transform preview.");
                }
                inspections_.push_back({frame, std::move(*previewed[index])});
            }
        } else if (!commands.applyBatch(edits, error)) {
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
