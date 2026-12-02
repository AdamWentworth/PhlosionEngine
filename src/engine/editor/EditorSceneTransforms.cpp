#include "engine/editor/EditorSceneTransforms.h"

#include "engine/editor/EditorProjectPlugin.h"

#include <algorithm>
#include <cmath>
#include <unordered_set>
#include <utility>
#include <vector>

namespace engine::editor {
namespace {

EditorProjectLayoutEdit layoutEdit(const SceneTransformTarget& target, const SceneTransform& value) {
    return {target.stableId.c_str(), value.translation, value.rotationDegrees, value.scale, value.suppressed};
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

} // namespace

void EditorSceneTransforms::sceneOpened() {
    pending_.reset();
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
            match = SceneTransformTarget{object.stableId,
                {object.translation, object.rotationDegrees, object.scale, object.suppressed},
                object.capabilities, sceneGeneration_};
        }
    }
    return match;
}

bool EditorSceneTransforms::validate(const SceneTransformTarget& before, const SceneTransform& after,
                                     std::string& error) const {
    if (pending_ && pending_->before != before) {
        error = "Finish or cancel the current scene transform preview first.";
        return false;
    }
    const auto current = inspect(before.stableId);
    if (!current || *current != (pending_ ? pending_->observed : before)) {
        error = "The scene object changed or is unavailable. Inspect it again before editing.";
        return false;
    }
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

bool EditorSceneTransforms::applyBatch(std::span<const SceneTransformEdit> edits, std::string& error) {
    if (pending_) {
        error = "Finish or cancel the current scene transform preview first.";
        return false;
    }
    std::unordered_set<std::string_view> objects;
    std::vector<EditorProjectLayoutEdit> changes;
    changes.reserve(edits.size());
    const SceneTransformEdit* lastChanged = nullptr;
    for (const auto& edit : edits) {
        if (!objects.insert(edit.before.stableId).second) {
            error = "A scene transform batch repeats the object " + edit.before.stableId + ".";
            return false;
        }
        if (!validate(edit.before, edit.after, error)) {
            return false;
        }
        if (edit.after != edit.before.transform) {
            lastChanged = &edit;
            changes.push_back(layoutEdit(edit.before, edit.after));
        }
    }
    if (changes.empty()) {
        error.clear();
        return true;
    }
    if (applyBatch_) {
        return applyBatch_(&runtime_, changes.data(), changes.size(), &error);
    }
    if (changes.size() == 1) {
        return apply(lastChanged->before, lastChanged->after, error);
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
