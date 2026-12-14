#pragma once

#include "engine/render/ShaderPreparationCounts.h"

#include "engine/editor/EditorGameScenario.h"
#include "engine/editor/EditorGamePreviewClock.h"
#include "QtSdlGameInput.h"
#include "engine/input/InputEvent.h"
#include "engine/render/Camera3D.h"

#include <optional>
#include <cstdint>
#include <set>
#include <string_view>
#include <string>

class IRenderBackend;
class QKeyEvent;
class QMouseEvent;
class QWheelEvent;

namespace engine::editor {

class IEditorProjectRuntime;

namespace qt {

struct GameReplayReview {
    static GameReplayReview load(const std::filesystem::path& script, int frames);

    std::unique_ptr<input::SdlInputReplay> input;
    int frames = 0;
};

struct GamePreparationTimings {
    std::optional<double> initializeMs;
    double selectMs = 0.0;
    std::optional<render::D3D12ShaderPreparationCounts> d3d12Shaders;
};

class GamePreview {
public:
    GamePreview(IEditorProjectRuntime& runtime, const EditorSdlGameInputExtension* inputExtension,
                std::optional<float> fixedFrameSeconds, const std::filesystem::path& replayScript,
                InitializeGameScenarioFn prepare = nullptr);

    bool start(const char* id, IRenderBackend& renderer, int width, int height, std::string& error,
               std::optional<GameReplayReview> review = std::nullopt);
    void stop();
    void togglePause();
    bool step();
    void update(const EditorSdlGameInputContext& inputContext);
    void presented();
    void suspend();
    void rendererReleased();
    void sceneChanged();

    bool key(const QKeyEvent& event, bool pressed);
    void pointer(const QMouseEvent& event, InputEvent::Type type, double scale);
    void wheel(const QWheelEvent& event, double scale);
    void releaseInput();

    bool needsPreparation(std::string_view id) const;
    bool active() const { return state_ != State::Stopped; }
    bool playing() const { return state_ == State::Playing; }
    bool usesSdlInput() const { return sdlInput_.has_value(); }
    bool supportsReplayReview() const { return sdlInput_ && (!sdlInput_->replaying() || reviewFrames_ > 0); }
    bool needsSceneReloadBeforeLivePlay() const { return needsSceneReloadBeforeLivePlay_; }
    int replayReviewFrames() const { return reviewFrames_; }
    int replayReviewFrame() const { return reviewFrames_ ? sdlInput_->replayFrame() : 0; }
    bool replayReviewComplete() const { return reviewFrames_ && replayReviewFrame() >= reviewFrames_; }
    bool canStep() const;
    double remainder() const;
    std::uint64_t fixedTicks() const { return fixedTicks_; }
    Camera3D& camera() { return camera_; }
    const GamePreparationTimings& lastPreparation() const { return lastPreparation_; }

private:
    enum class State { Stopped, Playing, Paused };

    void clearReplayReview();

    IEditorProjectRuntime& runtime_;
    InitializeGameScenarioFn prepare_;
    std::string preparedScenario_;
    const std::optional<float> fixedFrameSeconds_;
    std::optional<SdlGamePreviewInput> sdlInput_;
    EditorGamePreviewClock clock_;
    Camera3D camera_{45.0f, 1.0f, 0.1f, 1'000.0f};
    State state_ = State::Stopped;
    GamePreparationTimings lastPreparation_;
    int reviewFrames_ = 0;
    bool stepReplayFrame_ = false;
    bool needsSceneReloadBeforeLivePlay_ = false;
    bool initialized_ = false;
    float simulationSeconds_ = 0.0f;
    double accumulator_ = 0.0;
    std::uint64_t fixedTicks_ = 0;
    std::set<InputEvent::Key> heldKeys_;
    std::set<InputEvent::MouseButton> heldButtons_;
    int pointerX_ = 0;
    int pointerY_ = 0;
};

} // namespace qt
} // namespace engine::editor
