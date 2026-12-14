#include "engine/editor/EditorProjectPlugin.h"
#include "engine/editor/qt/QtGamePreview.h"
#include "engine/editor/qt/QtSdlGameInput.h"
#include "engine/input/SdlGameInput.h"
#include "engine/render/IRenderBackend.h"

#include <QFileInfo>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QTemporaryFile>
#include <QWheelEvent>

#include <algorithm>
#include <iostream>
#include <iterator>
#include <stdexcept>

namespace {

using namespace engine::editor;
using namespace engine::input;

void require(bool condition, const char* detail) {
    if (!condition) {
        throw std::runtime_error(detail);
    }
}

class Runtime final : public IEditorProjectRuntime {
public:
    Runtime() {
        require(actions.define({"move", ActionKind::Button, {KeyBinding{InputEvent::Key::W}}}), "Could not define keyboard action");
        require(actions.define({"confirm", ActionKind::Button, {ButtonBinding{GamepadButton::South}}}), "Could not define pad action");
        require(actions.define({"steer", ActionKind::Axis1D, {AxisBinding{GamepadAxis::LeftX}}}), "Could not define axis action");
    }

    bool open(const EditorProjectOpenContext&, std::string*) override { return true; }
    void prewarm(IRenderBackend&, const EditorProjectCameraContext&) override {}
    void update(float) override {}
    void render(const EditorProjectRenderContext&) override {}
    EditorProjectStats stats() const override { return {}; }
    const char* status() const noexcept override { return ""; }
    bool initializeGamePreview(const EditorProjectGamePreviewContext&, std::string* error) override {
        ++initializations;
        previewReady = !rejectInitialization;
        if (error) *error = previewReady ? "" : "Missing Game fixture data.";
        return previewReady;
    }
    bool selectGamePreview(const char*, std::string*) override { return previewReady; }
    bool gamePreviewReady() const noexcept override { return previewReady; }
    void resetGamePreview() override { movingTicks = 0; }
    void fixedUpdateGamePreview(float) override { movingTicks += tick("move").down; }

    ActionState tick(std::string_view name) {
        actions.advanceFrame();
        ActionState state;
        require(actions.state(name, state), "Could not inspect published input state");
        return state;
    }

    InputActions actions;
    std::optional<SdlGameInput> input;
    EditorSdlGameInputContext current;
    std::vector<SDL_Event> events;
    bool dispatching = false;
    int walkthroughs = 0;
    bool previewReady = true;
    bool rejectInitialization = false;
    int initializations = 0;
    int frames = 0;
    int movingTicks = 0;
};

class ReplayBackend final : public IRenderBackend {
public:
    const char* backendId() const override { return "replay-test"; }
    void beginFrame(float, float, float, float) override {}
    void endFrame() override {}
    void onResize(int, int) override {}
    bool requiresOpenGLContext() const override { return false; }
    bool handlesPresentation() const override { return true; }
    void shutdown() override {}
};

const EditorSdlGameInputExtension extension{
    1, sizeof(EditorSdlGameInputExtension), kEditorSdlGameInputFingerprint,
    [](IEditorProjectRuntime* runtime, const EditorSdlGameInputContext* context) {
        auto& probe = *static_cast<Runtime*>(runtime);
        require(!probe.dispatching, "Input frame began twice");
        probe.dispatching = true;
        probe.current = *context;
        probe.events.clear();
        if (!probe.input) {
            probe.input.emplace(probe.actions, context->windowId, false);
        }
        probe.input->begin(*context);
    },
    [](IEditorProjectRuntime* runtime, const EditorSdlGameInputContext* context, const SDL_Event* event) {
        auto& probe = *static_cast<Runtime*>(runtime);
        require(probe.dispatching && probe.current.windowId == context->windowId, "Event escaped its input frame");
        probe.events.push_back(*event);
        probe.input->event(*context, *event);
    },
    [](IEditorProjectRuntime* runtime, const EditorSdlGameInputContext* context) {
        auto& probe = *static_cast<Runtime*>(runtime);
        require(probe.dispatching, "Input frame ended before begin");
        probe.input->end(*context);
        probe.dispatching = false;
        ++probe.frames;
    }
};

void desktopInput(Runtime& runtime, qt::SdlGamePreviewInput& input, const EditorSdlGameInputContext& context) {
    const QKeyEvent forward(QEvent::KeyPress, Qt::Key_W, Qt::NoModifier, QStringLiteral("w"));
    require(input.key(forward, true), "Qt W was not translated");
    const QMouseEvent press(QEvent::MouseButtonPress, {10, 20}, {10, 20}, {10, 20},
        Qt::RightButton, Qt::RightButton, Qt::NoModifier);
    const QMouseEvent motion(QEvent::MouseMove, {14, 23}, {14, 23}, {14, 23},
        Qt::NoButton, Qt::RightButton, Qt::NoModifier);
    input.pointer(press, 1.5);
    input.pointer(motion, 1.5);
    const QWheelEvent wheel({14, 23}, {14, 23}, {}, {0, 60}, Qt::RightButton, Qt::NoModifier,
        Qt::NoScrollPhase, false);
    input.wheel(wheel, 1.5);
    input.wheel(wheel, 1.5);
    input.frame(context);
    std::vector<SDL_Event> desktop;
    std::ranges::copy_if(runtime.events, std::back_inserter(desktop),
        [](const SDL_Event& event) { return event.type >= SDL_KEYDOWN && event.type <= SDL_MOUSEWHEEL; });
    require(runtime.frames == 1 && desktop.size() == 5, "Qt input did not reach one Game frame");
    require(desktop[0].key.keysym.sym == SDLK_w && desktop[0].key.keysym.scancode == SDL_SCANCODE_W &&
        desktop[0].key.windowID == runtime.current.windowId &&
        runtime.current.windowId != 0 && runtime.tick("move").pressed, "Keyboard did not reach project actions");
    require(desktop[1].button.x == 15 && desktop[1].button.y == 30 &&
        desktop[2].motion.xrel == 6 && desktop[2].motion.yrel == 5 &&
        desktop[2].motion.state == SDL_BUTTON_RMASK, "Pointer was not translated to drawable pixels");
    require(desktop[3].wheel.y == 0 && desktop[3].wheel.preciseY == 0.5f &&
        desktop[4].wheel.y == 1, "Partial wheel steps were not retained");

    input.suspend();
    require(runtime.frames == 2 && !gameInputEnabled(runtime.current) &&
        runtime.events.size() == 2 && runtime.events[0].type == SDL_KEYUP &&
        runtime.events[1].type == SDL_MOUSEBUTTONUP && !runtime.tick("move").down,
        "Focus loss did not release keyboard and pointer state");
    const QKeyEvent held(QEvent::KeyPress, Qt::Key_W, Qt::NoModifier, QStringLiteral("w"), true);
    require(input.key(held, true), "Held key was not consumed");
    input.frame(context);
    require(!runtime.tick("move").down, "Repeat rearmed a key across focus loss");
    input.key(forward, true);
    input.frame(context);
    require(runtime.tick("move").pressed, "A new key press did not rearm");
    const QKeyEvent shifted(QEvent::KeyPress, Qt::Key_Plus, Qt::ShiftModifier, 13, 0, 0, QStringLiteral("+"));
    const QKeyEvent unshifted(QEvent::KeyRelease, Qt::Key_Equal, Qt::NoModifier, 13, 0, 0, QStringLiteral("="));
    input.key(shifted, true);
    input.key(unshifted, false);
    input.frame(context);
    require(std::ranges::any_of(runtime.events, [](const SDL_Event& event) {
        return event.type == SDL_KEYUP && event.key.keysym.sym == SDLK_PLUS;
    }), "Changing modifiers lost the release for the original key");
}

void controllerInput(Runtime& runtime, qt::SdlGamePreviewInput& input, EditorSdlGameInputContext context) {
    const int index = SDL_JoystickAttachVirtual(SDL_JOYSTICK_TYPE_GAMECONTROLLER,
        SDL_CONTROLLER_AXIS_MAX, SDL_CONTROLLER_BUTTON_MAX, 0);
    require(index >= 0, "Virtual controller could not attach");
    struct VirtualController {
        int index;
        SDL_Joystick* joystick = nullptr;
        ~VirtualController() {
            if (joystick) {
                SDL_JoystickClose(joystick);
            }
            if (index >= 0) {
                SDL_JoystickDetachVirtual(index);
            }
        }
    } pad{index, SDL_JoystickOpen(index)};
    require(pad.joystick != nullptr, "Virtual controller could not open");

    SDL_Event unrelated{};
    unrelated.type = SDL_USEREVENT;
    require(SDL_PushEvent(&unrelated) == 1, "Could not queue a non-controller event");
    input.frame(context);
    const auto instance = SDL_JoystickInstanceID(pad.joystick);
    const auto devices = runtime.input->devices();
    const auto device = std::ranges::find(devices, instance, &SdlInputDevice::instanceId);
    require(device != devices.end(), "Controller hotplug did not reach project");
    require(SDL_PeepEvents(&unrelated, 1, SDL_GETEVENT, SDL_USEREVENT, SDL_USEREVENT) == 1 &&
        SDL_WasInit(SDL_INIT_VIDEO) == 0, "Controller sampling consumed a foreign event or initialized video");

    const auto set = [&](int button, Uint8 down) {
        require(SDL_JoystickSetVirtualButton(pad.joystick, button, down) == 0, "Virtual controller button failed");
    };
    set(SDL_CONTROLLER_BUTTON_START, 1);
    input.frame(context);
    require(runtime.actions.selectedController() == device->id, "The project did not select the controller");
    auto paused = context;
    paused.playing = false;
    paused.paused = true;
    set(SDL_CONTROLLER_BUTTON_A, 1);
    input.frame(paused);
    require(!runtime.tick("confirm").down, "A paused preview advanced a controller action");
    input.frame(context);
    require(!runtime.tick("confirm").down, "A held controller button rearmed after pause");
    set(SDL_CONTROLLER_BUTTON_A, 0);
    input.frame(context);
    set(SDL_CONTROLLER_BUTTON_A, 1);
    input.frame(context);
    require(runtime.tick("confirm").pressed, "A fresh controller button did not reach the project");
    require(SDL_JoystickSetVirtualAxis(pad.joystick, SDL_CONTROLLER_AXIS_LEFTX, 22000) == 0,
        "Virtual controller axis failed");
    input.frame(context);
    require(runtime.tick("steer").value.x > 0.5f && std::ranges::any_of(runtime.events,
        [instance](const SDL_Event& event) {
            return event.type == SDL_CONTROLLERAXISMOTION && event.caxis.which == instance &&
                event.caxis.axis == SDL_CONTROLLER_AXIS_LEFTX;
        }), "Controller axis did not reach the project");
    require(SDL_JoystickDetachVirtual(index) == 0, "Virtual controller could not detach");
    pad.index = -1;
    input.frame(context);
    require(!runtime.actions.selectedController().has_value() && !runtime.tick("confirm").down,
        "Removed controller was still selected or held");
}

void scriptedInput() {
    QTemporaryFile script;
    require(script.open(), "Could not create a replay script");
    const QByteArray json = R"({"schema":"phlosion-sdl-replay-v1","events":[
        {"frame":1,"type":"attach"},
        {"frame":1,"type":"button","index":6,"value":1},
        {"frame":1,"type":"key","key":"W","down":true},
        {"frame":1,"type":"mouse","down":true},
        {"frame":1,"type":"motion","x":12,"y":-4},
        {"frame":2,"type":"state","focus":false,"playing":false,"paused":true},
        {"frame":2,"type":"key","key":"W","down":false},
        {"frame":3,"type":"state","focus":true,"playing":true,"paused":false},
        {"frame":4,"type":"button","index":0,"value":1},
        {"frame":5,"type":"detach"}
    ]})";
    require(script.write(json) == json.size(), "Could not write the replay script");
    script.close();

    Runtime runtime;
    qt::SdlGamePreviewInput input(runtime, extension, script.fileName().toStdWString());
    const EditorSdlGameInputContext inactive{.viewport = {10, 20, 960, 540}};
    const QKeyEvent liveKey(QEvent::KeyPress, Qt::Key_A, Qt::NoModifier, QStringLiteral("a"));
    require(input.key(liveKey, true), "Qt replay did not consume a live key");
    SDL_Event unrelated{};
    unrelated.type = SDL_USEREVENT;
    require(SDL_PushEvent(&unrelated) == 1, "Could not queue a non-replay event");

    auto context = input.frame(inactive);
    require(context.synthetic && gameInputEnabled(context) && runtime.tick("move").pressed,
        "Replay did not enable Game or deliver its scripted key");
    const auto start = std::ranges::find(runtime.events, static_cast<Uint32>(SDL_CONTROLLERBUTTONDOWN), &SDL_Event::type);
    const auto key = std::ranges::find(runtime.events, static_cast<Uint32>(SDL_KEYDOWN), &SDL_Event::type);
    require(start < key && key != runtime.events.end() && key->key.keysym.sym == SDLK_w &&
        std::ranges::count(runtime.events, static_cast<Uint32>(SDL_KEYDOWN), &SDL_Event::type) == 1,
        "Replay reordered inputs or forwarded a live Qt key");
    require(runtime.actions.selectedController().has_value(), "Replay did not select its virtual controller");
    const auto motion = std::ranges::find(runtime.events, static_cast<Uint32>(SDL_MOUSEMOTION), &SDL_Event::type);
    require(motion != runtime.events.end() && motion->motion.x == 490 && motion->motion.y == 290 &&
        motion->motion.xrel == 12 && motion->motion.yrel == -4, "Replay motion did not use the Game rectangle");

    context = input.frame(inactive);
    require(context.paused && !context.windowFocused && !runtime.tick("move").down,
        "A scripted pause or focus loss did not gate Game input");
    context = input.frame(inactive);
    require(context.playing && !context.paused && gameInputEnabled(context),
        "Replay did not reopen the input gate after the pause");
    input.frame(inactive);
    require(runtime.tick("confirm").pressed, "Replay did not deliver its scripted controller button");
    input.frame(inactive);
    require(!runtime.actions.selectedController().has_value() && !runtime.tick("confirm").down,
        "Scripted detach left a controller selected or its action held");
    require(SDL_PeepEvents(&unrelated, 1, SDL_GETEVENT, SDL_USEREVENT, SDL_USEREVENT) == 1 &&
        SDL_WasInit(SDL_INIT_VIDEO) == 0, "Replay consumed a foreign user event or initialized SDL video");
}

void reviewReplay() {
    QTemporaryFile script;
    require(script.open(), "Could not create a review replay");
    const QByteArray json = R"({"schema":"phlosion-sdl-replay-v1","events":[
        {"frame":1,"type":"key","key":"W","down":true},
        {"frame":2,"type":"state","playing":false,"paused":true},
        {"frame":2,"type":"key","key":"W","down":false},
        {"frame":3,"type":"state","playing":true,"paused":false}
    ]})";
    require(script.write(json) == json.size(), "Could not write the review replay");
    script.close();
    const EditorSdlGameInputContext context{
        .windowFocused = true, .activeGameViewport = true, .playing = true,
        .viewportFocused = true, .viewportHovered = true, .viewport = {0, 0, 960, 540}
    };
    Runtime runtime;
    ReplayBackend renderer;
    qt::GamePreview game(runtime, &extension, std::nullopt, {});
    std::string error;
    require(game.start("fixture", renderer, 960, 540, error), "Could not start live Game");
    game.update(context);
    const auto window = runtime.current.windowId;
    game.stop();
    require(game.start("fixture", renderer, 960, 540, error,
        qt::GameReplayReview::load(QFileInfo(script.fileName()).filesystemFilePath(), 3)), "Could not review replay");
    game.togglePause();
    game.update(context);
    require(game.replayReviewFrame() == 0 && game.fixedTicks() == 0 && game.step() && !game.step(),
        "Paused Game review consumed input or queued two frames");
    game.update(context);
    game.update(context);
    require(game.replayReviewFrame() == 1 && game.fixedTicks() == 1 && runtime.movingTicks == 1 &&
        runtime.current.synthetic && runtime.current.windowId == window, "A reviewed replay frame did not deliver its fixed tick");
    game.togglePause();
    game.update(context);
    require(game.replayReviewFrame() == 2 && game.fixedTicks() == 1, "The recorded pause advanced simulation");
    game.update(context);
    game.togglePause();
    game.update(context);
    require(game.replayReviewComplete() && !game.playing() && !game.step() &&
        game.replayReviewFrame() == 3 && game.fixedTicks() == 2, "The replay advanced past its final frame");
    game.stop();
    require(!game.replayReviewFrames() && game.needsSceneReloadBeforeLivePlay() &&
        !game.start("fixture", renderer, 960, 540, error), "Live Game reused the replay's input session");
    game.sceneChanged();
    require(game.start("fixture", renderer, 960, 540, error), "Could not resume live Game");
    const QKeyEvent liveKey(QEvent::KeyPress, Qt::Key_W, Qt::NoModifier, QStringLiteral("w"));
    require(game.key(liveKey, true), "Live Game did not accept input after reviewing");
    game.update(context);
    require(!runtime.current.synthetic && runtime.current.windowId == window && runtime.tick("move").pressed,
        "Review left scripted input active in the next Game preview");
}

void prepareChosenScenario() {
    Runtime runtime;
    ReplayBackend renderer;
    const auto initialize = [](IEditorProjectRuntime* project, const char* id,
                               const EditorProjectGamePreviewContext& context, std::string* error) {
        auto& fixture = *static_cast<Runtime*>(project);
        if (std::string_view(id) == "walk") {
            fixture.previewReady = true;
            ++fixture.walkthroughs;
            error->clear();
            return true;
        }
        return fixture.initializeGamePreview(context, error);
    };
    qt::GamePreview game(runtime, &extension, std::nullopt, {}, initialize);
    std::string error;
    const auto launch = [&](const char* id) { return game.start(id, renderer, 960, 540, error); };
    require(game.needsPreparation("walk") && launch("walk") && runtime.walkthroughs == 1 &&
            runtime.initializations == 0, "The light scenario prepared the full game");
    game.stop();
    require(!game.needsPreparation("walk") && launch("walk") && runtime.walkthroughs == 1,
            "Restarting a ready scenario repeated its preparation");
    game.stop();
    runtime.rejectInitialization = true;
    require(game.needsPreparation("full") && !launch("full") && !error.empty() && !game.active(),
            "Changing scenario bypassed a preparation failure");
    runtime.rejectInitialization = false;
    require(launch("full") && runtime.initializations == 2 && error.empty(), "Retry did not prepare the full game");
    game.stop();
    require(launch("walk") && runtime.walkthroughs == 2, "Could not return to the light scenario");
    game.stop();
    game.sceneChanged();
    require(launch("walk") && runtime.walkthroughs == 3, "A scene switch retained the old scenario");
    game.rendererReleased();
    require(launch("walk") && runtime.walkthroughs == 4, "Replacing the renderer retained the old scenario");
    game.stop();
}

void prepareStoppedGameAgain() {
    Runtime runtime;
    ReplayBackend renderer;
    qt::GamePreview game(runtime, &extension, std::nullopt, {});
    std::string error;
    require(game.start("fixture", renderer, 960, 540, error) && runtime.initializations == 1,
        "Could not initialize Game");
    game.stop();
    runtime.previewReady = false;
    runtime.rejectInitialization = true;
    require(!game.start("fixture", renderer, 960, 540, error) &&
        runtime.initializations == 2 && !game.active() && error == "Missing Game fixture data.",
        "A stopped Game did not report preparation failure after the project invalidated it");
    runtime.rejectInitialization = false;
    require(game.start("fixture", renderer, 960, 540, error) &&
        runtime.initializations == 3 && game.active() && error.empty(),
        "Game could not retry preparation after the project was corrected");
}

} // namespace

int main(int argc, char** argv) {
    QGuiApplication application(argc, argv);
    try {
        {
            Runtime runtime;
            qt::SdlGamePreviewInput input(runtime, extension);
            const EditorSdlGameInputContext context{
                .windowFocused = true, .activeGameViewport = true, .playing = true,
                .viewportFocused = true, .viewportHovered = true, .viewport = {0, 0, 960, 540}
            };
            desktopInput(runtime, input, context);
            controllerInput(runtime, input, context);
        }
        scriptedInput();
        reviewReplay();
        prepareChosenScenario();
        prepareStoppedGameAgain();
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
    return 0;
}
