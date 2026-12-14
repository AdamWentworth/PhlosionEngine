#include "engine/editor/EditorProjectPlugin.h"
#include "engine/editor/EditorSceneTransforms.h"
#include "engine/editor/qt/QtCollisionPreview.h"
#include <limits>
#include "engine/editor/qt/QtSceneGizmo.h"

#include <cmath>
#include <iostream>
#include <numbers>

namespace {

using namespace engine::editor;
using namespace engine::editor::qt;

constexpr qreal kScale = 1.5;
constexpr QSize kPixels(600, 480);
constexpr QPointF kCenter(200, 160);

const EditorProjectLayoutObject kObject{
    .stableId = "fixture",
    .capabilities = EditorProjectLayoutTranslate | EditorProjectLayoutRotate | EditorProjectLayoutScale,
    .translationSnap = {0.5f, 0.0f, 0.0f},
    .fineTranslationSnap = {0.125f, 0.0f, 0.0f},
    .translation = {0.13f, 0.2f, 0.34f},
    .rotationDegrees = {2.0f, 3.0f, 35.0f},
    .scale = {1.5f, 1.0f, 0.5f},
    .viewportPosition = {300.0f, 240.0f},
    .viewportAxisDirections = {1.0f, 0.0f, 0.0f, -1.0f, 0.6f, 0.8f},
    .viewportSourceUnitsPerPixel = {0.01f, 0.02f, 0.04f},
    .viewportVisible = true
};

SceneTransform originalEdit() {
    return {.translation = kObject.translation,
            .rotationDegrees = kObject.rotationDegrees, .scale = kObject.scale};
}

bool near(float value, float expected) {
    return std::abs(value - expected) < 0.0001f;
}

bool testCollisionPreview() {
    CollisionPreview preview;
    // One stroke from the left clip plane to the viewport centre. Reject
    // geometry behind the near plane, invalid input and zero-length edges.
    const float bad = std::numeric_limits<float>::quiet_NaN();
    preview.edges = {{{-2, 0, 0}, {0, 0, 0}}, {{0, 0, -2}, {1, 0, -2}},
                     {{bad, 0, 0}, {1, 0, 0}}, {{0, 0, -1}, {0, 0, 1}}};
    const auto lines = collisionLines(preview, kPixels, kScale);
    if (lines.size() != 2 || !near(lines[1].x1, 0) || !near(lines[1].x2, 300) ||
        !near(lines[1].y1, 240) || !near(lines[1].thickness, 3) || lines[0].r >= lines[1].r) return false;
    glm::vec4 behind(0, 0, -2, -1), inside(.5f, 0, 0, 1);
    return clipCollisionEdge(behind, inside) && near(behind.z, -behind.w) &&
           collisionLines(preview, QSize{}, 1).empty();
}

bool testMove() {
    const auto gizmo = TransformGizmo::project(kObject, TransformTool::Move, kPixels, kScale);
    const auto onX = kCenter + QPointF(39, 0);
    if (!gizmo || gizmo->hit(onX) != TransformHandle::X || gizmo->hit(kCenter) != TransformHandle::Center) {
        return false;
    }
    auto drag = gizmo->beginDrag(TransformHandle::X, onX);
    auto edit = originalEdit();
    gizmo->apply(drag, onX + QPointF(23, 30), true, kObject, edit);
    if (edit.translation != std::array{0.5f, 0.2f, 0.34f} || edit.rotationDegrees != kObject.rotationDegrees
        || edit.scale != kObject.scale) {
        return false;
    }
    auto plane = gizmo->beginDrag(TransformHandle::Center, kCenter);
    edit = originalEdit();
    gizmo->apply(plane, kCenter + QPointF(16, -20), false, kObject, edit);
    return edit.translation[0] == 0.5f && near(edit.translation[1], 0.8f) && edit.translation[2] == 0.34f;
}

bool testPlanarMove() {
    auto object = kObject;
    object.capabilities |= EditorProjectLayoutLockTranslationY;
    const auto gizmo = TransformGizmo::project(object, TransformTool::Move, kPixels, kScale);
    if (!gizmo || gizmo->hit(kCenter + QPointF(0, -40)) || gizmo->hit(kCenter) != TransformHandle::Center) {
        return false;
    }
    auto edit = originalEdit();
    auto drag = gizmo->beginDrag(TransformHandle::Center, kCenter);
    gizmo->apply(drag, kCenter + QPointF(55, 20), false, object, edit);
    return edit.translation[0] == 0.5f && edit.translation[1] == object.translation[1] &&
        near(edit.translation[2], 1.84f);
}

bool testGroupMove() {
    std::array objects{kObject, kObject};
    objects[0].coordinateSystem = objects[1].coordinateSystem = "World";
    objects[0].viewportPosition[0] -= 60;
    objects[1].viewportPosition[0] += 60;
    objects[1].stableId = "second";
    objects[1].capabilities |= EditorProjectLayoutLockTranslationY;
    const auto handle = groupMoveHandle(objects, kPixels, kScale);
    const auto gizmo = TransformGizmo::project(handle, TransformTool::Move, kPixels, kScale);
    if (!gizmo || gizmo->hit(kCenter) != TransformHandle::Center || gizmo->hit(kCenter + QPointF(0, -40)) ||
        TransformGizmo::project(handle, TransformTool::Rotate, kPixels, kScale)) return false;

    const auto onX = kCenter + QPointF(39, 0);
    auto drag = gizmo->beginDrag(TransformHandle::X, onX);
    SceneTransform offset;
    gizmo->apply(drag, onX + QPointF(23, 30), true, handle, offset);
    std::array<SceneTransformEdit, 2> edits{};
    edits[0].before.transform = originalEdit();
    edits[1].before.transform.translation = {-1.87f, 1, 2};
    edits[1].before.transform.suppressed = true;
    for (auto& edit : edits) edit.after = edit.before.transform;
    if (!offsetSelection(edits, offset.translation) || offsetSelection(edits, offset.translation) ||
        !near(edits[0].after.translation[0], .63f) || !near(edits[1].after.translation[0], -1.37f)) return false;
    if (!offsetSelection(edits, {}) || edits[0].after != edits[0].before.transform ||
        edits[1].after != edits[1].before.transform) return false;

    objects[0].viewportVisible = false;
    if (groupMoveHandle(objects, kPixels, kScale).viewportPosition != objects[1].viewportPosition) return false;
    objects[1].coordinateSystem = "Other";
    if (groupMoveHandle(objects, kPixels, kScale).viewportVisible) return false;
    objects[1].coordinateSystem = "World";
    objects[1].translationSnap[0] = 1;
    if (groupMoveHandle(objects, kPixels, kScale).viewportVisible) return false;
    objects[1].translationSnap[0] = .5f;
    objects[1].useGridTranslationEditor = true;
    return !groupMoveHandle(objects, kPixels, kScale).viewportVisible;
}

bool testRotate() {
    const auto gizmo = TransformGizmo::project(kObject, TransformTool::Rotate, kPixels, kScale);
    const auto onRing = [](qreal degrees) {
        const qreal angle = degrees * std::numbers::pi_v<qreal> / 180.0;
        return kCenter + QPointF(66.0 * std::cos(angle), -66.0 * std::sin(angle));
    };
    if (!gizmo || gizmo->hit(onRing(170)) != TransformHandle::Z || gizmo->hit(kCenter)) {
        return false;
    }
    auto drag = gizmo->beginDrag(TransformHandle::Z, onRing(170));
    auto edit = originalEdit();
    gizmo->apply(drag, onRing(190), false, kObject, edit);
    if (!near(edit.rotationDegrees[2], 55.0f)) {
        return false;
    }
    gizmo->apply(drag, onRing(225), true, kObject, edit);
    if (edit.rotationDegrees != std::array{2.0f, 3.0f, 95.0f}
        || edit.translation != kObject.translation || edit.scale != kObject.scale) {
        return false;
    }
    edit = originalEdit();
    gizmo->apply(drag, onRing(170), false, kObject, edit);
    return edit.rotationDegrees == kObject.rotationDegrees;
}

bool testScale() {
    const auto gizmo = TransformGizmo::project(kObject, TransformTool::Scale, kPixels, kScale);
    const auto onX = kCenter + QPointF(52, 0);
    if (!gizmo || gizmo->hit(onX) != TransformHandle::X || gizmo->hit(kCenter) != TransformHandle::Center) {
        return false;
    }
    auto uniform = gizmo->beginDrag(TransformHandle::Center, kCenter);
    auto edit = originalEdit();
    gizmo->apply(uniform, kCenter, true, kObject, edit);
    if (edit.scale != kObject.scale) {
        return false;
    }
    gizmo->apply(uniform, kCenter + QPointF(27, -27), true, kObject, edit);
    if (edit.scale != std::array{2.25f, 1.5f, 0.75f} || edit.translation != kObject.translation
        || edit.rotationDegrees != kObject.rotationDegrees) {
        return false;
    }
    auto axis = gizmo->beginDrag(TransformHandle::X, onX);
    edit = originalEdit();
    gizmo->apply(axis, onX + QPointF(-5000, 30), false, kObject, edit);
    return edit.scale == std::array{0.000001f, 1.0f, 0.5f};
}

} // namespace

int main() {
    if (!testCollisionPreview()) {
        std::cerr << "Collision outlines must use the Scene viewport and clip edges before projection.\n";
        return 1;
    }
    if (!testMove()) {
        std::cerr << "Move handles must respect high-DPI projection and project snapping.\n";
        return 1;
    }
    if (!testPlanarMove()) {
        std::cerr << "Center drag must use the allowed X/Z plane when Y is locked.\n";
        return 1;
    }
    if (!testGroupMove()) {
        std::cerr << "Group moves must preserve spacing, shared axes and the starting transform.\n";
        return 1;
    }
    if (!testRotate()) {
        std::cerr << "Rotation must be continuous across the angle seam and snap on only the dragged axis.\n";
        return 1;
    }
    if (!testScale()) {
        std::cerr << "Scale handles must preserve proportions for uniform drags and keep scale positive.\n";
        return 1;
    }
    auto readOnly = kObject;
    readOnly.capabilities = EditorProjectLayoutTranslate;
    if (TransformGizmo::project(readOnly, TransformTool::Rotate, kPixels, kScale)) {
        std::cerr << "A project object without rotation support must have no rotation handles.\n";
        return 1;
    }
    return 0;
}
