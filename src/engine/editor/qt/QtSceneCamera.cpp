#include "QtSceneCamera.h"

#include <glm/gtc/type_ptr.hpp>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <limits>

namespace engine::editor::qt {
namespace {

bool finite(const glm::vec3& value) {
    return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
}

bool validView(const glm::vec3& position, const glm::vec3& target) {
    const auto distance = glm::distance(position, target);
    return finite(position) && finite(target) && std::isfinite(distance) && distance > 1.0e-4f;
}

} // namespace

std::optional<SceneCameraGesture> sceneCameraGesture(SceneCameraButton button, bool alt,
                                                      bool planView, bool assetPreview) {
    using Button = SceneCameraButton;
    using Gesture = SceneCameraGesture;
    if (button == Button::Middle) return Gesture::Pan;
    if (button == Button::Left && alt) return planView ? Gesture::Pan : Gesture::Orbit;
    if (button != Button::Right) return std::nullopt;
    if (alt) return Gesture::Dolly;
    if (planView) return Gesture::Pan;
    if (assetPreview) return Gesture::Orbit;
    return Gesture::Look;
}

nlohmann::json sceneCameraJson(const EditorSceneCameraPose& pose) {
    return {{"position", pose.position}, {"target", pose.target}};
}

std::optional<EditorSceneCameraPose> readSceneCameraJson(std::string_view document) {
    if (document.size() > maxSceneCameraJsonBytes) {
        return std::nullopt;
    }
    const auto json = nlohmann::json::parse(document, nullptr, false);
    if (!json.is_object() || json.size() != 2) {
        return std::nullopt;
    }
    const auto point = [&](const char* name, std::array<float, 3>& result) {
        const auto values = json.find(name);
        if (values == json.end() || !values->is_array() || values->size() != result.size()) {
            return false;
        }
        for (std::size_t axis = 0; axis < result.size(); ++axis) {
            const auto& coordinate = (*values)[axis];
            if (!coordinate.is_number() || std::abs(coordinate.get<double>()) > std::numeric_limits<float>::max()) {
                return false;
            }
            result[axis] = coordinate.get<float>();
        }
        return true;
    };
    EditorSceneCameraPose pose;
    if (!point("position", pose.position) || !point("target", pose.target) ||
        !validView(glm::make_vec3(pose.position.data()), glm::make_vec3(pose.target.data()))) {
        return std::nullopt;
    }
    return pose;
}

EditorSceneCameraPose assetPreviewHome(EditorSceneCameraPose lens, float boundsRadius, float boundsCenterY,
                                      float aspect, const AssetPreviewFraming& framing) {
    const float radius = std::isfinite(boundsRadius) ? std::max(boundsRadius, 0.1f) : 1.0f;
    const float centerY = std::isfinite(boundsCenterY) ? boundsCenterY : 0.0f;
    const float fit = std::isfinite(aspect) && aspect > 0.0f ? std::min(aspect, 1.0f) : 1.0f;
    const float yaw = glm::radians(framing.yawDegrees.value_or(framing.back ? 180.0f : 0.0f));
    const float elevation = glm::radians(framing.elevationDegrees);
    const float maximum = lens.farPlane * 0.85f;
    const float minimum = std::min(std::max(lens.nearPlane * 2.0f, radius * 0.06f), maximum);
    const float distance = std::clamp(3.5f * radius / fit - framing.zoom * std::max(0.08f, radius * 0.34f),
                                      minimum, maximum);
    const glm::vec3 target(0, centerY + framing.targetOffsetY * radius, 0);
    const glm::vec3 offset(distance * std::sin(yaw) * std::cos(elevation), distance * std::sin(elevation),
                           distance * std::cos(yaw) * std::cos(elevation));
    const auto position = target + offset;
    lens.target = {target.x, target.y, target.z};
    lens.position = {position.x, position.y, position.z};
    lens.verticalFovDegrees = framing.verticalFovDegrees.value_or(lens.verticalFovDegrees);
    return lens;
}

bool SceneCamera::setHome(const EditorSceneCameraPose& pose) {
    const auto position = glm::make_vec3(pose.position.data());
    const auto target = glm::make_vec3(pose.target.data());
    const bool valid = validView(position, target)
        && pose.verticalFovDegrees > 0.0f && pose.verticalFovDegrees < 179.0f
        && std::isfinite(pose.farPlane) && pose.nearPlane > 0.0f && pose.farPlane > pose.nearPlane;
    home_ = valid ? pose : EditorSceneCameraPose{};
    reset();
    return valid;
}

void SceneCamera::reset() {
    camera_ = Camera3D(home_.verticalFovDegrees, aspect_, home_.nearPlane, home_.farPlane);
    restoreView(home_);
}

bool SceneCamera::restoreView(const EditorSceneCameraPose& pose) {
    const auto position = glm::make_vec3(pose.position.data());
    const auto target = glm::make_vec3(pose.target.data());
    if (!validView(position, target)) {
        return false;
    }
    camera_.setPosition(position);
    camera_.lookAt(target);
    const auto offset = position - target;
    if (glm::length(glm::vec2(offset.x, offset.z)) <= 1.0e-5f) {
        camera_.orbit(0.0f, 0.0f);
    }
    return true;
}

EditorSceneCameraPose SceneCamera::viewPose() const {
    auto pose = home_;
    const auto position = camera_.getPosition();
    const auto target = camera_.getTarget();
    pose.position = {position.x, position.y, position.z};
    pose.target = {target.x, target.y, target.z};
    return pose;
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

void SceneCamera::look(float dx, float dy) {
    constexpr float radiansPerPixel = 0.005f;
    constexpr float maximumPitch = glm::radians(89.0f);
    const auto eye = camera_.getPosition();
    const auto direction = camera_.getDirection();
    const float distance = glm::distance(eye, camera_.getTarget());
    const float yaw = std::atan2(direction.x, -direction.z) + dx * radiansPerPixel;
    const float pitch = std::clamp(std::asin(std::clamp(direction.y, -1.0f, 1.0f)) - dy * radiansPerPixel,
                                   -maximumPitch, maximumPitch);
    const float horizontal = std::cos(pitch);
    const glm::vec3 forward(std::sin(yaw) * horizontal, std::sin(pitch), -std::cos(yaw) * horizontal);
    camera_.lookAt(eye + forward * distance);
}

void SceneCamera::fly(glm::vec3 input, float metres) {
    constexpr glm::vec3 worldUp(0, 1, 0);
    const auto forward = camera_.getDirection();
    const auto right = glm::normalize(glm::cross(forward, worldUp));
    const auto direction = right * input.x + worldUp * input.y + forward * input.z;
    camera_.move(direction * (metres / std::max(1.0f, glm::length(direction))));
}

void SceneCamera::pan(float dx, float dy, float viewportHeight, bool groundPlane) {
    const auto distance = glm::distance(camera_.getPosition(), camera_.getTarget());
    const auto projection = camera_.getProjectionMatrix();
    const float unitsPerPixel = 2.0f * distance / (projection[1][1] * std::max(1.0f, viewportHeight));
    if (groundPlane) camera_.panPlanar(dx, dy, unitsPerPixel);
    else camera_.panViewPlane(dx, dy, unitsPerPixel);
}

void SceneCamera::zoom(float steps) {
    const auto distance = glm::distance(camera_.getPosition(), camera_.getTarget());
    const float minimum = std::min(home_.nearPlane * 2.0f, home_.farPlane * 0.85f);
    const float maximum = home_.farPlane * 0.85f;
    const float factor = std::exp(std::clamp(-steps * 0.16f, -8.0f, 8.0f));
    const float next = std::clamp(distance * factor, minimum, maximum);
    camera_.zoom(distance - next, minimum, maximum);
}

glm::mat4 SceneCamera::cutawayProjection(const EditorSceneWorldBounds& bounds) const {
    const auto low = glm::make_vec3(bounds.minimum.data());
    const auto high = glm::make_vec3(bounds.maximum.data());
    if (!finite(low) || !finite(high) || glm::any(glm::greaterThan(low, high)))
        return camera_.getProjectionMatrix();

    // Move only the near plane. Leave a small margin before the closest
    // corner so the selected surface stays visible when orbiting.
    const auto forward = camera_.getDirection();
    const auto closest = glm::mix(high, low, glm::greaterThan(forward, glm::vec3(0)));
    const float depth = glm::dot(closest - camera_.getPosition(), forward) - home_.nearPlane;
    if (!(depth > home_.nearPlane && depth < home_.farPlane - home_.nearPlane))
        return camera_.getProjectionMatrix();
    return glm::perspective(glm::radians(home_.verticalFovDegrees), aspect_, depth, home_.farPlane);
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
