#include "Relay.h"

#include "engine/core/AtomicFile.h"
#include "engine/core/Environment.h"
#include "engine/input/SdlInputReplay.h"
#include "engine/input/SdlKeyMap.h"
#include "engine/platform/Window.h"
#include "engine/render/D3D12RenderBackend.h"
#include "engine/render/VulkanRenderBackend.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <charconv>
#include <iostream>
#include <memory>
#include <stdexcept>

namespace {
namespace fs = std::filesystem;
using namespace relay;
constexpr float kStep = 1.0f / 60.0f;

struct Options {
    fs::path cookedRoot;
    fs::path replay;
    fs::path handshake;
#if defined(_WIN32)
    std::string api = "d3d12";
#else
    std::string api = "vulkan";
#endif
    int width = 1000;
    int height = 640;
    int frames = 0;
    bool hidden = false;
    bool validate = false;
};

int number(std::string_view value, int max) {
    int result = 0;
    const auto conversion = std::from_chars(value.data(), value.data() + value.size(), result);
    if (conversion.ec != std::errc{} || conversion.ptr != value.data() + value.size() || result < 1 || result > max) {
        throw std::runtime_error("Invalid size or frame count.");
    }
    return result;
}

fs::path installedContent() {
    std::unique_ptr<char, decltype(&SDL_free)> base(SDL_GetBasePath(), &SDL_free);
    if (!base) throw std::runtime_error("Could not locate the installed game.");
    return fs::path(base.get()) / "content";
}

Options parse(int argc, char** argv) {
    Options result;
    for (int index = 1; index < argc; ++index) {
        const std::string_view argument(argv[index]);
        if (argument == "--play" || argument == "--scene=relay/arena") continue;
        if (argument == "--hidden") {
            result.hidden = true;
            continue;
        }
        if (argument == "--validate-cooked") {
            result.validate = true;
            continue;
        }
        const auto separator = argument.find('=');
        if (separator == std::string_view::npos || separator + 1 == argument.size()) {
            throw std::runtime_error("Invalid option: " + std::string(argument));
        }
        const auto name = argument.substr(0, separator);
        const auto value = argument.substr(separator + 1);
        if (name == "--cooked-root") result.cookedRoot = value;
        else if (name == "--input-replay") result.replay = value;
        else if (name == "--handshake") result.handshake = value;
        else if (name == "--api" && value != "auto") result.api = value;
        else if (name == "--api") continue;
        else if (name == "--width") result.width = number(value, 3840);
        else if (name == "--height") result.height = number(value, 2160);
        else if (name == "--frames") result.frames = number(value, 10000);
        else if (name == "--screenshot-frame") {
            result.frames = number(value, 9998) + 2;
            result.hidden = true;
        } else throw std::runtime_error("Unknown option: " + std::string(name));
    }
    if (result.cookedRoot.empty()) result.cookedRoot = installedContent();
    if (result.hidden && result.frames == 0) result.frames = 8;
    if (result.api != "d3d12" && result.api != "vulkan") throw std::runtime_error("Choose d3d12 or vulkan.");
#if !defined(_WIN32)
    if (result.api == "d3d12") throw std::runtime_error("D3D12 is available on Windows.");
#endif
    return result;
}

std::unique_ptr<IRenderBackend> createRenderer(const Options& options, Window& window, int width, int height) {
#if defined(_WIN32)
    if (options.api == "d3d12") {
        return std::make_unique<D3D12RenderBackend>(window.getSDLWindow(), width, height, options.frames == 0);
    }
#endif
    return std::make_unique<VulkanRenderBackend>(window.getSDLWindow(), width, height, options.frames == 0);
}

nlohmann::json describe(const Content& content, const Run& run) {
    auto points = nlohmann::json::array();
    for (const auto& node : content.layout.nodes) points.push_back({{"id", node.id}, {"position", node.transform->translation}});
    return {{"schema", "phlosion-beacon-relay-run-v1"}, {"scene", content.layout.sceneId},
        {"nodes", std::move(points)}, {"beacon_triangles", content.beaconIndices.size() / 3},
        {"linked", run.linked()}, {"complete", run.complete()}, {"seconds", run.elapsed()}};
}

void captureReport(const Options& options, const nlohmann::json& report) {
    if (!options.handshake.empty()) {
        const auto bytes = report.dump(2) + '\n';
        if (!engine::files::atomicWrite(fs::absolute(options.handshake),
                {reinterpret_cast<const std::uint8_t*>(bytes.data()), bytes.size()})) {
            throw std::runtime_error("Could not save the run report.");
        }
    }
    std::cout << report.dump() << '\n';
}

void play(const Options& options, const Content& content, Run& run) {
    const auto api = options.api == "vulkan" ? Window::GraphicsApi::Vulkan : Window::GraphicsApi::Native;
    Window window("Beacon Relay | WASD or arrows to move | R to restart", options.width, options.height,
                  api, options.frames == 0, !options.hidden);
    int width, height;
    window.getDrawableSize(width, height);
    auto renderer = createRenderer(options, window, std::max(1, width), std::max(1, height));
    const std::string actual = renderer->backendId();
    if (actual != options.api) throw std::runtime_error("The runtime started on a different renderer: " + actual);
    renderer->prewarmWorldRenderAssets();
    std::unique_ptr<engine::input::SdlInputReplay> replay;
    if (!options.replay.empty()) replay = std::make_unique<engine::input::SdlInputReplay>(options.replay);
    engine::editor::EditorSdlGameInputContext replayContext;
    replayContext.windowId = SDL_GetWindowID(window.getSDLWindow());
    replayContext.activeGameViewport = replayContext.playing = true;
    replayContext.windowFocused = replayContext.viewportFocused = true;
    bool quit = false;
    std::size_t shownLinks = 0;
    bool shownWin = false;
    const auto frequency = static_cast<double>(SDL_GetPerformanceFrequency());
    auto lastCounter = SDL_GetPerformanceCounter();
    double accumulated = 0.0;
    if (engine::env::get("PHLOSION_BACKEND_SCREENSHOT_PATH")) renderer->beginScreenshotCaptureSequence();
    for (int frame = 0; !quit && (options.frames == 0 || frame < options.frames); ++frame) {
        if (replay) {
            replayContext.viewport = {0, 0, width, height};
            replay->frame(replayContext);
        }
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            if (replay && !replay->acceptsEvent(event)) continue;
            if (event.type == SDL_QUIT || (event.type == SDL_WINDOWEVENT && event.window.event == SDL_WINDOWEVENT_CLOSE)) quit = true;
            if (event.type == SDL_WINDOWEVENT && event.window.event == SDL_WINDOWEVENT_FOCUS_LOST) run.clearInput();
            if (event.type != SDL_KEYDOWN && event.type != SDL_KEYUP) continue;
            const auto key = engine::input::mapSdlKeyToEngineKey(event.key.keysym.sym);
            if (event.type == SDL_KEYDOWN && key == InputEvent::Key::Escape) quit = true;
            const auto mapped = event.type == SDL_KEYDOWN ? InputEvent::KeyDownEvent(key, event.key.repeat != 0)
                : InputEvent::KeyUpEvent(key);
            run.input(mapped, content.layout);
        }
        if (quit) break;
        if (options.frames || replay) {
            run.step(content.layout, kStep);
        } else {
            const auto now = SDL_GetPerformanceCounter();
            accumulated += std::min(static_cast<double>(now - lastCounter) / frequency, 0.1);
            lastCounter = now;
            while (accumulated >= kStep) {
                run.step(content.layout, kStep);
                accumulated -= kStep;
            }
        }
        if (run.linked() != shownLinks || run.complete() != shownWin) {
            shownLinks = run.linked();
            shownWin = run.complete();
            window.setTitle(shownWin ? "Beacon Relay | Relay complete | R to restart" :
                "Beacon Relay | " + std::to_string(shownLinks) + " of 3 linked | WASD or arrows | R to restart");
        }
        int nextWidth, nextHeight;
        window.getDrawableSize(nextWidth, nextHeight);
        if (nextWidth <= 0 || nextHeight <= 0) {
            SDL_Delay(20);
            continue;
        }
        if (width != nextWidth || height != nextHeight) {
            renderer->onResize(nextWidth, nextHeight);
            width = nextWidth;
            height = nextHeight;
        }
        renderer->beginFrame(0.035f, 0.060f, 0.085f, 1);
        renderer->beginWorldSceneColorPass(width, height);
        draw(*renderer, content, content.layout, &run, gameViewProjection(width, height), width, height);
        renderer->endWorldSceneColorPass();
        renderer->endFrame();
    }
    auto report = describe(content, run);
    report["renderer"] = actual;
    report["gpu"] = renderer->activeGpuName();
    captureReport(options, report);
    renderer->shutdown();
}

} // namespace

int main(int argc, char** argv) {
    if (argc == 2 && std::string_view(argv[1]) == "--help") {
        std::cout << "Move with WASD or arrows. Link cyan, amber and violet, then reach the gate. R restarts.\n";
        return 0;
    }
    SDL_SetMainReady();
    try {
        const auto options = parse(argc, argv);
        const auto content = openCookedContent(options.cookedRoot);
        Run run;
        run.restart(content.layout);
        if (options.validate) captureReport(options, describe(content, run));
        else play(options, content, run);
        SDL_Quit();
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "[Beacon Relay] " << error.what() << '\n';
        SDL_Quit();
        return 1;
    }
}
