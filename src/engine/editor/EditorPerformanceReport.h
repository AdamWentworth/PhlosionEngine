#pragma once

#include "engine/editor/EditorPerformanceRecording.h"

#include <nlohmann/json.hpp>

#include <array>
#include <filesystem>
#include <optional>
#include <string>

namespace engine::editor {

enum class PerformanceChannel { Frame, Viewport, Simulation, Gpu, Present, Count };

struct RecordedGamePreparation {
    std::string scene;
    std::string scenario;
    double durationMs = 0;
    std::optional<double> initializationMs;
};

struct PerformanceReport {
    nlohmann::json context;
    nlohmann::json startingSetup;
    std::vector<EditorPerformanceSample> frames;
    std::array<PerformanceMetric, static_cast<std::size_t>(PerformanceChannel::Count)> summaries;
    double seconds = 0;
    std::optional<double> firstPresentMs;
    std::optional<double> rendererInitMs;
    std::optional<double> scenePrewarmMs;
    std::optional<RecordedGamePreparation> gamePreparation;
    std::optional<double> catalogDiscoveryMs;
    std::optional<double> catalogPublishMs;
};

std::optional<double> performanceTiming(const EditorPerformanceSample& sample, PerformanceChannel channel);
PerformanceReport readPerformanceReport(const std::filesystem::path& path);

} // namespace engine::editor
