#include "engine/editor/EditorSceneTransforms.h"

#include "engine/editor/EditorProjectPlugin.h"

#include <algorithm>
#include <cmath>
#include <limits>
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

bool validBounds(const SceneMeshBounds& bounds) {
    if (!finite(bounds.minimum) || !finite(bounds.maximum)) return false;
    for (std::size_t i = 0; i < 3; ++i) if (bounds.minimum[i] > bounds.maximum[i]) return false;
    return true;
}

constexpr auto kStaleObject = "The scene object changed or is unavailable. Inspect it again before editing.";

} // namespace

std::optional<SceneMeshBounds> EditorSceneTransforms::measureMesh(const std::string& stableId) const {
    SceneMeshBounds bounds;
    if (!measure_ || !measure_(&runtime_, stableId.c_str(), &bounds) || !validBounds(bounds)) return std::nullopt;
    return bounds;
}

std::vector<SceneMeshBounds> EditorSceneTransforms::measure(std::span<const SceneTransformEdit> edits) const {
    std::vector<SceneMeshBounds> bounds;
    bounds.reserve(edits.size());
    for (const auto& edit : edits) {
        const auto box = measureMesh(edit.before.stableId);
        if (!box) return {};
        bounds.push_back(*box);
    }
    return bounds;
}

std::optional<float> sceneRepeatDistance(std::span<const SceneMeshBounds> bounds, std::size_t axis, double gap) {
    if (bounds.empty() || axis >= 3 || !std::isfinite(gap) || gap < 0) return std::nullopt;
    float low = bounds.front().minimum[axis], high = bounds.front().maximum[axis];
    for (const auto& box : bounds) {
        if (!validBounds(box)) return std::nullopt;
        low = std::min(low, box.minimum[axis]);
        high = std::max(high, box.maximum[axis]);
    }
    const double distance = static_cast<double>(high) - low + gap;
    if (distance <= 0 || distance > std::numeric_limits<float>::max()) return std::nullopt;
    return static_cast<float>(distance);
}

bool arrangeScenePositions(std::span<SceneTransformEdit> edits, std::size_t axis, ScenePositionArrangement arrangement,
                           std::string& error, std::span<const SceneMeshBounds> bounds, double gap) {
    using Mode = ScenePositionArrangement;
    const bool distribute = arrangement == Mode::Distribute;
    const bool equal = arrangement == Mode::EqualGaps;
    const bool edges = needsMeshBounds(arrangement);
    if (axis >= 3 || edits.size() < (distribute || equal ? 3u : 2u)) {
        error = "Choose a position axis and enough objects for the arrangement.";
        return false;
    }
    if (edges && (bounds.size() != edits.size() || !std::ranges::all_of(bounds, validBounds))) {
        error = "Every selected mesh needs valid measurements.";
        return false;
    }
    if (arrangement == Mode::FixedGap && (!std::isfinite(gap) || gap < 0)) {
        error = "Enter a finite gap of zero or more.";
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
    const auto box = [&](const SceneTransformEdit* edit) -> SceneMeshBounds {
        if (!edges) return {edit->before.transform.translation, edit->before.transform.translation};
        return bounds[static_cast<std::size_t>(edit - edits.data())];
    };
    const auto low = [&](const auto* edit) -> double { return box(edit).minimum[axis]; };
    const auto high = [&](const auto* edit) -> double { return box(edit).maximum[axis]; };
    std::ranges::sort(ordered, [&](const auto* a, const auto* b) {
        return low(a) == low(b) ? a->before.stableId < b->before.stableId : low(a) < low(b);
    });
    const double minimum = low(ordered.front());
    const double maximum = high(*std::ranges::max_element(ordered, {}, high));
    const auto last = ordered.size() - 1;
    if (equal) {
        double available = maximum - minimum;
        for (const auto* item : ordered) available -= high(item) - low(item);
        if (available < 0) {
            error = "These meshes need more room. Move the ends apart or choose a fixed gap.";
            return false;
        }
        gap = available / static_cast<double>(last);
    }
    const double center = std::midpoint(minimum, maximum);
    const double step = (maximum - minimum) / static_cast<double>(last);
    double cursor = minimum;
    std::vector<float> positions;
    positions.reserve(ordered.size());
    for (std::size_t i = 0; i < ordered.size(); ++i) {
        const auto* item = ordered[i];
        double position = item->before.transform.translation[axis];
        switch (arrangement) {
        case Mode::AlignMinimum: position = minimum; break;
        case Mode::AlignCenter: position = center; break;
        case Mode::AlignMaximum: position = maximum; break;
        case Mode::Distribute:
            if (i != 0 && i != last) position = std::fma(step, static_cast<double>(i), minimum);
            break;
        case Mode::AlignLowEdge: position += minimum - low(item); break;
        case Mode::AlignBoundsCenter: position += center - std::midpoint(low(item), high(item)); break;
        case Mode::AlignHighEdge: position += maximum - high(item); break;
        case Mode::FixedGap:
        case Mode::EqualGaps:
            position += cursor - low(item);
            cursor += high(item) - low(item) + gap;
            break;
        default:
            error = "Choose a scene arrangement.";
            return false;
        }
        if (!std::isfinite(position) || std::abs(position) > std::numeric_limits<float>::max()) {
            error = "The requested arrangement is outside the position range.";
            return false;
        }
        positions.push_back(static_cast<float>(position));
    }
    for (std::size_t i = 0; i < ordered.size(); ++i) {
        auto& edit = *ordered[i];
        edit.after = edit.before.transform;
        edit.after.translation[axis] = positions[i];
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

bool EditorSceneTransforms::previewWithDependents(std::span<const SceneTransformEdit> edits,
    std::vector<SceneTransformEdit>& dependents, std::string& error) {
    dependents.clear();
    std::vector<SceneTransformTarget> saved;
    std::vector<std::string_view> ids;
    const auto count = runtime_.layoutObjectCount();
    saved.reserve(count);
    for (std::size_t i = 0; i < count; ++i) {
        const auto object = runtime_.layoutObject(i);
        if (object.stableId && *object.stableId) saved.push_back(transformTarget(object, sceneGeneration_));
    }
    ids.reserve(saved.size());
    for (const auto& before : saved) ids.push_back(before.stableId);
    if (!previewBatch(edits, error)) return false;
    if (!hasPreview()) return true;

    std::unordered_map<std::string_view, const SceneTransform*> requested;
    for (const auto& edit : edits) requested.emplace(edit.before.stableId, &edit.after);
    const auto observed = inspectBatch(ids);
    std::vector<SceneTransformEdit> indirect;
    for (std::size_t i = 0; i < ids.size(); ++i) {
        if (!observed[i]) {
            cancel();
            error = "The preview lost or duplicated " + saved[i].stableId + ".";
            return false;
        }
        const auto& after = observed[i]->transform;
        if (const auto direct = requested.find(ids[i]); direct != requested.end()) {
            if (after != *direct->second) {
                cancel();
                error = "The preview would place " + saved[i].stableId +
                        " differently than requested. Check its attachments and transform limits.";
                return false;
            }
        } else if (saved[i].transform != after) {
            indirect.push_back({saved[i], after});
        }
    }
    std::ranges::sort(indirect, {}, [](const auto& edit) -> std::string_view { return edit.before.stableId; });
    dependents = std::move(indirect);
    return true;
}

std::optional<std::vector<SceneTransformEdit>> EditorSceneTransforms::proposeSurfaceSnap(
    std::span<const SceneTransformEdit> selection, ResolveEditorSurfaceSnapFn resolve, std::string& error) const {
    if (!resolve || selection.empty()) {
        error = "Select objects in a scene that supports snapping to surfaces.";
        return std::nullopt;
    }
    if (!validateBatch(selection, error)) return std::nullopt;
    std::vector<const char*> ids;
    std::vector<std::array<float, 3>> positions(selection.size());
    ids.reserve(selection.size());
    for (std::size_t i = 0; i < selection.size(); ++i) {
        ids.push_back(selection[i].before.stableId.c_str());
        positions[i].fill(std::numeric_limits<float>::quiet_NaN());
    }
    if (!resolve(&runtime_, ids.data(), ids.size(), positions.data(), &error)) return std::nullopt;
    std::vector<SceneTransformEdit> edits;
    edits.reserve(selection.size());
    for (std::size_t i = 0; i < selection.size(); ++i) {
        const auto& before = selection[i].before;
        auto after = before.transform;
        after.translation = positions[i];
        if (!validateFields(before, after, error)) return std::nullopt;
        edits.push_back({before, after});
    }
    return edits;
}

std::optional<std::size_t> EditorSceneTransforms::snapToSurface(std::span<const SceneTransformEdit> selection,
    ResolveEditorSurfaceSnapFn resolve, std::string& error) {
    const auto edits = proposeSurfaceSnap(selection, resolve, error);
    if (!edits || !applyBatch(*edits, error)) return std::nullopt;
    return std::ranges::count_if(*edits, [](const auto& edit) { return edit.before.transform != edit.after; });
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
