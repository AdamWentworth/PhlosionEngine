#pragma once

#include "engine/editor/EditorPerformanceRecording.h"

#include <nlohmann/json.hpp>

#include <array>
#include <filesystem>
#include <optional>

namespace engine::editor {

enum class PerformanceChannel { Frame, Viewport, Simulation, Gpu, Present, Count };

struct PerformanceReport {
    nlohmann::json context;
    nlohmann::json startingSetup;
    std::vector<EditorPerformanceSample> frames;
    std::array<PerformanceMetric, static_cast<std::size_t>(PerformanceChannel::Count)> summaries;
    double seconds = 0;
    std::optional<double> firstPresentMs;
    std::optional<double> catalogDiscoveryMs;
    std::optional<double> catalogPublishMs;
};

std::optional<double> performanceTiming(const EditorPerformanceSample& sample, PerformanceChannel channel);
PerformanceReport readPerformanceReport(const std::filesystem::path& path);

} // namespace engine::editor
