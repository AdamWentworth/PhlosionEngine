#include "QtGamePreview.h"

#include "engine/editor/EditorProjectPlugin.h"

#include <QKeyEvent>
#include <QMouseEvent>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>

namespace engine::editor::qt {
namespace {

constexpr double fixedDelta = 1.0 / 60.0;

InputEvent::Key gameKey(const QKeyEvent& event) {
    using Key = InputEvent::Key;
    const auto key = event.key();
    if (key >= Qt::Key_0 && key <= Qt::Key_9) {
        return static_cast<Key>(static_cast<int>(Key::Num0) + key - Qt::Key_0);
    }
    if (key >= Qt::Key_A && key <= Qt::Key_Z) {
        return static_cast<Key>(static_cast<int>(Key::A) + key - Qt::Key_A);
    }
    if (key >= Qt::Key_F1 && key <= Qt::Key_F12) {
        return static_cast<Key>(static_cast<int>(Key::F1) + key - Qt::Key_F1);
    }
    switch (key) {
    case Qt::Key_Escape: return Key::Escape;
    case Qt::Key_Return:
    case Qt::Key_Enter: return Key::Enter;
    case Qt::Key_Space: return Key::Space;
    case Qt::Key_Tab:
    case Qt::Key_Backtab: return Key::Tab;
    case Qt::Key_Backspace: return Key::Backspace;
    case Qt::Key_Left: return Key::Left;
    case Qt::Key_Right: return Key::Right;
    case Qt::Key_Up: return Key::Up;
    case Qt::Key_Down: return Key::Down;
    default: return Key::Unknown;
    }
}

InputEvent::MouseButton gameButton(Qt::MouseButton button) {
    using Button = InputEvent::MouseButton;
    switch (button) {
    case Qt::LeftButton: return Button::Left;
    case Qt::RightButton: return Button::Right;
    case Qt::MiddleButton: return Button::Middle;
    case Qt::BackButton: return Button::X1;
    case Qt::ForwardButton: return Button::X2;
    default: return Button::Unknown;
    }
}

} // namespace

GamePreview::GamePreview(IEditorProjectRuntime& runtime, const EditorSdlGameInputExtension* inputExtension,
                         std::optional<float> fixedFrameSeconds, const std::filesystem::path& replayScript)
    : runtime_(runtime), fixedFrameSeconds_(fixedFrameSeconds) {
    if (inputExtension) {
        sdlInput_.emplace(runtime, *inputExtension, replayScript);
    }
}

bool GamePreview::start(const char* id, IRenderBackend& renderer, int width, int height, std::string& error) {
    if (!initialized_) {
        camera_.setPosition({0.0f, 2.0f, 6.0f});
        camera_.lookAt({0.0f, 0.0f, 0.0f});
        camera_.setAspectRatio(static_cast<float>(width) / static_cast<float>(height));
        const EditorProjectGamePreviewContext context{&renderer, &camera_, width, height};
        initialized_ = runtime_.initializeGamePreview(context, &error);
        if (!initialized_) {
            return false;
        }
    }
    if (!runtime_.selectGamePreview(id, &error)) {
        return false;
    }
    simulationSeconds_ = 0.0f;
    accumulator_ = 0.0;
    clock_.suspend();
    state_ = State::Playing;
    return true;
}

void GamePreview::stop() {
    if (active()) {
        suspend();
        if (sdlInput_ && sdlInput_->replaying()) {
            sdlInput_->suspend();
        }
        runtime_.resetGamePreview();
        runtime_.update(0.0f);
        state_ = State::Stopped;
    }
}

void GamePreview::togglePause() {
    if (active()) {
        suspend();
        state_ = playing() ? State::Paused : State::Playing;
    }
}

bool GamePreview::canStep() const {
    return state_ == State::Paused && runtime_.gamePreviewReady();
}

bool GamePreview::step() {
    if (!canStep()) {
        return false;
    }
    runtime_.fixedUpdateGamePreview(static_cast<float>(fixedDelta));
    simulationSeconds_ += static_cast<float>(fixedDelta);
    return true;
}

void GamePreview::update(const EditorSdlGameInputContext& inputContext) {
    bool playRequested = playing();
    if (sdlInput_ && runtime_.gamePreviewReady()) {
        const auto context = sdlInput_->frame(inputContext);
        if (context.synthetic) {
            playRequested = context.playing && !context.paused;
        }
    }
    const auto reset = runtime_.consumeGamePreviewTimeReset();
    if (reset) {
        accumulator_ = 0.0;
    }
    const bool running = playRequested && runtime_.gamePreviewReady();
    const auto delta = clock_.beginFrame(EditorGamePreviewClock::Clock::now(), running, fixedFrameSeconds_, reset);
    accumulator_ += delta;
    simulationSeconds_ += static_cast<float>(delta);
    for (int ticks = 0; running && accumulator_ + 1.0e-12 >= fixedDelta && ticks < 120; ++ticks) {
        runtime_.fixedUpdateGamePreview(static_cast<float>(fixedDelta));
        accumulator_ = std::max(0.0, accumulator_ - fixedDelta);
        if (runtime_.consumeGamePreviewTimeReset()) {
            accumulator_ = 0.0;
            clock_.restartDuringFrame();
            break;
        }
    }
    runtime_.update(simulationSeconds_);
}

void GamePreview::presented() {
    clock_.presented(EditorGamePreviewClock::Clock::now());
}

void GamePreview::suspend() {
    clock_.suspend();
    accumulator_ = 0.0;
    releaseInput();
}

void GamePreview::rendererReleased() {
    stop();
    initialized_ = false;
}

void GamePreview::sceneChanged() {
    if (sdlInput_) {
        state_ = State::Stopped;
    }
    suspend();
    state_ = State::Stopped;
    initialized_ = runtime_.gamePreviewReady();
}

double GamePreview::remainder() const {
    if (fixedFrameSeconds_ && std::abs(static_cast<double>(*fixedFrameSeconds_) - fixedDelta) < 1.0e-9) {
        return 0.0;
    }
    return std::clamp(accumulator_, 0.0, fixedDelta);
}

bool GamePreview::key(const QKeyEvent& event, bool pressed) {
    if (sdlInput_) {
        return active() && sdlInput_->key(event, pressed);
    }
    const auto key = gameKey(event);
    if (!playing() || key == InputEvent::Key::Unknown) {
        return false;
    }
    if (pressed) {
        const auto fresh = heldKeys_.insert(key).second;
        runtime_.handleGamePreviewInput(InputEvent::KeyDownEvent(key, event.isAutoRepeat() || !fresh));
    } else if (!event.isAutoRepeat() && heldKeys_.erase(key)) {
        runtime_.handleGamePreviewInput(InputEvent::KeyUpEvent(key));
    }
    return true;
}

void GamePreview::pointer(const QMouseEvent& event, InputEvent::Type type, double scale) {
    if (sdlInput_) {
        if (active()) {
            sdlInput_->pointer(event, scale);
        }
        return;
    }
    if (!playing()) {
        return;
    }
    pointerX_ = qRound(event.position().x() * scale);
    pointerY_ = qRound(event.position().y() * scale);
    if (type == InputEvent::Type::MouseMove) {
        runtime_.handleGamePreviewInput(InputEvent::MouseMoveEvent(pointerX_, pointerY_));
        return;
    }
    const auto button = gameButton(event.button());
    if (button == InputEvent::MouseButton::Unknown) {
        return;
    }
    if (type == InputEvent::Type::MouseDown) {
        heldButtons_.insert(button);
        runtime_.handleGamePreviewInput(InputEvent::MouseDownEvent(pointerX_, pointerY_, button));
    } else if (heldButtons_.erase(button)) {
        runtime_.handleGamePreviewInput(InputEvent::MouseUpEvent(pointerX_, pointerY_, button));
    }
}

void GamePreview::wheel(const QWheelEvent& event, double scale) {
    if (sdlInput_) {
        if (active()) {
            sdlInput_->wheel(event, scale);
        }
        return;
    }
    const auto delta = event.angleDelta() / 120;
    if (playing() && !delta.isNull()) {
        runtime_.handleGamePreviewInput(InputEvent::MouseWheelEvent(delta.x(), delta.y()));
    }
}

void GamePreview::releaseInput() {
    if (sdlInput_) {
        if (active() && !sdlInput_->replaying()) {
            sdlInput_->suspend();
        }
        return;
    }
    for (const auto key : heldKeys_) {
        runtime_.handleGamePreviewInput(InputEvent::KeyUpEvent(key));
    }
    heldKeys_.clear();
    for (const auto button : heldButtons_) {
        runtime_.handleGamePreviewInput(InputEvent::MouseUpEvent(pointerX_, pointerY_, button));
    }
    heldButtons_.clear();
}

} // namespace engine::editor::qt
