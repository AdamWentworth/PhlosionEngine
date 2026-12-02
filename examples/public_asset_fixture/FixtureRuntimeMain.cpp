#include "engine/render/RendererPolicy.h"
#include "engine/render/LegacyOpenGL.h"
// Standalone public fixture host: creates a native window, activates the
// synthetic archive through PhlosionArchiveSession and presents the decoded
// snapshot through the selected native renderer.

#define SDL_MAIN_HANDLED

#include "FixturePresentation.h"

#include "engine/core/Environment.h"
#include "engine/platform/Window.h"
#include "engine/render/D3D12RenderBackend.h"
#include "engine/render/OpenGLRenderBackend.h"
#include "engine/render/VulkanRenderBackend.h"

#include <SDL2/SDL.h>
#include <glad/glad.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>

namespace {

using engine::fixture::FixtureCase;
using engine::fixture::FixtureSession;

struct Arguments {
    std::string api = "auto";
    std::string fixtureCaseName = "a-frame0";
    std::string handshakePath;
    std::string sceneId = engine::fixture::kFixtureSceneId;
    std::filesystem::path cookedRoot;
    int width = 640;
    int height = 360;
    std::optional<int> logicalFrame;
    int screenshotFrame = 6;
    bool hidden = true;
    bool play = false;
    bool validateCooked = false;
};

std::string envOrEmpty(const char* name) {
    const std::optional<std::string> value = engine::env::get(name);
    return value ? *value : std::string{};
}

int parseInt(const std::string& text, const char* name) {
    try {
        return std::stoi(text);
    } catch (const std::exception&) {
        throw std::runtime_error(std::string("invalid integer for ") + name + ": " + text);
    }
}

Arguments parseArguments(int argc, char** argv) {
    Arguments arguments;
    if (const std::string envApi = envOrEmpty("PHLOSION_FIXTURE_API"); !envApi.empty()) {
        arguments.api = envApi;
    }
    if (const std::string envCase = envOrEmpty("PHLOSION_FIXTURE_CASE"); !envCase.empty()) {
        arguments.fixtureCaseName = envCase;
    }
    if (const std::string envHandshake = envOrEmpty("PHLOSION_FIXTURE_HANDSHAKE"); !envHandshake.empty()) {
        arguments.handshakePath = envHandshake;
    }
    if (const std::string envWidth = envOrEmpty("PHLOSION_FIXTURE_WIDTH"); !envWidth.empty()) {
        arguments.width = parseInt(envWidth, "PHLOSION_FIXTURE_WIDTH");
    }
    if (const std::string envHeight = envOrEmpty("PHLOSION_FIXTURE_HEIGHT"); !envHeight.empty()) {
        arguments.height = parseInt(envHeight, "PHLOSION_FIXTURE_HEIGHT");
    }
    if (const std::string envFrame = envOrEmpty("PHLOSION_FIXTURE_LOGICAL_FRAME"); !envFrame.empty()) {
        arguments.logicalFrame = parseInt(envFrame, "PHLOSION_FIXTURE_LOGICAL_FRAME");
    }

    for (int index = 1; index < argc; ++index) {
        const std::string argument = argv[index] ? argv[index] : "";
        const auto valueAfter = [&](const char* prefix) -> std::optional<std::string> {
            const std::string prefixText(prefix);
            if (argument.rfind(prefixText, 0u) == 0u) {
                return argument.substr(prefixText.size());
            }
            return std::nullopt;
        };
        if (const auto apiValue = valueAfter("--api=")) {
            arguments.api = *apiValue;
        } else if (const auto caseValue = valueAfter("--case=")) {
            arguments.fixtureCaseName = *caseValue;
        } else if (const auto handshakeValue = valueAfter("--handshake=")) {
            arguments.handshakePath = *handshakeValue;
        } else if (const auto sceneId = valueAfter("--scene=")) {
            arguments.sceneId = *sceneId;
        } else if (const auto rootValue = valueAfter("--cooked-root=")) {
            if (rootValue->empty()) {
                throw std::runtime_error("--cooked-root requires a resource directory.");
            }
            arguments.cookedRoot = *rootValue;
        } else if (const auto widthValue = valueAfter("--width=")) {
            arguments.width = parseInt(*widthValue, "--width");
        } else if (const auto heightValue = valueAfter("--height=")) {
            arguments.height = parseInt(*heightValue, "--height");
        } else if (const auto frameValue = valueAfter("--logical-frame=")) {
            arguments.logicalFrame = parseInt(*frameValue, "--logical-frame");
        } else if (const auto screenshotValue = valueAfter("--screenshot-frame=")) {
            arguments.screenshotFrame =
                parseInt(*screenshotValue, "--screenshot-frame");
        } else if (argument == "--validate-cooked") {
            arguments.validateCooked = true;
        } else if (argument == "--play") {
            arguments.play = true;
            arguments.hidden = false;
        } else if (argument == "--visible") {
            arguments.hidden = false;
        } else if (!argument.empty()) {
            throw std::runtime_error("unknown fixture runtime argument: " + argument);
        }
    }
    arguments.width = std::clamp(arguments.width, 64, 4096);
    arguments.height = std::clamp(arguments.height, 64, 4096);
    arguments.screenshotFrame = std::clamp(arguments.screenshotFrame, 1, 10000);
    if (arguments.validateCooked && (arguments.cookedRoot.empty() || !arguments.hidden ||
                                     !arguments.handshakePath.empty())) {
        throw std::runtime_error("--validate-cooked requires --cooked-root and runs without playback or a render handshake.");
    }
    return arguments;
}

struct Graphics {
    std::unique_ptr<Window> window;
    std::unique_ptr<IRenderBackend> renderer;
};

Graphics createGraphics(const Arguments& arguments) {
    Graphics graphics;
    if (arguments.api == "d3d12") {
#if defined(_WIN32)
        graphics.window = std::make_unique<Window>(
            "Phlosion Public Asset Fixture",
            arguments.width,
            arguments.height,
            Window::GraphicsApi::Native,
            arguments.play,
            !arguments.hidden);
        int width = 0;
        int height = 0;
        graphics.window->getDrawableSize(width, height);
        graphics.renderer = std::make_unique<D3D12RenderBackend>(
            graphics.window->getSDLWindow(),
            std::max(1, width),
            std::max(1, height),
            arguments.play);
        return graphics;
#else
        throw std::runtime_error("D3D12 is only available on Windows.");
#endif
    }
    if (arguments.api == "vulkan") {
        graphics.window = std::make_unique<Window>(
            "Phlosion Public Asset Fixture",
            arguments.width,
            arguments.height,
            Window::GraphicsApi::Vulkan,
            arguments.play,
            !arguments.hidden);
        int width = 0;
        int height = 0;
        graphics.window->getDrawableSize(width, height);
        graphics.renderer = std::make_unique<VulkanRenderBackend>(
            graphics.window->getSDLWindow(),
            std::max(1, width),
            std::max(1, height),
            arguments.play);
        return graphics;
    }
    if (arguments.api != "opengl") {
        throw std::runtime_error(
            "unknown fixture runtime backend: " + arguments.api);
    }
    graphics.window = std::make_unique<Window>(
        "Phlosion Public Asset Fixture",
        arguments.width,
        arguments.height,
        Window::GraphicsApi::OpenGL,
        arguments.play,
        !arguments.hidden);
    if (!gladLoadGLLoader(reinterpret_cast<GLADloadproc>(SDL_GL_GetProcAddress))) {
        throw std::runtime_error("Failed to initialize GLAD for the fixture runtime.");
    }
    graphics.renderer = engine::render::createLegacyOpenGLBackend();
    return graphics;
}

void drawFrame(Graphics& graphics, const engine::fixture::FixtureContent& content,
               int logicalFrame, int width, int height) {
    auto& renderer = *graphics.renderer;
    renderer.beginFrame(0.02f, 0.02f, 0.02f, 1.0f);
    renderer.beginWorldSceneColorPass(width, height);
    std::string error;
    if (!engine::fixture::renderFixture(content, renderer, logicalFrame, width, height, nullptr, &error)) {
        throw std::runtime_error("fixture render failed: " + error);
    }
    renderer.endWorldSceneColorPass();
    renderer.endFrame();
    if (!renderer.handlesPresentation()) {
        graphics.window->swapBuffers();
    }
}

void playFixture(Graphics& graphics, const engine::fixture::FixtureContent& content,
                 int& logicalFrame, int& width, int& height) {
    using Clock = std::chrono::steady_clock;
    const auto& motion = content.findRole(engine::fixture::kFixtureMarkerId)->motion;
    const auto span = static_cast<double>(motion.toFrame - motion.fromFrame);
    constexpr double ticksPerSecond = 60.0;
    double tick = std::clamp(static_cast<double>(logicalFrame) - motion.fromFrame, 0.0, span);
    bool paused = false;
    auto lastFrame = Clock::now();
    auto& window = *graphics.window;
    constexpr auto playingTitle = "Phlosion Fixture Play | Click or Space to Pause | Esc Closes";
    constexpr auto pausedTitle = "Phlosion Fixture Paused | Click or Space to Resume | Esc Closes";
    window.setTitle(playingTitle);
    std::cout << "[PublicAssetFixture][Runtime] play ready api=" << graphics.renderer->backendId() << std::endl;

    for (;;) {
        const auto now = Clock::now();
        if (!paused && (SDL_GetWindowFlags(window.getSDLWindow()) & SDL_WINDOW_MINIMIZED) == 0) {
            const double elapsed = std::chrono::duration<double>(now - lastFrame).count();
            tick = std::fmod(tick + elapsed * ticksPerSecond, 2.0 * span);
        }
        lastFrame = now;
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            if (event.type == SDL_QUIT
                || (event.type == SDL_WINDOWEVENT && event.window.event == SDL_WINDOWEVENT_CLOSE)
                || (event.type == SDL_KEYDOWN && event.key.keysym.sym == SDLK_ESCAPE)) {
                return;
            }
            if ((event.type == SDL_KEYDOWN && event.key.keysym.sym == SDLK_SPACE && !event.key.repeat)
                || (event.type == SDL_MOUSEBUTTONDOWN && event.button.button == SDL_BUTTON_LEFT)) {
                paused = !paused;
                window.setTitle(paused ? pausedTitle : playingTitle);
            }
        }
        int newWidth = 0;
        int newHeight = 0;
        window.getDrawableSize(newWidth, newHeight);
        if (newWidth <= 0 || newHeight <= 0
            || (SDL_GetWindowFlags(window.getSDLWindow()) & SDL_WINDOW_MINIMIZED) != 0) {
            SDL_Delay(16);
            continue;
        }
        if (newWidth != width || newHeight != height) {
            width = newWidth;
            height = newHeight;
            graphics.renderer->onResize(width, height);
        }
        logicalFrame = engine::fixture::fixturePlaybackFrame(motion, tick);
        drawFrame(graphics, content, logicalFrame, width, height);
    }
}

} // namespace

int main(int argc, char** argv) {
    if (argc == 2 && std::string_view(argv[1]) == "--help") {
        std::cout << "Usage: PublicAssetFixtureRuntime [--cooked-root=<directory>] [--scene=<id>] "
                     "[--api=auto|d3d12|vulkan] [--play]\n"
                     "       PublicAssetFixtureRuntime --validate-cooked --cooked-root=<directory> [--scene=<id>]\n";
        return 0;
    }
    try {
        Arguments arguments = parseArguments(argc, argv);
        if (!arguments.validateCooked) {
            arguments.api = engine::render::rendererCandidates(engine::render::defaultRendererPolicy(), arguments.api).front();
        }
        const std::optional<FixtureCase> fixtureCase =
            engine::fixture::parseFixtureCase(arguments.fixtureCaseName);
        if (!fixtureCase) {
            throw std::runtime_error(
                "unknown fixture case: " + arguments.fixtureCaseName);
        }
        int logicalFrame = arguments.logicalFrame.value_or(
            engine::fixture::fixtureCaseLogicalFrame(*fixtureCase));
        if (logicalFrame < 0) {
            throw std::runtime_error("fixture logical frame must be non-negative.");
        }
        if (arguments.play && engine::fixture::fixtureCaseReplaces(*fixtureCase)) {
            throw std::runtime_error("Interactive fixture playback requires a case without replacement.");
        }

        const auto variant = engine::fixture::fixtureSceneVariant(arguments.sceneId);
        if (!variant) {
            throw std::runtime_error("unknown fixture scene: " + arguments.sceneId);
        }
        FixtureSession session(*fixtureCase);
        std::string error;
        const bool prepared = arguments.cookedRoot.empty()
            ? session.prepare(&error, *variant) : session.prepareCooked(arguments.cookedRoot, &error, *variant);
        if (!prepared) {
            throw std::runtime_error("fixture preparation failed: " + error);
        }
        if (arguments.validateCooked) {
            const auto& content = session.activeContent();
            std::cout << "[PublicAssetFixture][CookedValidation] scene=" << arguments.sceneId
                      << " root=" << content.rootAssetId << " hash=" << content.contentHash
                      << " embedded_files=" << session.archiveFileCount() << '\n';
            return 0;
        }

        Graphics graphics = createGraphics(arguments);
        int width = 0;
        int height = 0;
        graphics.window->getDrawableSize(width, height);
        width = std::max(1, width);
        height = std::max(1, height);
        graphics.renderer->onResize(width, height);
        graphics.renderer->prewarmWorldRenderAssets();

        const std::string actualBackend =
            engine::fixture::fixtureBackendName(*graphics.renderer);
        if (actualBackend != arguments.api) {
            throw std::runtime_error(
                "requested backend " + arguments.api +
                " resolved to " + actualBackend);
        }

        if (arguments.play) {
            playFixture(graphics, session.activeContent(), logicalFrame, width, height);
        } else {
            const bool replaces = engine::fixture::fixtureCaseReplaces(*fixtureCase);
            const int totalFrames = arguments.screenshotFrame + 2;
            for (int frame = 1; frame <= totalFrames; ++frame) {
                if (replaces && frame == 2 && !session.attemptReplacement(&error)) {
                    throw std::runtime_error("fixture replacement failed: " + error);
                }
                drawFrame(graphics, session.activeContent(), logicalFrame, width, height);
            }
        }

        const engine::fixture::FixtureHandshake handshake =
            engine::fixture::buildFixtureHandshake(
                "runtime",
                arguments.api,
                *graphics.renderer,
                session,
                logicalFrame,
                width,
                height);
        if (!arguments.handshakePath.empty() &&
            !engine::fixture::writeFixtureHandshake(
                arguments.handshakePath,
                handshake,
                &error)) {
            throw std::runtime_error("fixture handshake write failed: " + error);
        }
        std::cout
            << "[PublicAssetFixture][Runtime] api=" << handshake.actualBackend
            << " case=" << handshake.caseName
            << " frame=" << handshake.logicalFrame
            << " active=" << handshake.activeRoot
            << " content=" << handshake.activeContentId
            << " hash=" << handshake.activeContentHash
            << " transition=" << handshake.transition.outcome
            << " size=" << width << "x" << height
            << " gpu=\"" << handshake.gpu << "\"\n";
        graphics.renderer->shutdown();
        graphics.renderer.reset();
        graphics.window.reset();
        SDL_Quit();
        return 0;
    } catch (const std::exception& exception) {
        std::cerr << "[PublicAssetFixture][Runtime] FAILED " << exception.what() << '\n';
        SDL_Quit();
        return 1;
    }
}
