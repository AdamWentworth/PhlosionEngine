#include "QtAutomationMetrics.h"

#include "engine/editor/EditorAutomationMetrics.h"
#include "engine/render/IRenderBackendFrame.h"

#include <QDir>
#include <QFileInfo>
#include <QSaveFile>

#include <array>
#include <stdexcept>
#include <utility>

namespace engine::editor::qt {

AutomationMetrics::AutomationMetrics(QString output, std::size_t warmupSamples)
    : output_(std::move(output)), warmupSamples_(warmupSamples) {}

void AutomationMetrics::add(EditorPerformanceSample sample, const IRenderBackendFrame& renderer) {
    IRenderBackendFrame::BackendFrameTimings timings{};
    const bool hasTimings = renderer.getLastFrameTimings(timings);
    sample.presentMs = timings.presentWaitMs;
    sample.gpuMs = timings.gpuFrameMs;
    sample.gpuValid = hasTimings && timings.gpuFrameValid;
    frames_.push_back({sample, hasTimings});
}

void AutomationMetrics::write(const IRenderBackendFrame& renderer, QSize viewport,
                              const std::string& projectId, const std::string& sceneId,
                              const QString& previewId, std::optional<float> fixedDelta) const {
    using nlohmann::json;
    IRenderBackendFrame::BackendFrameStats stats{};
    const bool statsValid = renderer.getLastFrameStats(stats);
    json rendering = {
        {"backend", renderer.backendId()}, {"gpu_name", renderer.activeGpuName()},
        {"gpu_is_discrete", renderer.activeGpuIsDiscrete()},
        {"last_frame_stats", {{"valid", statsValid}, {"draw_calls", stats.drawCalls}, {"triangles", stats.triangles}}}
    };
    struct Metric {
        const char* name;
        double EditorPerformanceSample::*value;
    };
    const std::array metrics{
        Metric{"cpu_frame", &EditorPerformanceSample::frameMs},
        Metric{"present_wait", &EditorPerformanceSample::presentMs},
        Metric{"gpu_frame", &EditorPerformanceSample::gpuMs},
        Metric{"viewport_cpu", &EditorPerformanceSample::viewportMs},
        Metric{"simulation_cpu", &EditorPerformanceSample::simulationMs}
    };
    std::vector<double> samples;
    samples.reserve(frames_.size());
    for (const auto& [name, value] : metrics) {
        samples.clear();
        std::size_t skip = 0;
        for (std::size_t index = 0; index < frames_.size(); ++index) {
            const auto& frame = frames_[index];
            if ((value == &EditorPerformanceSample::presentMs && !frame.hasTimings) ||
                (value == &EditorPerformanceSample::gpuMs && !frame.sample.gpuValid)) {
                continue;
            }
            samples.push_back(frame.sample.*value);
            if (index < warmupSamples_) {
                ++skip;
            }
        }
        rendering[std::string(name) + "_all"] = automationMetricSummary(samples);
        rendering[std::string(name) + "_steady"] = automationMetricSummary(samples, skip);
    }
    const json document = {
        {"schema", "phlosion-editor-baseline-metrics-v1"},
        {"capture", {
            {"host", "qt"}, {"hidden", false}, {"frames", frames_.size()},
            {"width", viewport.width()}, {"height", viewport.height()},
            {"viewport_width", viewport.width()}, {"viewport_height", viewport.height()},
            {"build_configuration", PHLOSION_EDITOR_BUILD_CONFIGURATION},
            {"metrics_warmup_samples", warmupSamples_},
            {"fixed_delta_seconds", fixedDelta ? json(*fixedDelta) : json(nullptr)},
            {"scene", sceneId}, {"game_preview", previewId.toStdString()}
        }},
        {"renderer", std::move(rendering)}, {"project", {{"id", projectId}}}
    };

    if (!QDir().mkpath(QFileInfo(output_).absolutePath())) {
        throw std::runtime_error("Could not create metrics directory for " + output_.toStdString());
    }
    QSaveFile file(output_);
    const auto bytes = QByteArray::fromStdString(document.dump(2) + '\n');
    if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit()) {
        throw std::runtime_error("Could not write metrics to " + output_.toStdString() + ": " + file.errorString().toStdString());
    }
}

} // namespace engine::editor::qt
