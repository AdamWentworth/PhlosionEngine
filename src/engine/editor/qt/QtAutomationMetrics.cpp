#include "QtAutomationMetrics.h"
#include "QtSceneCamera.h"

#include "engine/editor/EditorAssetBrowser.h"
#include "engine/editor/EditorAutomationMetrics.h"
#include "engine/editor/ProjectDescriptor.h"
#include "engine/render/Camera3D.h"
#include "engine/render/IRenderBackendFrame.h"
#include "engine/render/IWorldResourceScope.h"

#include <QDir>
#include <QFileInfo>
#include <QSaveFile>

#include <array>
#include <stdexcept>
#include <utility>

namespace engine::editor::qt {
namespace {

nlohmann::json cameraPose(const Camera3D& camera) {
    const auto position = camera.getPosition();
    const auto target = camera.getTarget();
    return sceneCameraJson({.position = {position.x, position.y, position.z}, .target = {target.x, target.y, target.z}});
}

nlohmann::json describeProject(const AutomationMetricsContext& context) {
    using nlohmann::json;
    const auto stats = context.runtime.stats();
    json project{
        {"id", context.project.projectId}, {"display_name", context.project.displayName},
        {"scene_count", stats.sceneCount}, {"material_count", stats.materialCount},
        {"draw_class_count", stats.drawClassCount}, {"visible_triangles", stats.visibleTriangleCount},
        {"shadow_triangles", stats.shadowTriangleCount}, {"archive_file_count", stats.archiveFileCount}
    };
    auto& contents = project["editor_contents"];
    auto& scenes = contents["scenes"] = json::array();
    for (const auto& scene : context.project.scenes) {
        scenes.push_back({{"id", scene.sceneId}, {"category", scene.category}});
        if (scene.sceneId == context.sceneId) {
            project["active_scene"] = {{"id", scene.sceneId}, {"display_name", scene.displayName},
                                       {"path", scene.authoredScenePath.generic_string()}};
        }
    }
    auto& scenarios = contents["scenarios"] = json::array();
    for (std::size_t index = 0; index < context.runtime.gamePreviewCount(); ++index) {
        const auto scenario = context.runtime.gamePreview(index);
        if (scenario.id) {
            scenarios.push_back({{"id", scenario.id}, {"scene_id", scenario.sceneId ? scenario.sceneId : ""},
                                 {"group", scenario.group ? scenario.group : ""}});
        }
    }
    auto& assets = contents["assets"] = json::array();
    for (const auto& asset : context.assets) {
        assets.push_back(describeWorkspaceAsset(asset));
    }
    auto& layout = contents["layout_objects"] = json::array();
    for (std::size_t index = 0; index < context.runtime.layoutObjectCount(); ++index) {
        const auto object = context.runtime.layoutObject(index);
        if (object.stableId && object.displayName) {
            json entry{{"id", object.stableId}, {"capabilities", object.capabilities},
                       {"viewport_mask", object.viewportMask}, {"viewport_visible", object.viewportVisible}};
            if (object.prefabAssetId && *object.prefabAssetId) {
                entry["prefab_asset_id"] = object.prefabAssetId;
            }
            layout.push_back(std::move(entry));
        }
    }
    return project;
}

} // namespace

AutomationMetrics::AutomationMetrics(QString output, std::size_t warmupSamples)
    : output_(std::move(output)), warmupSamples_(warmupSamples) {}

void AutomationMetrics::add(const EditorPerformanceSample& sample, bool hasTimings) {
    frames_.push_back({sample, hasTimings});
}

void AutomationMetrics::addSceneOpen(const SceneOpenTimings& timings) {
    sceneOpens_.push_back({timings, frames_.size()});
}

void AutomationMetrics::write(const IRenderBackendFrame& renderer, const AutomationMetricsContext& context) const {
    using nlohmann::json;
    json rendering = {
        {"backend", renderer.backendId()}, {"gpu_name", renderer.activeGpuName()},
        {"gpu_is_discrete", renderer.activeGpuIsDiscrete()},
        {"last_frame_stats", automationFrameStats(renderer)}
    };
    if (const auto* scope = dynamic_cast<const IWorldResourceScope*>(&renderer)) {
        const auto resources = scope->getWorldResourceStats();
        rendering["world_resources"] = {
            {"live_scopes", resources.liveScopes},
            {"geometry_buffers", resources.retained.geometryBuffers},
            {"textures", resources.retained.textures},
            {"retained_payload_bytes", resources.retained.payloadBytes},
            {"retained_api_allocation_bytes", resources.retained.apiAllocationBytes},
            {"api_allocation_estimated", resources.retained.apiAllocationBytesEstimated},
            {"allocation_failures", resources.allocationFailures},
        };
    }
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
            {"host", "qt"}, {"hidden", context.hidden}, {"frames", frames_.size()},
            {"view", context.view}, {"camera", cameraPose(context.camera)},
            {"width", context.viewport.width()}, {"height", context.viewport.height()},
            {"viewport_width", context.viewport.width()}, {"viewport_height", context.viewport.height()},
            {"build_configuration", PHLOSION_EDITOR_BUILD_CONFIGURATION},
            {"metrics_warmup_samples", warmupSamples_},
            {"fixed_delta_seconds", context.fixedDelta ? json(*context.fixedDelta) : json(nullptr)},
            {"scene", context.sceneId}, {"game_preview", context.gamePreview.toStdString()},
            {"requested_asset", context.requestedAsset}
        }},
        {"startup", {
            {"project_open_ms", context.startup.projectOpenMs},
            {"project_runtime_open_ms", context.startup.projectRuntimeOpenMs},
            {"asset_runtime_open_ms", context.startup.assetRuntimeOpenMs
                ? json(*context.startup.assetRuntimeOpenMs) : json(nullptr)},
            {"workspace_setup_ms", context.startup.workspaceSetupMs},
            {"renderer_init_ms", context.startup.rendererInitMs},
            {"scene_prewarm_ms", context.startup.scenePrewarmMs},
            {"game_preview_start_ms", context.startup.gamePreviewStartMs
                ? json(*context.startup.gamePreviewStartMs) : json(nullptr)},
            {"first_present", {
                {"elapsed_ms", context.startup.firstPresentMs}, {"view", context.startup.firstView},
                {"scene", context.startup.firstScene}, {"width", context.startup.firstViewport.width()},
                {"height", context.startup.firstViewport.height()}
            }}
        }},
        {"renderer", std::move(rendering)}, {"project", describeProject(context)}
    };
    if (context.startup.d3d12Shaders) {
        const auto& counts = *context.startup.d3d12Shaders;
        document["startup"]["d3d12_shaders"] = {{"prepared_hits", counts.preparedHits},
            {"writable_hits", counts.writableHits}, {"source_compile_attempts", counts.sourceCompileAttempts}};
    }
    if (context.assetCatalog) {
        const auto& catalog = *context.assetCatalog;
        document["startup"]["content_catalog"] = {
            {"discovery_ms", catalog.discoveryMs}, {"publish_ms", catalog.publishMs},
            {"cooked_assets", catalog.cookedCount}, {"total_assets", catalog.totalCount}, {"background", catalog.background}
        };
    }
    if (context.placeActorClasses) {
        document["project"]["editor_contents"]["place_actor_classes"] = *context.placeActorClasses;
    }
    auto& selection = document["capture"]["selection"] = json::array();
    auto& sceneOpens = document["capture"]["scene_opens"] = json::array();
    for (const auto& [timings, frame] : sceneOpens_) {
        sceneOpens.push_back({{"scene", timings.scene}, {"reload", timings.reload}, {"presented_frame", frame},
            {"open_ms", timings.openMs}, {"prewarm_ms", timings.prewarmMs}, {"first_present_ms", timings.firstPresentMs}});
    }
    if (context.gameTicks) {
        document["capture"]["game_ticks"] = *context.gameTicks;
    }
    if (context.viewportCaptureFrame) {
        document["capture"]["viewport_capture_frame"] = *context.viewportCaptureFrame;
    }
    for (const auto& id : context.selection) {
        selection.push_back(id.toStdString());
    }
    if (context.sceneTransformScript) {
        auto inspections = context.sceneTransformScript->describeInspections();
        if (!inspections.empty()) {
            document["capture"]["scene_transform_inspections"] = std::move(inspections);
        }
    }
    if (context.previewAsset) {
        const auto& info = context.previewInfo;
        document["asset_preview"] = {
            {"id", context.previewAsset->id}, {"path", context.previewAsset->path},
            {"kind", info.kind == EditorProjectAssetPreviewKind::Sound ? "sound"
                : info.kind == EditorProjectAssetPreviewKind::VisualEffect ? "visual-effect" : "model"},
            {"ready", info.ready}, {"animation_index", info.animationIndex}, {"animation_name", context.previewAnimationName},
            {"graphics_quality", info.graphicsQuality},
            {"lighting_profile", info.lightingProfile}, {"material_debug_view", info.materialDebugView},
            {"animation_time_seconds", info.animationTimeSeconds}, {"animation_duration_seconds", info.animationDurationSeconds},
            {"vertex_count", info.vertexCount}, {"triangle_count", info.triangleCount},
            {"material_count", info.materialCount}, {"texture_count", info.textureCount},
            {"bone_count", info.boneCount}, {"active_element_count", info.activeElementCount}
        };
        if (const auto& sound = context.previewSound; sound.cueCount > 0) {
            document["asset_preview"]["sound"] = {
                {"cue_count", sound.cueCount}, {"enabled", sound.enabled}, {"device_ready", sound.deviceReady},
                {"peak", sound.peak}, {"status", sound.status ? sound.status : ""}
            };
        }
        if (!context.previewParts.empty()) {
            auto parts = nlohmann::json::parse(context.previewParts);
            if (!parts.is_array()) throw std::runtime_error("Asset parts metrics require a JSON array.");
            document["asset_preview"]["parts"] = std::move(parts);
        }
        if (context.previewCamera) {
            document["asset_preview"]["camera"] = cameraPose(*context.previewCamera);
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
