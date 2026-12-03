#include "engine/editor/EditorSceneTransforms.h"

#include "engine/editor/EditorProjectPlugin.h"

#include <algorithm>
#include <cmath>
#include <numeric>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace engine::editor {
namespace {

EditorProjectLayoutEdit layoutEdit(const SceneTransformTarget& target, const SceneTransform& value) {
    return {target.stableId.c_str(), value.translation, value.rotationDegrees, value.scale, value.suppressed};
}

std::vector<EditorProjectLayoutEdit> changedLayoutEdits(std::span<const SceneTransformEdit> edits) {
    std::vector<EditorProjectLayoutEdit> changes;
    changes.reserve(edits.size());
    for (const auto& edit : edits) {
        if (edit.after != edit.before.transform) {
            changes.push_back(layoutEdit(edit.before, edit.after));
        }
    }
    return changes;
}

bool finite(const std::array<float, 3>& vector) {
    return std::ranges::all_of(vector, [](float value) { return std::isfinite(value); });
}

bool permits(const SceneTransformTarget& before, const SceneTransform& after) {
    for (std::size_t axis = 0; axis < after.translation.size(); ++axis) {
        if (before.transform.translation[axis] != after.translation[axis] &&
            !editorProjectLayoutCanTranslateAxis(before.capabilities, axis)) {
            return false;
        }
    }
    return (before.transform.rotationDegrees == after.rotationDegrees || (before.capabilities & EditorProjectLayoutRotate)) &&
        (before.transform.scale == after.scale || (before.capabilities & EditorProjectLayoutScale)) &&
        (before.transform.suppressed == after.suppressed || (before.capabilities & EditorProjectLayoutSuppress));
}

SceneTransformTarget transformTarget(const EditorProjectLayoutObject& object, std::uint64_t generation) {
    return {object.stableId, {object.translation, object.rotationDegrees, object.scale, object.suppressed},
            object.capabilities, generation, object.coordinateSystem ? object.coordinateSystem : "",
            object.useGridTranslationEditor};
}

bool validateFields(const SceneTransformTarget& before, const SceneTransform& after, std::string& error) {
    if (!finite(after.translation) || !finite(after.rotationDegrees) || !finite(after.scale)) {
        error = "Scene transforms require finite values.";
        return false;
    }
    if (!permits(before, after)) {
        error = "The scene object has a read-only transform or visibility field in this edit.";
        return false;
    }
    error.clear();
    return true;
}

constexpr auto kStaleObject = "The scene object changed or is unavailable. Inspect it again before editing.";

} // namespace

bool arrangeScenePositions(std::span<SceneTransformEdit> edits, std::size_t axis,
                           ScenePositionArrangement arrangement, std::string& error) {
    const bool distribute = arrangement == ScenePositionArrangement::Distribute;
    if (axis >= 3 || edits.size() < (distribute ? 3u : 2u)) {
        error = "Choose a position axis and enough objects for the arrangement.";
        return false;
    }
    std::unordered_set<std::string_view> identities;
    std::vector<SceneTransformEdit*> ordered;
    ordered.reserve(edits.size());
    const auto& coordinateSystem = edits.front().before.coordinateSystem;
    for (auto& edit : edits) {
        const auto& before = edit.before;
        if (coordinateSystem.empty() || before.coordinateSystem != coordinateSystem || before.usesGridTranslation) {
            error = "Selected objects must share a position coordinate system and use continuous translation.";
            return false;
        }
        if (before.stableId.empty() || !identities.insert(before.stableId).second ||
            !finite(before.transform.translation) || !editorProjectLayoutCanTranslateAxis(before.capabilities, axis)) {
            error = "Each selected object needs a distinct identity and an editable position on this axis.";
            return false;
        }
        ordered.push_back(&edit);
    }
    std::ranges::sort(ordered, [axis](const auto* a, const auto* b) {
        const auto left = a->before.transform.translation[axis];
        const auto right = b->before.transform.translation[axis];
        return left == right ? a->before.stableId < b->before.stableId : left < right;
    });
    const auto minimum = static_cast<double>(ordered.front()->before.transform.translation[axis]);
    const auto maximum = static_cast<double>(ordered.back()->before.transform.translation[axis]);
    double aligned = 0.0;
    switch (arrangement) {
    case ScenePositionArrangement::AlignMinimum: aligned = minimum; break;
    case ScenePositionArrangement::AlignCenter: aligned = std::midpoint(minimum, maximum); break;
    case ScenePositionArrangement::AlignMaximum: aligned = maximum; break;
    case ScenePositionArrangement::Distribute: break;
    default:
        error = "Choose a scene arrangement.";
        return false;
    }
    const auto last = ordered.size() - 1;
    const auto spacing = (maximum - minimum) / static_cast<double>(last);
    for (std::size_t index = 0; index < ordered.size(); ++index) {
        auto& edit = *ordered[index];
        edit.after = edit.before.transform;
        if (!distribute || (index != 0 && index != last)) {
            const auto position = distribute ? std::fma(spacing, static_cast<double>(index), minimum) : aligned;
            edit.after.translation[axis] = static_cast<float>(position);
        }
    }
    error.clear();
    return true;
}

void EditorSceneTransforms::sceneOpened() {
    pending_.reset();
    batchPreviewActive_ = false;
    ++sceneGeneration_;
}

std::optional<SceneTransformTarget> EditorSceneTransforms::inspect(std::string_view stableId) const {
    if (stableId.empty()) {
        return std::nullopt;
    }
    std::optional<SceneTransformTarget> match;
    const auto count = runtime_.layoutObjectCount();
    for (std::size_t index = 0; index < count; ++index) {
        const auto object = runtime_.layoutObject(index);
        if (object.stableId && stableId == object.stableId) {
            if (match) {
                return std::nullopt;
            }
            match = transformTarget(object, sceneGeneration_);
        }
    }
    return match;
}

std::vector<std::optional<SceneTransformTarget>> EditorSceneTransforms::inspectBatch(
    std::span<const std::string_view> stableIds) const {
    struct Match {
        std::optional<SceneTransformTarget> target;
        bool ambiguous = false;
    };
    std::unordered_map<std::string_view, Match> matches;
    matches.reserve(stableIds.size());
    for (const auto id : stableIds) {
        if (!id.empty()) {
            matches.try_emplace(id);
        }
    }
    if (matches.empty()) {
        return std::vector<std::optional<SceneTransformTarget>>(stableIds.size());
    }
    const auto count = runtime_.layoutObjectCount();
    for (std::size_t index = 0; index < count; ++index) {
        const auto object = runtime_.layoutObject(index);
        if (!object.stableId) {
            continue;
        }
        const auto match = matches.find(object.stableId);
        if (match == matches.end() || match->second.ambiguous) {
            continue;
        }
        auto& entry = match->second;
        if (entry.target) {
            entry.target.reset();
            entry.ambiguous = true;
        } else {
            entry.target = transformTarget(object, sceneGeneration_);
        }
    }
    std::vector<std::optional<SceneTransformTarget>> result;
    result.reserve(stableIds.size());
    for (const auto id : stableIds) {
        result.push_back(id.empty() ? std::nullopt : matches.at(id).target);
    }
    return result;
}

bool EditorSceneTransforms::validate(const SceneTransformTarget& before, const SceneTransform& after,
                                     std::string& error) const {
    if (batchPreviewActive_ || (pending_ && pending_->before != before)) {
        error = "Finish or cancel the current scene transform preview first.";
        return false;
    }
    const auto current = inspect(before.stableId);
    if (!current || *current != (pending_ ? pending_->observed : before)) {
        error = kStaleObject;
        return false;
    }
    return validateFields(before, after, error);
}

SceneTransformPreview EditorSceneTransforms::preview(const SceneTransformTarget& before, const SceneTransform& after,
                                                     std::string& error) {
    if (!validate(before, after, error)) {
        return SceneTransformPreview::Rejected;
    }
    if (after == before.transform) {
        const bool hadPreview = hasPreview();
        cancel();
        return hadPreview ? SceneTransformPreview::Updated : SceneTransformPreview::Unchanged;
    }
    if (pending_ && pending_->after == after) {
        return SceneTransformPreview::Unchanged;
    }
    if (!runtime_.previewLayoutObjectOverride(layoutEdit(before, after), &error)) {
        runtime_.cancelLayoutObjectOverride(before.stableId.c_str());
        pending_.reset();
        return SceneTransformPreview::Rejected;
    }
    auto observed = inspect(before.stableId);
    if (!observed) {
        runtime_.cancelLayoutObjectOverride(before.stableId.c_str());
        pending_.reset();
        error = "The project lost the scene object during the transform preview.";
        return SceneTransformPreview::Rejected;
    }
    pending_ = Pending{before, after, std::move(*observed)};
    return SceneTransformPreview::Updated;
}

bool EditorSceneTransforms::commit(std::string& error) {
    if (batchPreviewActive_) {
        error = "Cancel the batch preview before saving scene transforms.";
        return false;
    }
    if (!pending_) {
        error = "There is no scene transform preview to commit.";
        return false;
    }
    if (!validate(pending_->before, pending_->after, error) ||
        !runtime_.commitLayoutObjectOverride(pending_->before.stableId.c_str(), &error)) {
        cancel();
        return false;
    }
    pending_.reset();
    return true;
}

void EditorSceneTransforms::cancel() {
    if (batchPreviewActive_) {
        previewBatch_(&runtime_, nullptr, 0, nullptr);
        batchPreviewActive_ = false;
    }
    if (pending_) {
        runtime_.cancelLayoutObjectOverride(pending_->before.stableId.c_str());
        pending_.reset();
    }
}

bool EditorSceneTransforms::apply(const SceneTransformTarget& before, const SceneTransform& after, std::string& error) {
    if (pending_) {
        return preview(before, after, error) != SceneTransformPreview::Rejected && (!pending_ || commit(error));
    }
    if (!validate(before, after, error)) {
        return false;
    }
    if (after == before.transform || runtime_.setLayoutObjectOverride(layoutEdit(before, after), &error)) {
        return true;
    }
    runtime_.cancelLayoutObjectOverride(before.stableId.c_str());
    return false;
}

bool EditorSceneTransforms::validateBatch(std::span<const SceneTransformEdit> edits, std::string& error) const {
    if (hasPreview()) {
        error = "Finish or cancel the current scene transform preview first.";
        return false;
    }
    std::vector<std::string_view> ids;
    ids.reserve(edits.size());
    for (const auto& edit : edits) {
        ids.emplace_back(edit.before.stableId);
    }
    const auto current = inspectBatch(ids);
    std::unordered_set<std::string_view> objects;
    for (std::size_t index = 0; index < edits.size(); ++index) {
        const auto& edit = edits[index];
        if (!objects.insert(edit.before.stableId).second) {
            error = "A scene transform batch repeats the object " + edit.before.stableId + ".";
            return false;
        }
        if (current[index] != edit.before) {
            error = kStaleObject;
            return false;
        }
        if (!validateFields(edit.before, edit.after, error)) {
            return false;
        }
    }
    error.clear();
    return true;
}

bool EditorSceneTransforms::previewBatch(std::span<const SceneTransformEdit> edits, std::string& error) {
    if (!validateBatch(edits, error)) {
        return false;
    }
    const auto changes = changedLayoutEdits(edits);
    if (changes.empty()) {
        return true;
    }
    if (!previewBatch_) {
        error = "The project does not support previewing a scene transform batch.";
        return false;
    }
    batchPreviewActive_ = previewBatch_(&runtime_, changes.data(), changes.size(), &error);
    return batchPreviewActive_;
}

bool EditorSceneTransforms::applyBatch(std::span<const SceneTransformEdit> edits, std::string& error) {
    if (!validateBatch(edits, error)) {
        return false;
    }
    const auto changes = changedLayoutEdits(edits);
    if (changes.empty()) {
        return true;
    }
    if (applyBatch_) {
        return applyBatch_(&runtime_, changes.data(), changes.size(), &error);
    }
    if (changes.size() == 1) {
        const auto changed = std::ranges::find_if(edits, [](const SceneTransformEdit& edit) {
            return edit.after != edit.before.transform;
        });
        return apply(changed->before, changed->after, error);
    }
    error = "The project does not support saving a scene transform batch.";
    return false;
}

bool EditorSceneTransforms::undo(std::string& error) {
    cancel();
    return runtime_.undoSceneEdit(&error);
}

bool EditorSceneTransforms::redo(std::string& error) {
    cancel();
    return runtime_.redoSceneEdit(&error);
}

} // namespace engine::editor
