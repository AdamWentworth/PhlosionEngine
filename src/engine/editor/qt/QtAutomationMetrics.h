#pragma once

#include "QtAssetBrowser.h"

#include "engine/editor/EditorPerformance.h"
#include "engine/editor/EditorProjectPlugin.h"
#include "engine/editor/EditorSceneTransformScript.h"
#include "engine/render/ShaderPreparationCounts.h"

#include <QSize>
#include <QString>
#include <QList>

#include <optional>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

class IRenderBackendFrame;
class Camera3D;

namespace engine::editor {
struct ProjectDescriptor;
struct WorkspaceAsset;
}

namespace engine::editor::qt {

struct StartupTimings {
    double projectOpenMs = 0.0;
    double projectRuntimeOpenMs = 0.0;
    std::optional<double> assetRuntimeOpenMs;
    double workspaceSetupMs = 0.0;
    double rendererInitMs = 0.0;
    std::optional<render::D3D12ShaderPreparationCounts> d3d12Shaders;
    double scenePrewarmMs = 0.0;
    std::optional<double> gamePreviewStartMs;
    double firstPresentMs = 0.0;
    QSize firstViewport;
    std::string firstScene;
    std::string_view firstView;
};

struct SceneOpenTimings {
    std::string scene;
    QString title;
    bool reload = false;
    double openMs = 0.0;
    double prewarmMs = 0.0;
    double firstPresentMs = 0.0;
};

struct AutomationMetricsContext {
    QSize viewport;
    bool hidden = false;
    const Camera3D& camera;
    std::string_view view;
    const StartupTimings& startup;
    const QList<QByteArray>& selection;
    const ProjectDescriptor& project;
    const IEditorProjectRuntime& runtime;
    std::string_view sceneId;
    QString gamePreview;
    std::optional<std::uint64_t> gameTicks;
    std::optional<int> viewportCaptureFrame;
    std::optional<float> fixedDelta;
    std::span<const WorkspaceAsset> assets;
    std::optional<AssetCatalogTimings> assetCatalog;
    std::optional<qsizetype> placeActorClasses;
    std::string_view requestedAsset;
    const WorkspaceAsset* previewAsset = nullptr;
    const Camera3D* previewCamera = nullptr;
    EditorProjectAssetPreviewInfo previewInfo;
    std::string_view previewAnimationName;
    EditorAssetPreviewSoundInfo previewSound;
    std::string_view previewParts;
    const EditorSceneTransformScript* sceneTransformScript = nullptr;
};

class AutomationMetrics {
public:
    AutomationMetrics(QString output, std::size_t warmupSamples);
    void add(const EditorPerformanceSample& sample, bool hasTimings);
    void addSceneOpen(const SceneOpenTimings& timings);
    void write(const IRenderBackendFrame& renderer, const AutomationMetricsContext& context) const;

private:
    struct Frame {
        EditorPerformanceSample sample;
        bool hasTimings;
    };
    struct SceneOpen {
        SceneOpenTimings timings;
        std::size_t presentedFrame;
    };

    QString output_;
    std::size_t warmupSamples_;
    std::vector<Frame> frames_;
    std::vector<SceneOpen> sceneOpens_;
};

} // namespace engine::editor::qt
