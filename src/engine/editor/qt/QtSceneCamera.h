#pragma once

#include "engine/editor/EditorSceneView.h"
#include "engine/render/Camera3D.h"

#include <nlohmann/json_fwd.hpp>

#include <optional>
#include <string_view>

namespace engine::editor::qt {

struct AssetPreviewFraming {
    bool back = false;
    std::optional<float> yawDegrees;
    float elevationDegrees = 0;
    float zoom = 0;
    float targetOffsetY = 0;
    std::optional<float> verticalFovDegrees;
};

EditorSceneCameraPose assetPreviewHome(EditorSceneCameraPose lens, float boundsRadius, float boundsCenterY,
                                      float aspect, const AssetPreviewFraming& framing);

constexpr std::size_t maxSceneCameraJsonBytes = 4096;
nlohmann::json sceneCameraJson(const EditorSceneCameraPose& pose);
std::optional<EditorSceneCameraPose> readSceneCameraJson(std::string_view document);

enum class SceneCameraButton { Left, Middle, Right, Other };
enum class SceneCameraGesture { Look, Orbit, Pan, Dolly };

std::optional<SceneCameraGesture> sceneCameraGesture(SceneCameraButton button, bool alt,
                                                      bool planView, bool assetPreview);

class SceneCamera {
public:
    bool setHome(const EditorSceneCameraPose& pose);
    bool restoreView(const EditorSceneCameraPose& pose);
    EditorSceneCameraPose viewPose() const;
    void reset();
    void setAspectRatio(float aspect);
    void orbit(float dx, float dy);
    void pan(float dx, float dy, float viewportHeight, bool groundPlane = false);
    void look(float dx, float dy);
    void fly(glm::vec3 input, float metres);
    void zoom(float steps);
    bool frame(const EditorSceneWorldBounds& bounds);
    glm::mat4 cutawayProjection(const EditorSceneWorldBounds& bounds) const;

    const Camera3D& view() const { return camera_; }
    const EditorSceneCameraPose& home() const { return home_; }

private:
    EditorSceneCameraPose home_;
    float aspect_ = 1.0f;
    Camera3D camera_{home_.verticalFovDegrees, aspect_, home_.nearPlane, home_.farPlane};
};

} // namespace engine::editor::qt
