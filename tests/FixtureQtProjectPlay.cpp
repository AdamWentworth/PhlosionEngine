#include "engine/core/Environment.h"

#include <array>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <string_view>
#include <thread>

namespace {
int waitForCaptureDeadline(const std::filesystem::path& stage) {
    const auto path = engine::env::get("PHLOSION_PLAY_TEST_STAGE_RECORD");
    if (!path) {
        return 1;
    }
    {
        std::ofstream record(*path);
        record << stage.generic_string() << '\n';
        if (!record) {
            return 1;
        }
    }
    std::this_thread::sleep_for(std::chrono::minutes(2));
    return 1;
}
}

int main(int argc, char** argv) {
    constexpr std::string_view cookedRoot = "--cooked-root=";
    constexpr std::string_view handshake = "--handshake=";
    const auto blocked = engine::env::get("PHLOSION_PLAY_TEST_BLOCK");
    if (argc == 4 && std::string_view(argv[1]) == "--review-fixture" && std::string_view(argv[2]) == "--output") {
        const std::filesystem::path stage(argv[3]);
        if (!std::filesystem::create_directory(stage)) {
            return 1;
        }
        const auto behavior = engine::env::get("PHLOSION_PLAY_TEST_REVIEW");
#ifdef __linux__
        constexpr auto entrypoint = "Launch review.sh";
#else
        constexpr auto entrypoint = "Launch review.cmd";
#endif
        if (behavior != "missing" && !(std::ofstream(stage / entrypoint) << "review fixture\n")) {
            return 1;
        }
        if (behavior == "block") {
            return waitForCaptureDeadline(stage);
        }
        if (const auto destination = engine::env::get("PHLOSION_PLAY_TEST_EXPORT_COLLISION")) {
            if (!std::filesystem::create_directory(*destination) ||
                !(std::ofstream(std::filesystem::path(*destination) / "sentinel.txt") << "existing\n")) {
                return 1;
            }
        }
        return behavior == "fail" ? 1 : 0;
    }
    if ((argc == 7 || argc == 8) && std::string_view(argv[1]).starts_with(cookedRoot) &&
        std::string_view(argv[3]).starts_with(handshake)) {
        const auto stage = std::filesystem::path(std::string_view(argv[1]).substr(cookedRoot.size()));
        {
            std::ofstream report(std::filesystem::path(std::string_view(argv[3]).substr(handshake.size())));
            if (!(report << "{\"source\":\"fixture\"}\n")) {
                return 1;
            }
        }
        if (blocked == "runtime") {
            return waitForCaptureDeadline(stage);
        }
        const auto behavior = engine::env::get("PHLOSION_PLAY_TEST_CAPTURE");
        if (behavior == "partial") {
            return 1;
        }
        const auto png = engine::env::get("PHLOSION_BACKEND_SCREENSHOT_PATH");
        if (!png || !(std::ofstream(*png) << "fixture image\n")) {
            return 1;
        }
        if (const auto collision = engine::env::get("PHLOSION_PLAY_TEST_COLLISION")) {
            if (!(std::ofstream(*collision) << "existing report\n")) {
                return 1;
            }
        }
        return 0;
    }
    if (argc == 5 && std::string_view(argv[1]).starts_with(cookedRoot)) {
        const auto stage = std::filesystem::path(std::string_view(argv[1]).substr(cookedRoot.size()));
        std::ifstream input(stage / "scene.txt");
        std::string scene;
        if (!std::getline(input, scene) || scene != argv[4] || std::string_view(argv[3]) != "--play") {
            return 1;
        }
        std::cout << "Playing " << argv[2] << ' ' << scene << '\n';
        return 0;
    }
    if (argc == 4 && std::string_view(argv[3]).starts_with("--scene=") &&
        std::filesystem::is_regular_file(argv[1])) {
        if (blocked == "cook") {
            return waitForCaptureDeadline(argv[2]);
        }
        std::ofstream scene(std::filesystem::path(argv[2]) / "scene.txt");
        scene << argv[3] << '\n';
        if (const auto destination = engine::env::get("PHLOSION_PLAY_TEST_EXPORT_COLLISION")) {
            std::error_code error;
            if (!std::filesystem::create_directory(*destination, error)) {
                return 1;
            }
        }
        if (engine::env::get("PHLOSION_PLAY_TEST_CAPTURE") == "cook-failed") {
            return 1;
        }
        std::cout << "Cooked " << argv[3] << '\n';
        return scene ? 0 : 1;
    }

    constexpr std::array<std::string_view, 3> expected{
        "--mode=fixture preview", "name=\"two words\"", ""
    };
    if (argc != static_cast<int>(expected.size()) + 1) {
        return 1;
    }
    for (std::size_t index = 0; index < expected.size(); ++index) {
        if (argv[index + 1] != expected[index]) {
            return 1;
        }
    }
    const auto renderer = engine::env::get("PHLOSION_PLAY_TEST_RENDERER");
    const auto override = engine::env::get("PHLOSION_PLAY_TEST_OVERRIDE");
    const auto inherited = engine::env::get("PHLOSION_PLAY_TEST_INHERITED");
    if (!renderer || !override || !inherited) {
        return 1;
    }
    {
        std::ofstream report("launch-record.tmp");
        report << *renderer << '\n' << *override << '\n' << *inherited << '\n';
        if (!report) {
            return 1;
        }
    }
    std::filesystem::rename("launch-record.tmp", "launch-record.txt");
}
