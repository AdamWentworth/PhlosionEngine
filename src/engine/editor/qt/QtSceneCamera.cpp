#include "QtSceneCamera.h"

#include <glm/gtc/type_ptr.hpp>

#include <algorithm>
#include <cmath>

namespace engine::editor::qt {
namespace {

bool finite(const glm::vec3& value) {
    return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
}

} // namespace

bool SceneCamera::setHome(const EditorSceneCameraPose& pose) {
    const auto position = glm::make_vec3(pose.position.data());
    const auto target = glm::make_vec3(pose.target.data());
    const auto distance = glm::distance(position, target);
    const bool valid = finite(position) && finite(target) && std::isfinite(distance) && distance > 1.0e-4f
        && pose.verticalFovDegrees > 0.0f && pose.verticalFovDegrees < 179.0f
        && std::isfinite(pose.farPlane) && pose.nearPlane > 0.0f && pose.farPlane > pose.nearPlane;
    home_ = valid ? pose : EditorSceneCameraPose{};
    reset();
    return valid;
}

void SceneCamera::reset() {
    camera_ = Camera3D(home_.verticalFovDegrees, aspect_, home_.nearPlane, home_.farPlane);
    camera_.setPosition(glm::make_vec3(home_.position.data()));
    camera_.lookAt(glm::make_vec3(home_.target.data()));
    const auto offset = camera_.getPosition() - camera_.getTarget();
    if (glm::length(glm::vec2(offset.x, offset.z)) <= 1.0e-5f) {
        camera_.orbit(0.0f, 0.0f);
    }
}

void SceneCamera::setAspectRatio(float aspect) {
    if (std::isfinite(aspect) && aspect > 0.0f) {
        aspect_ = aspect;
        camera_.setAspectRatio(aspect);
    }
}

void SceneCamera::orbit(float dx, float dy) {
    constexpr float radiansPerPixel = 0.007f;
    camera_.orbit(-dx * radiansPerPixel, dy * radiansPerPixel);
}

void SceneCamera::pan(float dx, float dy, float viewportHeight) {
    const auto distance = glm::distance(camera_.getPosition(), camera_.getTarget());
    const auto projection = camera_.getProjectionMatrix();
    const float unitsPerPixel = 2.0f * distance / (projection[1][1] * std::max(1.0f, viewportHeight));
    camera_.panViewPlane(dx, dy, unitsPerPixel);
}

void SceneCamera::zoom(float steps) {
    const auto distance = glm::distance(camera_.getPosition(), camera_.getTarget());
    const float minimum = std::min(home_.nearPlane * 2.0f, home_.farPlane * 0.85f);
    const float maximum = home_.farPlane * 0.85f;
    const float factor = std::exp(std::clamp(-steps * 0.16f, -8.0f, 8.0f));
    const float next = std::clamp(distance * factor, minimum, maximum);
    camera_.zoom(distance - next, minimum, maximum);
}

bool SceneCamera::frame(const EditorSceneWorldBounds& bounds) {
    const auto minimum = glm::make_vec3(bounds.minimum.data());
    const auto maximum = glm::make_vec3(bounds.maximum.data());
    if (!finite(minimum) || !finite(maximum) || glm::any(glm::greaterThan(minimum, maximum))) {
        return false;
    }

    const auto center = (glm::dvec3(minimum) + glm::dvec3(maximum)) * 0.5;
    const double radius = std::max(0.06, glm::distance(glm::dvec3(minimum), glm::dvec3(maximum)) * 0.5);
    const auto projection = camera_.getProjectionMatrix();
    const double inverseTan = std::max(projection[0][0], projection[1][1]);
    const double distance = std::max(radius + home_.nearPlane * 1.1,
                                     1.15 * radius * std::hypot(1.0, inverseTan));
    if (distance + radius >= home_.farPlane) {
        return false;
    }

    const auto position = glm::vec3(center - glm::dvec3(camera_.getDirection()) * distance);
    const auto target = glm::vec3(center);
    if (!finite(position) || glm::distance(position, target) <= 1.0e-4f) {
        return false;
    }
    camera_.setPosition(position);
    camera_.lookAt(target);
    return true;
}

} // namespace engine::editor::qt
