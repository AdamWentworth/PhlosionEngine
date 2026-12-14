#include "QtGamePreview.h"

#include "engine/editor/EditorProjectPlugin.h"

#include <QKeyEvent>
#include <QMouseEvent>
#include <QWheelEvent>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <utility>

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
                         std::optional<float> fixedFrameSeconds, const std::filesystem::path& replayScript,
                         InitializeGameScenarioFn prepare)
    : runtime_(runtime), prepare_(prepare), fixedFrameSeconds_(fixedFrameSeconds) {
    if (inputExtension) {
        sdlInput_.emplace(runtime, *inputExtension, replayScript);
    }
}

GameReplayReview GameReplayReview::load(const std::filesystem::path& script, int frames) {
    if (frames < 1 || frames > 10000) {
        throw std::invalid_argument("Choose a replay length from 1 to 10000 frames.");
    }
    SDL_SetMainReady();
    return {std::make_unique<input::SdlInputReplay>(script), frames};
}

bool GamePreview::needsPreparation(std::string_view id) const {
    return !initialized_ || !runtime_.gamePreviewReady() || (prepare_ && preparedScenario_ != id);
}

bool GamePreview::start(const char* id, IRenderBackend& renderer, int width, int height, std::string& error,
                        std::optional<GameReplayReview> review) {
    if (review && (active() || !supportsReplayReview() || !review->input)) {
        error = "Review needs an SDL Game scenario that has stopped.";
        return false;
    }
    if (!review && needsSceneReloadBeforeLivePlay_) {
        error = "Reload the scene before returning to live Game input.";
        return false;
    }
    using Clock = std::chrono::steady_clock;
    const auto elapsedMs = [](Clock::time_point start) {
        return std::chrono::duration<double, std::milli>(Clock::now() - start).count();
    };
    GamePreparationTimings preparation;
#ifdef _WIN32
    const auto shaderBaseline = render::d3d12ShaderPreparationCounts();
#endif
    if (needsPreparation(id ? id : "")) {
        const auto started = Clock::now();
        camera_.setPosition({0.0f, 2.0f, 6.0f});
        camera_.lookAt({0.0f, 0.0f, 0.0f});
        camera_.setAspectRatio(static_cast<float>(width) / static_cast<float>(height));
        const EditorProjectGamePreviewContext context{&renderer, &camera_, width, height};
        initialized_ = prepare_ ? prepare_(&runtime_, id, context, &error)
                                : runtime_.initializeGamePreview(context, &error);
        if (!initialized_) return false;
        if (prepare_) preparedScenario_ = id ? id : "";
        preparation.initializeMs = elapsedMs(started);
    }
    const auto selecting = Clock::now();
    if (!runtime_.selectGamePreview(id, &error)) {
        return false;
    }
    preparation.selectMs = elapsedMs(selecting);
#ifdef _WIN32
    if (std::string_view(renderer.backendId()) == "d3d12") {
        preparation.d3d12Shaders = render::d3d12ShaderPreparationCounts().since(shaderBaseline);
    }
#endif
    lastPreparation_ = preparation;
    if (review) {
        sdlInput_->setReplay(std::move(review->input));
        reviewFrames_ = review->frames;
        needsSceneReloadBeforeLivePlay_ = true;
    }
    simulationSeconds_ = 0.0f;
    accumulator_ = 0.0;
    fixedTicks_ = 0;
    clock_.suspend();
    state_ = State::Playing;
    return true;
}

void GamePreview::stop() {
    if (active()) {
        suspend();
        clearReplayReview();
        runtime_.resetGamePreview();
        runtime_.update(0.0f);
        state_ = State::Stopped;
    }
}

void GamePreview::togglePause() {
    if (active() && !replayReviewComplete()) {
        if (!reviewFrames_) {
            suspend();
        }
        state_ = playing() ? State::Paused : State::Playing;
    }
}

bool GamePreview::canStep() const {
    return state_ == State::Paused && runtime_.gamePreviewReady() &&
        !replayReviewComplete() && !stepReplayFrame_;
}

bool GamePreview::step() {
    if (!canStep()) {
        return false;
    }
    if (reviewFrames_) {
        stepReplayFrame_ = true;
        return true;
    }
    runtime_.fixedUpdateGamePreview(static_cast<float>(fixedDelta));
    ++fixedTicks_;
    simulationSeconds_ += static_cast<float>(fixedDelta);
    return true;
}

void GamePreview::update(const EditorSdlGameInputContext& inputContext) {
    const bool steppingReplay = std::exchange(stepReplayFrame_, false);
    if (reviewFrames_ && !playing() && !steppingReplay) {
        runtime_.update(simulationSeconds_);
        return;
    }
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
    const auto cadence = reviewFrames_ ? std::optional{static_cast<float>(fixedDelta)} : fixedFrameSeconds_;
    const auto delta = clock_.beginFrame(EditorGamePreviewClock::Clock::now(), running, cadence, reset);
    accumulator_ += delta;
    simulationSeconds_ += static_cast<float>(delta);
    for (int ticks = 0; running && accumulator_ + 1.0e-12 >= fixedDelta && ticks < 120; ++ticks) {
        runtime_.fixedUpdateGamePreview(static_cast<float>(fixedDelta));
        ++fixedTicks_;
        accumulator_ = std::max(0.0, accumulator_ - fixedDelta);
        if (runtime_.consumeGamePreviewTimeReset()) {
            accumulator_ = 0.0;
            clock_.restartDuringFrame();
            break;
        }
    }
    runtime_.update(simulationSeconds_);
    if (replayReviewComplete()) {
        state_ = State::Paused;
    }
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
    clearReplayReview();
    needsSceneReloadBeforeLivePlay_ = false;
    initialized_ = !prepare_ && runtime_.gamePreviewReady();
}

void GamePreview::clearReplayReview() {
    if (std::exchange(reviewFrames_, 0)) {
        stepReplayFrame_ = false;
        sdlInput_->setReplay({});
    }
}

double GamePreview::remainder() const {
    if (reviewFrames_ || (fixedFrameSeconds_ && std::abs(static_cast<double>(*fixedFrameSeconds_) - fixedDelta) < 1.0e-9)) {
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
