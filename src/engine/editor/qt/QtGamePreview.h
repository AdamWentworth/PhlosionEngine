#pragma once

#include "engine/editor/EditorGamePreviewClock.h"
#include "engine/input/InputEvent.h"
#include "engine/render/Camera3D.h"

#include <optional>
#include <set>
#include <string>

class IRenderBackend;
class QKeyEvent;
class QMouseEvent;
class QWheelEvent;

namespace engine::editor {

class IEditorProjectRuntime;

namespace qt {

class GamePreview {
public:
    explicit GamePreview(IEditorProjectRuntime& runtime, std::optional<float> fixedFrameSeconds = {})
        : runtime_(runtime), fixedFrameSeconds_(fixedFrameSeconds) {}

    bool start(const char* id, IRenderBackend& renderer, int width, int height, std::string& error);
    void stop();
    void togglePause();
    bool step();
    void update();
    void presented();
    void suspend();
    void rendererReleased();
    void sceneChanged();

    bool key(const QKeyEvent& event, bool pressed);
    void pointer(const QMouseEvent& event, InputEvent::Type type, double scale);
    void wheel(const QWheelEvent& event);
    void releaseInput();

    bool active() const { return state_ != State::Stopped; }
    bool playing() const { return state_ == State::Playing; }
    bool canStep() const;
    double remainder() const;
    Camera3D& camera() { return camera_; }

private:
    enum class State { Stopped, Playing, Paused };

    IEditorProjectRuntime& runtime_;
    const std::optional<float> fixedFrameSeconds_;
    EditorGamePreviewClock clock_;
    Camera3D camera_{45.0f, 1.0f, 0.1f, 1'000.0f};
    State state_ = State::Stopped;
    bool initialized_ = false;
    float simulationSeconds_ = 0.0f;
    double accumulator_ = 0.0;
    std::set<InputEvent::Key> heldKeys_;
    std::set<InputEvent::MouseButton> heldButtons_;
    int pointerX_ = 0;
    int pointerY_ = 0;
};

} // namespace qt
} // namespace engine::editor
