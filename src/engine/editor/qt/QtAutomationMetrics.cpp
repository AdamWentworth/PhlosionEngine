#include "QtAutomationMetrics.h"

#include "engine/editor/EditorAssetBrowser.h"
#include "engine/editor/EditorAutomationMetrics.h"
#include "engine/render/Camera3D.h"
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

void AutomationMetrics::write(const IRenderBackendFrame& renderer, const AutomationMetricsContext& context) const {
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
    json document = {
        {"schema", "phlosion-editor-baseline-metrics-v1"},
        {"capture", {
            {"host", "qt"}, {"hidden", false}, {"frames", frames_.size()},
            {"width", context.viewport.width()}, {"height", context.viewport.height()},
            {"viewport_width", context.viewport.width()}, {"viewport_height", context.viewport.height()},
            {"build_configuration", PHLOSION_EDITOR_BUILD_CONFIGURATION},
            {"metrics_warmup_samples", warmupSamples_},
            {"fixed_delta_seconds", context.fixedDelta ? json(*context.fixedDelta) : json(nullptr)},
            {"scene", context.sceneId}, {"game_preview", context.gamePreview.toStdString()},
            {"requested_asset", context.requestedAsset}
        }},
        {"renderer", std::move(rendering)}, {"project", {{"id", context.projectId}}}
    };
    auto& assets = document["project"]["editor_contents"]["assets"];
    assets = json::array();
    for (const auto& asset : context.assets) {
        assets.push_back({{"id", asset.id}, {"display_name", asset.displayName}, {"type", asset.typeName},
                          {"category", asset.category}, {"path", asset.path}, {"previewable", asset.previewable3d}});
    }
    if (context.previewAsset) {
        const auto& info = context.previewInfo;
        document["asset_preview"] = {
            {"id", context.previewAsset->id}, {"path", context.previewAsset->path},
            {"kind", info.kind == EditorProjectAssetPreviewKind::VisualEffect ? "visual-effect" : "model"},
            {"ready", info.ready}, {"animation_index", info.animationIndex}, {"graphics_quality", info.graphicsQuality},
            {"lighting_profile", info.lightingProfile}, {"material_debug_view", info.materialDebugView},
            {"animation_time_seconds", info.animationTimeSeconds}, {"animation_duration_seconds", info.animationDurationSeconds},
            {"vertex_count", info.vertexCount}, {"triangle_count", info.triangleCount},
            {"material_count", info.materialCount}, {"texture_count", info.textureCount},
            {"bone_count", info.boneCount}, {"active_element_count", info.activeElementCount}
        };
        if (context.previewCamera) {
            const auto position = context.previewCamera->getPosition();
            const auto target = context.previewCamera->getTarget();
            document["asset_preview"]["camera"] = {
                {"position", {position.x, position.y, position.z}},
                {"target", {target.x, target.y, target.z}}
            };
        }
    }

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
