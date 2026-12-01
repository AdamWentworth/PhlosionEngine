#pragma once

#include "engine/editor/EditorSceneView.h"
#include "engine/render/Camera3D.h"

namespace engine::editor::qt {

class SceneCamera {
public:
    bool setHome(const EditorSceneCameraPose& pose);
    void reset();
    void setAspectRatio(float aspect);
    void orbit(float dx, float dy);
    void pan(float dx, float dy, float viewportHeight);
    void zoom(float steps);
    bool frame(const EditorSceneWorldBounds& bounds);

    const Camera3D& view() const { return camera_; }

private:
    EditorSceneCameraPose home_;
    float aspect_ = 1.0f;
    Camera3D camera_{home_.verticalFovDegrees, aspect_, home_.nearPlane, home_.farPlane};
};

} // namespace engine::editor::qt
