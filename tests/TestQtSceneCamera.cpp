#include "engine/editor/qt/QtSceneCamera.h"

#include <nlohmann/json.hpp>

#include <cmath>
#include <iostream>
#include <limits>

namespace {

using engine::editor::EditorSceneCameraPose;
using engine::editor::EditorSceneWorldBounds;
using engine::editor::qt::SceneCamera;

bool near(const glm::vec3& actual, const glm::vec3& expected) {
    return glm::distance(actual, expected) < 1.0e-5f;
}

bool framed(const SceneCamera& camera, const EditorSceneWorldBounds& bounds) {
    const auto matrix = camera.view().getProjectionMatrix() * camera.view().getViewMatrix();
    for (unsigned corner = 0; corner < 8; ++corner) {
        glm::vec4 world(1.0f);
        for (int axis = 0; axis < 3; ++axis) {
            world[axis] = corner & (1u << axis) ? bounds.maximum[axis] : bounds.minimum[axis];
        }
        const auto clip = matrix * world;
        if (clip.w <= 0.0f || std::abs(clip.x) > 0.95f * clip.w || std::abs(clip.y) > 0.95f * clip.w
            || std::abs(clip.z) > clip.w) {
            return false;
        }
    }
    return true;
}

bool testNavigate() {
    SceneCamera camera;
    const EditorSceneCameraPose home{.position = {0.0f, 0.0f, 6.0f}, .verticalFovDegrees = 35.0f, .farPlane = 100.0f};
    if (!camera.setHome(home)) {
        return false;
    }
    camera.setAspectRatio(1.75f);
    const auto originalProjection = camera.view().getProjectionMatrix();
    camera.orbit(25.0f, 18.0f);
    const auto offset = camera.view().getPosition() - camera.view().getTarget();
    if (near(offset, {0.0f, 0.0f, 6.0f}) || !near(camera.view().getTarget(), {})
        || std::abs(glm::length(offset) - 6.0f) > 1.0e-5f) {
        return false;
    }
    camera.pan(18.0f, 12.0f, 480.0f);
    const auto target = camera.view().getTarget();
    if (near(target, {}) || !near(camera.view().getPosition() - target, offset)) {
        return false;
    }
    camera.zoom(3.0f);
    if (!near(camera.view().getTarget(), target) || glm::distance(camera.view().getPosition(), target) >= 6.0f) {
        return false;
    }
    camera.reset();
    return near(camera.view().getPosition(), {0.0f, 0.0f, 6.0f}) && near(camera.view().getTarget(), {})
        && camera.view().getProjectionMatrix() == originalProjection;
}

bool testFrame() {
    SceneCamera camera;
    if (!camera.setHome(EditorSceneCameraPose{})) {
        return false;
    }
    const EditorSceneWorldBounds bounds{{18.0f, -4.0f, -13.0f}, {21.0f, -3.0f, -11.0f}};
    camera.setAspectRatio(0.55f);
    camera.orbit(33.0f, -22.0f);
    const auto direction = camera.view().getDirection();
    if (!camera.frame(bounds) || !near(camera.view().getTarget(), {19.5f, -3.5f, -12.0f})
        || !near(camera.view().getDirection(), direction) || !framed(camera, bounds)) {
        return false;
    }
    camera.setAspectRatio(2.2f);
    const auto position = camera.view().getPosition();
    if (!camera.frame(bounds) || !framed(camera, bounds) || near(position, camera.view().getPosition())) {
        return false;
    }
    const auto saved = camera.view().getPosition();
    const auto nan = std::numeric_limits<float>::quiet_NaN();
    return !camera.frame({{3.0f, 0.0f, 0.0f}, {1.0f, 1.0f, 1.0f}})
        && !camera.frame({{nan, 0.0f, 0.0f}, {1.0f, 1.0f, 1.0f}})
        && !camera.frame({{-5'000.0f, -5'000.0f, -5'000.0f}, {5'000.0f, 5'000.0f, 5'000.0f}})
        && near(saved, camera.view().getPosition());
}

bool testRememberedView() {
    SceneCamera camera;
    const EditorSceneCameraPose home{.position = {0, 0, 8}, .verticalFovDegrees = 35};
    if (!camera.setHome(home)) {
        return false;
    }
    camera.setAspectRatio(1.6f);
    const auto projection = camera.view().getProjectionMatrix();
    const EditorSceneCameraPose saved{.position = {4, 8, 12}, .target = {1, 2, 3}, .verticalFovDegrees = 75};
    if (!camera.restoreView(saved) || camera.viewPose().position != saved.position ||
        camera.viewPose().target != saved.target || camera.view().getProjectionMatrix() != projection) {
        return false;
    }
    auto invalid = saved;
    invalid.position = invalid.target;
    if (camera.restoreView(invalid) || camera.viewPose().position != saved.position) {
        return false;
    }
    camera.reset();
    return camera.viewPose().position == home.position && camera.viewPose().target == home.target;
}

bool testCameraJson() {
    using engine::editor::qt::readSceneCameraJson;
    using engine::editor::qt::sceneCameraJson;
    SceneCamera camera;
    camera.orbit(42, -22);
    camera.pan(5, 14, 720);
    const auto before = camera.viewPose();
    const auto parsed = readSceneCameraJson(sceneCameraJson(before).dump());
    SceneCamera restored;
    return parsed && restored.restoreView(*parsed) && restored.viewPose().position == before.position &&
        restored.viewPose().target == before.target &&
        !readSceneCameraJson(R"({"position":[0,0,0],"target":[0,0,0]})") &&
        !readSceneCameraJson(R"({"position":[0,0],"target":[0,0,0]})") &&
        !readSceneCameraJson(R"({"position":[0,0,1],"target":[0,0,"0"]})") &&
        !readSceneCameraJson(R"({"position":[0,0,1e90],"target":[0,0,0]})") &&
        !readSceneCameraJson(R"({"position":[0,0,1],"target":[0,0,0],"extra":42})");
}

bool testAssetFraming() {
    using engine::editor::qt::assetPreviewHome;
    const EditorSceneCameraPose lens{.verticalFovDegrees = 37, .farPlane = 100};
    SceneCamera preview;
    preview.setAspectRatio(1.25f);
    if (!preview.setHome(assetPreviewHome(lens, 2.0f, 3.0f, 1.25f, {})) ||
        !near(preview.view().getPosition(), {0, 3, 7}) || preview.home().verticalFovDegrees != 37) {
        return false;
    }
    if (!preview.setHome(assetPreviewHome(lens, 2.0f, 3.0f, 0.5f, {.back = true})) ||
        !near(preview.view().getPosition(), {0, 3, -14})) {
        return false;
    }
    const auto close = assetPreviewHome(lens, 2.0f, 3.0f, 1.25f, {
        .back = true, .yawDegrees = 90.0f, .elevationDegrees = 30, .zoom = 5, .targetOffsetY = -0.5f,
        .verticalFovDegrees = 30.0f
    });
    if (!preview.setHome(close) || !near(preview.view().getTarget(), {0, 2, 0}) ||
        !near(preview.view().getPosition(), {3.6f * std::sqrt(0.75f), 3.8f, 0}) || preview.home().verticalFovDegrees != 30.0f) {
        return false;
    }
    preview.orbit(25, -15);
    preview.pan(10, 20, 400);
    preview.zoom(3);
    preview.reset();
    return near(preview.view().getTarget(), {0, 2, 0}) &&
        near(preview.view().getPosition(), {3.6f * std::sqrt(0.75f), 3.8f, 0});
}

} // namespace

int main() {
    if (!testNavigate()) {
        std::cerr << "Orbit, pan, zoom, and reset must preserve their camera targets and aspect.\n";
        return 1;
    }
    if (!testFrame()) {
        std::cerr << "Frame must fit valid bounds in portrait and landscape while preserving view direction.\n";
        return 1;
    }
    if (!testRememberedView()) {
        std::cerr << "A remembered Scene camera must preserve the authored lens and reset pose.\n";
        return 1;
    }
    if (!testCameraJson()) {
        std::cerr << "A pasted camera must restore the exact pose and reject invalid coordinates.\n";
        return 1;
    }
    if (!testAssetFraming()) {
        std::cerr << "Asset framing must honor the requested orientation, zoom, target, and lens.\n";
        return 1;
    }
    return 0;
}
