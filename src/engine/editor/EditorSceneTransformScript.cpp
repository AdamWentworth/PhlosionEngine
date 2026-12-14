#include "engine/editor/EditorSceneTransformScript.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <fstream>
#include <stdexcept>
#include <unordered_set>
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

SceneTransformChange readChange(const json& value, std::string_view operation, bool usesFields) {
    SceneTransformChange change;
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

json readTransformDocument(const std::filesystem::path& path, std::string_view kind) {
    std::ifstream stream(path, std::ios::binary);
    if (!stream) {
        throw std::runtime_error("Could not read scene transform " + std::string(kind) + " " + path.generic_string());
    }
    return json::parse(stream);
}

std::vector<SceneTransformEdit> resolveBatch(std::span<const SceneTransformBatchEdit> batch,
    const EditorSceneTransforms& commands, std::string_view errorPrefix = {}) {
    std::vector<std::string_view> ids;
    ids.reserve(batch.size());
    for (const auto& edit : batch) {
        ids.emplace_back(edit.change.object);
    }
    auto current = commands.inspectBatch(ids);
    std::vector<SceneTransformEdit> edits;
    edits.reserve(batch.size());
    for (std::size_t index = 0; index < batch.size(); ++index) {
        const auto& edit = batch[index];
        auto& before = current[index];
        if (!before) {
            throw std::runtime_error(std::string(errorPrefix) + "Could not find a unique scene object named " + edit.change.object);
        }
        if (edit.expected && edit.expected->applyTo(before->transform) != before->transform) {
            throw std::runtime_error(std::string(errorPrefix) + "The scene transform changed for " + edit.change.object +
                ". Inspect it again before editing.");
        }
        const auto after = edit.change.applyTo(before->transform);
        edits.push_back({std::move(*before), after});
    }
    return edits;
}

} // namespace

SceneTransform SceneTransformChange::applyTo(const SceneTransform& before) const {
    return {translation.value_or(before.translation), rotationDegrees.value_or(before.rotationDegrees),
            scale.value_or(before.scale), suppressed.value_or(before.suppressed)};
}

GuardedSceneTransformPlan GuardedSceneTransformPlan::read(const std::filesystem::path& path) {
    return parse(readTransformDocument(path, "plan"));
}

GuardedSceneTransformPlan GuardedSceneTransformPlan::parse(const json& document) {
    if (!document.is_object() || document.value("schema", "phlosion-scene-transform-plan-v1") != "phlosion-scene-transform-plan-v1") {
        throw std::runtime_error("Use the phlosion-scene-transform-plan-v1 schema.");
    }
    for (const auto& field : document.items()) {
        if (field.key() != "schema" && field.key() != "project_id" && field.key() != "scene_id" &&
            field.key() != "edits" && field.key() != "arrangement" && field.key() != "expected_dependents") {
            throw std::runtime_error("Unexpected scene transform plan field " + field.key() + '.');
        }
    }
    GuardedSceneTransformPlan plan;
    plan.projectId_ = document.value("project_id", "");
    plan.sceneId_ = document.value("scene_id", "");
    if (plan.projectId_.empty() || plan.sceneId_.empty()) {
        throw std::runtime_error("Scene transform plans require project_id and scene_id.");
    }
    bool measured = false;
    if (const auto value = document.find("arrangement"); value != document.end()) {
        if (!value->is_object() || !value->contains("coordinate_system") ||
            !value->contains("axis") || !value->contains("mode")) {
            throw std::runtime_error("A scene arrangement requires coordinate_system, axis, and mode.");
        }
        auto coordinateSystem = value->at("coordinate_system").get<std::string>();
        const auto axis = value->at("axis").get<std::string>();
        const auto mode = value->at("mode").get<std::string>();
        constexpr std::array modes{
            std::pair{"minimum", ScenePositionArrangement::AlignMinimum},
            std::pair{"midpoint", ScenePositionArrangement::AlignCenter},
            std::pair{"maximum", ScenePositionArrangement::AlignMaximum},
            std::pair{"distribute", ScenePositionArrangement::Distribute},
            std::pair{"low_edge", ScenePositionArrangement::AlignLowEdge},
            std::pair{"bounds_center", ScenePositionArrangement::AlignBoundsCenter},
            std::pair{"high_edge", ScenePositionArrangement::AlignHighEdge},
            std::pair{"equal_gaps", ScenePositionArrangement::EqualGaps},
            std::pair{"fixed_gap", ScenePositionArrangement::FixedGap}
        };
        const auto arrangement = std::ranges::find(modes, mode, [](const auto& item) { return item.first; });
        constexpr std::string_view axes = "xyz";
        const auto index = axis.size() == 1 ? axes.find(axis.front()) : std::string_view::npos;
        if (coordinateSystem.empty() || index == std::string_view::npos || arrangement == modes.end()) {
            throw std::runtime_error("Use a nonempty coordinate_system, axis x/y/z, and a supported arrangement mode.");
        }
        double gap = 0;
        if (arrangement->second == ScenePositionArrangement::FixedGap) {
            const auto field = value->find("gap");
            if (field != value->end() && field->is_number()) gap = field->get<double>();
            else gap = -1;
            if (value->size() != 4 || !std::isfinite(gap) || gap < 0) {
                throw std::runtime_error("A fixed_gap arrangement requires a finite gap of zero or more.");
            }
        } else if (value->size() != 3) {
            throw std::runtime_error("Only fixed_gap accepts a gap. Check for unexpected arrangement fields.");
        }
        measured = needsMeshBounds(arrangement->second);
        plan.arrangement_ = Arrangement{std::move(coordinateSystem), index, arrangement->second, gap, {}};
    }
    const auto& edits = document.at("edits");
    if (!edits.is_array() || edits.empty() || edits.size() > 128) {
        throw std::runtime_error("Scene transform plans require 1 to 128 edits.");
    }
    plan.edits_.reserve(edits.size());
    const auto fields = [](json value, bool optional) {
        if (!value.is_object()) {
            throw std::runtime_error("Scene transform expectations and updates must be objects.");
        }
        for (auto field = value.begin(); field != value.end();) {
            if (!transformField(field.key())) {
                throw std::runtime_error("Unexpected scene transform field " + field.key() + '.');
            }
            if (optional && field.value().is_null()) {
                field = value.erase(field);
            } else {
                ++field;
            }
        }
        return readChange(value, optional ? "plan update" : "plan expectation", true);
    };
    const auto expectation = [&](const json& object) {
        auto expected = fields(object, false);
        if (!expected.translation || !expected.rotationDegrees || !expected.scale || !expected.suppressed) {
            throw std::runtime_error("Every scene transform plan edit requires the full expected transform.");
        }
        return expected;
    };
    std::unordered_set<std::string> objects;
    if (const auto targets = document.find("expected_dependents"); targets != document.end()) {
        if (!targets->is_object()) throw std::runtime_error("expected_dependents must map object IDs to transforms.");
        auto& expected = plan.expectedDependents_.emplace();
        for (const auto& [id, state] : targets->items()) {
            if (id.empty()) throw std::runtime_error("Expected dependent IDs cannot be empty.");
            expected.emplace(id, expectation(state).applyTo({}));
            objects.insert(id);
        }
    }
    for (const auto& item : edits) {
        if (!item.is_object() || item.size() != (plan.arrangement_ && !measured ? 2u : 3u) ||
            !item.contains("object_id") || !item.contains("expected") || (!plan.arrangement_ && !item.contains("update")) ||
            (measured && !item.contains("expected_bounds"))) {
            if (measured) throw std::runtime_error("Each measured arrangement edit requires object_id, expected and expected_bounds.");
            throw std::runtime_error(plan.arrangement_ ? "Each arrangement edit accepts only object_id and expected."
                                                      : "Each scene transform plan edit requires object_id, expected, and update.");
        }
        if (measured) {
            const auto& box = item.at("expected_bounds");
            if (!box.is_object() || box.size() != 2 || !box.contains("minimum") || !box.contains("maximum")) {
                throw std::runtime_error("Expected mesh bounds require minimum and maximum vectors.");
            }
            plan.arrangement_->expectedBounds.push_back({*readVector(box, "minimum"), *readVector(box, "maximum")});
        }
        auto object = item.at("object_id").get<std::string>();
        if (object.empty() || !objects.insert(object).second) {
            throw std::runtime_error("Scene transform plans require nonempty, distinct object IDs.");
        }
        auto expected = expectation(item.at("expected"));
        auto change = plan.arrangement_ ? SceneTransformChange{} : fields(item.at("update"), true);
        change.object = std::move(object);
        plan.edits_.push_back({std::move(change), std::move(expected)});
    }
    return plan;
}

std::vector<SceneTransformEdit> GuardedSceneTransformPlan::resolve(std::string_view projectId, std::string_view sceneId,
    const EditorSceneTransforms& commands) const {
    if (projectId_ != projectId || sceneId_ != sceneId) {
        throw std::runtime_error("The plan belongs to a different project or scene.");
    }
    if (expectedDependents_ && !commands.supportsBatchPreview()) {
        throw std::runtime_error("This project cannot preview the plan's dependent objects.");
    }
    auto edits = resolveBatch(edits_, commands);
    if (arrangement_) {
        if (std::ranges::any_of(edits, [&](const auto& edit) {
                return edit.before.coordinateSystem != arrangement_->coordinateSystem;
            })) {
            throw std::runtime_error("The scene objects do not match the plan's expected coordinate system.");
        }
        const auto& expected = arrangement_->expectedBounds;
        if (!expected.empty()) {
            const auto current = commands.measure(edits);
            if (current.size() != expected.size()) {
                throw std::runtime_error("Could not measure every mesh in the arrangement.");
            }
            for (std::size_t i = 0; i < expected.size(); ++i) {
                if (current[i] != expected[i]) {
                    throw std::runtime_error("Mesh bounds changed for " + edits[i].before.stableId + ". Prepare the plan again.");
                }
            }
        }
        std::string error;
        if (!arrangeScenePositions(edits, arrangement_->axis, arrangement_->mode, error, expected, arrangement_->gap)) {
            throw std::runtime_error(error);
        }
    }
    return edits;
}

bool GuardedSceneTransformPlan::preview(std::span<const SceneTransformEdit> edits, EditorSceneTransforms& commands,
    std::vector<SceneTransformEdit>& dependents, std::string& error) const {
    if (!commands.previewWithDependents(edits, dependents, error)) return false;
    if (!expectedDependents_) return true;
    const auto& expected = *expectedDependents_;
    if (dependents.size() == expected.size() && std::ranges::all_of(dependents, [&](const auto& edit) {
            const auto match = expected.find(edit.before.stableId);
            return match != expected.end() && match->second == edit.before.transform;
        })) return true;
    commands.cancel();
    error = "The dependent objects or their transforms changed. Prepare the plan again.";
    return false;
}

EditorSceneTransformScript EditorSceneTransformScript::read(const std::filesystem::path& path, int frameLimit) {
    if (frameLimit < 1) {
        throw std::runtime_error("A scene transform script requires a positive frame limit.");
    }
    const auto document = readTransformDocument(path, "script");
    if (document.value("schema", "") != "phlosion-scene-transform-script-v1") {
        throw std::runtime_error("Use the phlosion-scene-transform-script-v1 schema.");
    }
    const auto& steps = document.at("steps");
    if (!steps.is_array() || steps.empty()) {
        throw std::runtime_error("A scene transform script requires at least one step.");
    }
    const std::array operations{
        std::pair{"inspect", Operation::Inspect}, std::pair{"expect", Operation::Expect}, std::pair{"preview", Operation::Preview},
        std::pair{"preview_batch", Operation::PreviewBatch}, std::pair{"preview_plan", Operation::PreviewPlan},
        std::pair{"apply", Operation::Apply},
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
        Step entry{.frame = frame.get<int>(), .operation = operation->second, .change = {}, .batch = {}, .plan = {}};
        const bool batch = entry.operation == Operation::ApplyBatch || entry.operation == Operation::PreviewBatch;
        const bool plan = entry.operation == Operation::PreviewPlan;
        const bool usesFields = entry.operation == Operation::Expect || entry.operation == Operation::Preview ||
            entry.operation == Operation::Apply;
        for (const auto& field : step.items()) {
            const auto& key = field.key();
            if (key == "frame" || key == "op" || (batch && key == "edits") || (plan && key == "plan") ||
                (!batch && !plan && key == "object")) {
                continue;
            }
            if (!usesFields || !transformField(key)) {
                throw std::runtime_error("Unexpected scene transform field " + key + " for " + name);
            }
        }
        if (plan) {
            if (script.projectId_.empty() || script.sceneId_.empty() || !step.contains("plan")) {
                throw std::runtime_error("Scene transform preview_plan requires project_id, scene_id, and a guarded plan.");
            }
            entry.plan = GuardedSceneTransformPlan::parse(step.at("plan"));
        } else if (batch) {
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
                std::optional<SceneTransformChange> guard;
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
    case Operation::PreviewPlan:
    case Operation::PreviewBatch: {
        const auto edits = step.plan ? step.plan->resolve(projectId_, sceneId_, commands)
            : resolveBatch(step.batch, commands, "Scene transform script frame " + std::to_string(frame) + " failed. ");
        if (step.operation != Operation::ApplyBatch) {
            std::vector<SceneTransformEdit> dependents;
            const bool staged = step.plan ? step.plan->preview(edits, commands, dependents, error)
                                         : commands.previewBatch(edits, error);
            if (!staged) fail(error);
            std::vector<std::string_view> ids;
            ids.reserve(edits.size());
            for (const auto& edit : edits) {
                ids.emplace_back(edit.before.stableId);
            }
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
