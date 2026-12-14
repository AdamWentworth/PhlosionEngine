#include "engine/editor/EditorPerformance.h"
#include "engine/editor/EditorPerformanceRecording.h"
#include "engine/editor/EditorPerformanceReport.h"
#include "engine/editor/EditorBuildProfile.h"
#include <chrono>
#include <cmath>
#include <fstream>
#include <limits>
#include <numeric>
#include <string>

bool test_editor_performance_contract(std::string& error) {
    using namespace engine::editor;
    EditorPerformanceWindow stats;
    // A paused or fixed-60-Hz simulation must still report the actual 100-Hz host.
    for (int i = 0; i < 50; ++i)
        stats.add({.frameMs=10,.viewportMs=2,.simulationMs=0,.gpuMs=3,.gpuValid=i%2==0});
    const auto first = stats.latest();
    if (std::abs(first.fps-100) > .001 || first.viewportMs != 2 || first.simulationMs != 0 ||
        !first.gpuValid || first.gpuMs != 3 || first.samples != 50) {
        error = "Editor stats must use wall time and only valid GPU samples.";
        return false;
    }
    stats.add({.frameMs=std::numeric_limits<double>::quiet_NaN()});
    stats.add({.frameMs=0});
    for (int i = 0; i < 25; ++i) stats.add({.frameMs=20,.viewportMs=4,.simulationMs=1});
    const auto second = stats.latest();
    if (second.fps != 50 || second.gpuValid || second.gpuMs != 0 || second.samples != 25 ||
        second.viewportMs != 4 || second.simulationMs != 1) {
        error = "A new stats window must discard old GPU readings and invalid frame intervals.";
        return false;
    }
    const auto partial = stats.recentIntervals();
    if (partial.size() != 75 || partial.front() != 10 || partial.back() != 20) {
        error = "Live frame history must span refreshes and exclude invalid intervals.";
        return false;
    }
    for (int i = 0; i < 125; ++i) stats.add({.frameMs=double(i + 1)});
    const auto recent = stats.recentIntervals();
    if (recent.size() != 120 || recent.front() != 6 || recent.back() != 125 ||
        summarizePerformance(recent).p95Ms != 119) {
        error = "Live history must preserve the order and tail of the last 120 frames.";
        return false;
    }
    stats = {};
    if (!stats.recentIntervals().empty() || stats.latest().samples) {
        error = "Reset must clear both the chart and the previous live averages.";
        return false;
    }
    EditorPerformanceRecording recording;
    recording.start(.1, .05);
    recording.add({.frameMs=50}); // Warmup is excluded even if it contains a spike.
    for (int i = 0; i < 9; ++i) {
        if (recording.add({.frameMs=10})) { error="Recording ended early."; return false; }
    }
    if (!recording.add({.frameMs=10}) || recording.active() || recording.samples().size() != 10) {
        error="A recording must end on real elapsed frame time with warmup excluded."; return false;
    }
    const auto metric = summarizePerformance({1, 2, 3, 4, 90, -1, std::numeric_limits<double>::quiet_NaN()});
    if (metric.samples != 5 || metric.meanMs != 20 || metric.p50Ms != 3 || metric.p95Ms != 90 || metric.maxMs != 90) {
        error="Recordings must retain frame spikes and reject invalid observations."; return false;
    }
    std::vector<double> percentiles(100);
    std::iota(percentiles.begin(), percentiles.end(), 1.0);
    const auto tail = summarizePerformance(percentiles);
    if (tail.p50Ms != 50 || tail.p95Ms != 95 || tail.p99Ms != 99 || tail.maxMs != 100) {
        error = "Recording percentiles must select the nearest ranks.";
        return false;
    }
    recording.start(.1, 0);
    recording.add({.frameMs=10});
    recording.cancel();
    if (recording.add({.frameMs=100}) || !recording.samples().empty() ||
        buildProfileName("RelWithDebInfo") != "Development" || buildProfileName("Debug") != "Debug") {
        error="Cancellation must discard partial data; build profiles must identify the optimized development build."; return false;
    }

    const auto path = std::filesystem::temp_directory_path() /
        ("phlosion-performance-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + ".json");
    struct Cleanup {
        std::filesystem::path path;
        ~Cleanup() { std::error_code error; std::filesystem::remove(path, error); }
    } cleanup{path};
    nlohmann::json report = {
        {"schema", "phlosion-performance-recording-v1"},
        {"context", {{"project", "fixture"}, {"view", "Game"}}},
        {"frame", {{"p95_ms", 1}}},
        {"frames", {
            {{"frame_ms", 10}, {"viewport_cpu_ms", 3}, {"simulation_cpu_ms", 1}, {"present_wait_ms", 2}, {"gpu_ms", nullptr}},
            {{"frame_ms", 45}, {"viewport_cpu_ms", 5}, {"simulation_cpu_ms", 2}, {"present_wait_ms", 7}, {"gpu_ms", 30}}
        }}
    };
    const auto write = [&] {
        std::ofstream output(path, std::ios::binary | std::ios::trunc);
        output << report.dump();
        return output.good();
    };
    try {
        if (!write()) {
            error = "Could not write the comparison recording fixture.";
            return false;
        }
        const auto captured = readPerformanceReport(path);
        if (captured.context.at("project") != "fixture" || captured.frames.size() != 2 ||
            std::abs(captured.seconds - .055) > 1e-9 ||
            captured.summaries[static_cast<std::size_t>(PerformanceChannel::Frame)].p95Ms != 45 ||
            captured.summaries[static_cast<std::size_t>(PerformanceChannel::Gpu)].samples != 1 ||
            performanceTiming(captured.frames[0], PerformanceChannel::Gpu) || captured.firstPresentMs ||
            captured.catalogDiscoveryMs || captured.catalogPublishMs || captured.rendererInitMs ||
            captured.scenePrewarmMs || captured.gamePreparation) {
            error = "Recording comparison must derive timings from frame data and preserve unavailable GPU samples.";
            return false;
        }
        report["startup"] = {{"first_present", {{"elapsed_ms", 1250}}}, {"renderer_init_ms", 655},
            {"scene_prewarm_ms", 97}, {"content_catalog", {{"discovery_ms", 225.5}, {"publish_ms", 4}}}};
        report["last_game_preparation"] = {{"scene", "fixture/scene"}, {"scenario", "exploration"},
            {"prepare_ms", 251}, {"initialize_ms", 250}};
        if (!write()) {
            error = "Could not write the startup recording fixture.";
            return false;
        }
        const auto startup = readPerformanceReport(path);
        if (startup.firstPresentMs != 1250 || startup.catalogDiscoveryMs != 225.5 || startup.catalogPublishMs != 4 ||
            startup.rendererInitMs != 655 || startup.scenePrewarmMs != 97 || !startup.gamePreparation ||
            startup.gamePreparation->scene != "fixture/scene" || startup.gamePreparation->scenario != "exploration" ||
            startup.gamePreparation->durationMs != 251 || startup.gamePreparation->initializationMs != 250) {
            error = "Recording comparison must preserve startup timing and Game preparation context.";
            return false;
        }
        report["last_game_preparation"]["initialize_ms"] = nullptr;
        if (!write()) {
            error = "Could not write the reused Game preparation fixture.";
            return false;
        }
        const auto reused = readPerformanceReport(path);
        if (!reused.gamePreparation || reused.gamePreparation->initializationMs) {
            error = "Reusing Game preparation must preserve absent initialization timing.";
            return false;
        }
        report["last_game_preparation"]["initialize_ms"] = 999;
        if (!write() || readPerformanceReport(path).gamePreparation) {
            error = "Comparison accepted Game initialization longer than preparation.";
            return false;
        }
    } catch (const std::exception& exception) {
        error = exception.what();
        return false;
    }
    report["frames"][0]["frame_ms"] = -5;
    if (!write()) {
        error = "Could not write the invalid timing fixture.";
        return false;
    }
    try {
        (void)readPerformanceReport(path);
        error = "A performance comparison accepted a negative frame duration.";
        return false;
    } catch (const std::exception&) {
        return true;
    }
}
