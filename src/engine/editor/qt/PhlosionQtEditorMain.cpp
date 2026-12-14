#include "engine/editor/EditorAssetBrowser.h"
#include "engine/editor/EditorAssetPlacement.h"
#include "engine/editor/EditorBuildProfile.h"
#include "engine/editor/EditorDynamicLibrary.h"
#include "engine/editor/EditorProjectCommands.h"
#include "engine/editor/EditorGamePreviewRouting.h"
#include "engine/editor/EditorGameplayReload.h"
#include "engine/editor/EditorProjectPluginContract.h"
#include "engine/editor/EditorSceneTransformScript.h"
#include "engine/editor/EditorSceneTransforms.h"
#include "engine/editor/EditorSceneView.h"
#include "engine/render/Camera3D.h"
#include "engine/render/D3D12RenderBackend.h"
#include "engine/render/FrameCapture.h"
#include "engine/render/PreparationProgress.h"
#include "engine/render/RendererPolicy.h"
#include "engine/render/ShaderCacheStorage.h"
#include "engine/render/VulkanRenderBackend.h"
#include "engine/render/WorldMaterialProfile.h"
#include "QtAssetBrowser.h"
#include "engine/editor/ModelPreviewRuntime.h"
#include "QtAssetPreview.h"
#include "QtViewportImageComparison.h"
#include "QtAutomationMetrics.h"
#include "QtCookManifest.h"
#include "QtGamePreview.h"
#include "QtScenePick.h"
#include "QtSharedProperties.h"
#include "QtFixtureLights.h"
#include "QtSceneAttachments.h"
#include "QtGroupTransform.h"
#include "QtPerformancePanel.h"
#include "QtProjectCommands.h"
#include "QtProjectPlay.h"
#include "QtProjectWindow.h"
#include "QtPlaceActors.h"
#include "QtLandscape.h"
#include "QtEditorModes.h"
#include "QtFoliage.h"
#include "QtModeling.h"
#include "QtMeshMaterial.h"
#include "QtMeshTint.h"
#include "QtMeshPaint.h"
#include "QtSceneCamera.h"
#include "QtCollisionPreview.h"
#include "QtSceneGizmo.h"
#include "QtSceneHierarchy.h"
#include "QtScenePlanReview.h"
#include "QtSceneSourceMonitor.h"

#include <glm/gtc/type_ptr.hpp>
#include <nlohmann/json.hpp>

#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QButtonGroup>
#include <QCheckBox>
#include <QCommandLineParser>
#include <QComboBox>
#include <QClipboard>
#include <QCursor>
#include <QDir>
#include <QDockWidget>
#include <QDoubleSpinBox>
#include <QDropEvent>
#include <QElapsedTimer>
#include <QEvent>
#include <QFile>
#include <QFileInfo>
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QImage>
#include <QInputDialog>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QMainWindow>
#include <QMenuBar>
#include <QMessageBox>
#include <QMimeData>
#include <QMouseEvent>
#include <QPalette>
#include <QPlainTextEdit>
#include <QPlatformSurfaceEvent>
#include <QPointer>
#include <QPushButton>
#include <QSaveFile>
#include <QScreen>
#include <QSet>
#include <QScrollArea>
#include <QShortcut>
#include <QSignalBlocker>
#include <QStandardPaths>
#include <QStackedWidget>
#include <QStatusBar>
#include <QTimer>
#include <QToolBar>
#include <QToolButton>
#include <QTreeWidget>
#include <QVBoxLayout>
#include <QWheelEvent>
#include <QWindow>

#ifdef _WIN32
#include <windows.h>
#else
#include <SDL2/SDL.h>
#include <xcb/xcb.h>
#endif

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <sstream>
#include <span>
#include <stdexcept>
#include <variant>
#include <vector>

namespace {

using namespace engine::editor;

constexpr int kReturnToProjectBrowser = 24;

using EditorClock = std::chrono::steady_clock;

double elapsedMilliseconds(EditorClock::time_point started) {
    return std::chrono::duration<double, std::milli>(EditorClock::now() - started).count();
}

struct ScheduledSceneOpen {
    int frame;
    std::string sceneId;
};

struct AssetPreviewLaunch {
    std::string asset;
    std::optional<int> animation;
    std::optional<std::string> animationName;
    std::optional<int> quality;
    std::optional<int> material;
    std::optional<int> lighting;
    std::optional<float> time;
    qt::AssetPreviewFraming framing;
    float orbitDegreesPerSecond = 0.0f;
    std::optional<float> finalZoom;
    bool includeParts = false;
    bool sound = false;
};

struct LaunchOptions {
    int frameLimit = 0;
    QSize hiddenViewport;
    std::optional<std::array<float, 3>> sceneCameraPosition;
    std::optional<std::array<float, 3>> sceneCameraTarget;
    QList<QByteArray> sceneSelection;
    bool frameSceneSelection = false;
    bool scenePlanView = false;
    bool hideSceneGuides = false;
    QString gamePreview;
    bool playGamePreview = false;
    QSize gameAspect;
    std::optional<float> fixedDelta;
    std::filesystem::path inputReplay;
    std::optional<EditorSceneTransformScript> sceneTransformScript;
    std::optional<GuardedAssetPlacementPlan> placementPlan;
    std::optional<AssetPreviewLaunch> assetPreview;
    QString metricsOutput;
    QString viewportCapture;
    QString viewportCaptureSequence;
    int viewportCaptureFrame = 0;
    int metricsWarmupSamples = 10;
    bool showPerformance = false;
    std::optional<qt::PerformanceRequest> performanceRequest;
    std::vector<ScheduledSceneOpen> sceneOpens;
    bool rebuildGameplay = false;
    QString standalonePlayId;
    bool exitAfterPlayLaunch = false;
    QString cookedCaptureOutput;
    std::optional<std::chrono::steady_clock::time_point> cookedCaptureDeadline;
    bool cookedCaptureManifest = false;
    QString cookedExportDirectory;

    bool interactive() const { return frameLimit == 0 && !exitAfterPlayLaunch; }
};

struct ProjectModuleCopies {
    std::shared_ptr<GameplayPluginCopy> gameplay;
    std::shared_ptr<GameplayPluginCopy> assetPreview;
};

void retainQtRenderers(std::vector<std::string>& renderers) {
    std::erase_if(renderers, [](const std::string& name) { return name != "d3d12" && name != "vulkan"; });
}

QString rendererName(std::string_view id) {
    if (id == "auto") {
        return QStringLiteral("Auto");
    }
    return id == "vulkan" ? QStringLiteral("Vulkan") : QStringLiteral("Direct3D 12");
}

std::array<float, 3> parseCameraPoint(const QCommandLineParser& parser, const QCommandLineOption& option) {
    const auto values = parser.value(option).split(QLatin1Char(','));
    std::array<float, 3> point{};
    const auto invalid = [&] {
        return std::runtime_error(QStringLiteral("--%1 requires three finite coordinates in x,y,z form.")
            .arg(option.names().front()).toStdString());
    };
    if (values.size() != 3) {
        throw invalid();
    }
    for (qsizetype axis = 0; axis < values.size(); ++axis) {
        bool parsed = false;
        point[axis] = values[axis].toFloat(&parsed);
        if (!parsed || !std::isfinite(point[axis])) {
            throw invalid();
        }
    }
    return point;
}

class SavedSceneRejected : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

class Project {
public:
    Project(const std::filesystem::path& descriptorPath, std::string_view requestedRenderer,
            std::string_view startupScene, bool copyModules, ProjectModuleCopies copies = {},
            bool savedRenderer = false, std::string_view rememberedScene = {},
            EditorClock::time_point start = EditorClock::now())
        : startupBegan(start), path(descriptorPath), moduleCopies_(std::move(copies)) {
        std::string error;
        std::filesystem::path scenePath;
        std::filesystem::path pluginPath;
        std::ifstream file(path, std::ios::binary);
        if (!file) {
            throw std::runtime_error("Could not open project descriptor " + path.generic_string());
        }
        std::ostringstream contents;
        contents << file.rdbuf();
        const auto projectJson = contents.str();
        if (!parseProjectDescriptor(projectJson, descriptor, &error, &assetBrowserSources)) {
            throw std::runtime_error(error);
        }
        if (!descriptor.editorPackages.empty()) {
            std::ostringstream packages;
            for (const auto& dependency : descriptor.editorPackages) {
                packages << "\n  " << dependency.id << " " << dependency.version;
            }
            throw std::runtime_error("Open this project with the legacy editor to load its Dear ImGui packages:" +
                                     packages.str());
        }
        defaultSceneId = descriptor.startupSceneId;
        const bool restoreScene = startupScene.empty() && !rememberedScene.empty();
        if (!startupScene.empty()) {
            descriptor.startupSceneId = startupScene;
        } else if (restoreScene) {
            descriptor.startupSceneId = rememberedScene;
        }
        bool sceneResolved = resolveStartupScenePath(path, descriptor, scenePath, &error);
        if (!sceneResolved && restoreScene) {
            descriptor.startupSceneId = defaultSceneId;
            sceneResolved = resolveStartupScenePath(path, descriptor, scenePath, &error);
        }
        if (!sceneResolved ||
            (!moduleCopies_.gameplay &&
             !resolveEditorPluginPath(path, descriptor, PHLOSION_EDITOR_BUILD_CONFIGURATION, pluginPath, &error))) {
            throw std::runtime_error(error);
        }
        const auto policy = engine::render::parseRendererPolicy(projectJson);
        enrolledRenderers = engine::render::availableRenderers(policy);
        retainQtRenderers(enrolledRenderers);
        if (enrolledRenderers.empty()) {
            throw std::runtime_error("The Qt editor requires a project that enrolls D3D12 or Vulkan.");
        }
        rendererPreference = requestedRenderer;
        if (savedRenderer && rendererPreference != "auto" &&
            std::ranges::find(enrolledRenderers, rendererPreference) == enrolledRenderers.end()) {
            rendererPreference = "auto";
        }
        if (rendererPreference != "auto" && rendererPreference != "d3d12" && rendererPreference != "vulkan") {
            throw std::runtime_error("Choose --renderer=auto, --renderer=d3d12, or --renderer=vulkan.");
        }
        rendererCandidates = engine::render::rendererCandidates(policy, rendererPreference);
        retainQtRenderers(rendererCandidates);
        renderer = rendererCandidates.front();
        cookAndPlay = qt::readCookAndPlayPrograms(projectJson, path);
        reviewExport = qt::readReviewExportProgram(projectJson);
        worldMaterialProfile = engine::render::loadWorldMaterialProfile(path.parent_path(), descriptor.worldMaterialProfile);
        runtime_ = createEditorProjectRuntime(library_, modulePath(pluginPath, moduleCopies_.gameplay, copyModules),
                                              PHLOSION_EDITOR_BUILD_CONFIGURATION);
        prepareScenario = library_.function<InitializeGameScenarioFn>(kInitializeGameScenarioSymbol);
        if (const auto get = library_.function<EditorSharedPropertyToolsFn>(kEditorSharedPropertyToolsSymbol)) {
            const auto* tools = get();
            if (tools && tools->available && tools->preview && tools->save) sharedProperties = tools;
        }
        if (const auto get = library_.function<EditorFixtureLightToolsFn>(kEditorFixtureLightToolsSymbol)) {
            const auto* tools = get();
            if (tools && tools->inspect && tools->preview && tools->apply) fixtureLightTools = tools;
        }
        if (const auto get = library_.function<EditorSceneAttachmentToolsFn>(kEditorSceneAttachmentToolsSymbol)) {
            const auto* tools = get();
            if (tools && tools->inspect && tools->apply) attachmentTools = tools;
        }
        inspectCollision = library_.function<InspectCollisionFn>(kInspectCollisionSymbol);
        if (const auto get = library_.function<GetSceneGameStartToolsFn>(kSceneGameStartToolsSymbol)) {
            const auto* tools = get();
            if (tools && tools->query && tools->place) sceneStarts = tools;
        }
        pickScene = library_.function<PickEditorSceneFn>(kPickEditorSceneSymbol);
        checkPlacement = library_.function<CheckEditorScenePlacementFn>(kCheckEditorScenePlacementSymbol);
        resolveSurfaceSnap = library_.function<ResolveEditorSurfaceSnapFn>(kResolveEditorSurfaceSnapSymbol);
        measureSceneMesh = library_.function<MeasureEditorSceneMeshFn>(kMeasureEditorSceneMeshSymbol);
        applySceneTransforms = library_.function<ApplyEditorSceneTransformsFn>(kApplyEditorSceneTransformsSymbol);
        previewSceneTransforms = library_.function<PreviewEditorSceneTransformsFn>(kPreviewEditorSceneTransformsSymbol);
        if (const auto repeat = library_.function<EditorSceneRepeatToolsFn>(kEditorSceneRepeatToolsSymbol)) {
            const auto* tools = repeat();
            if (tools && tools->maxCopies && tools->preview && tools->apply) repeatTools = tools;
        }
        dropSceneAsset = library_.function<DropEditorSceneAssetFn>(kDropEditorSceneAssetSymbol);
        placeActorCatalog = library_.function<EditorPlaceActorCatalogFn>(kEditorPlaceActorCatalogSymbol);
        if (const auto getTints = library_.function<EditorMeshTintToolsFn>(kEditorMeshTintToolsSymbol)) {
            const auto* tools = getTints();
            if (tools && tools->inspect && tools->apply) meshTintTools = tools;
        }
        inspectPublishedMaterials = library_.function<InspectPublishedMaterialsFn>(kInspectPublishedMaterialsSymbol);
        if (const auto getMaterials = library_.function<EditorMeshMaterialToolsFn>(kEditorMeshMaterialToolsSymbol)) {
            const auto* tools = getMaterials();
            if (tools && tools->available && tools->inspect && tools->apply) meshMaterialTools = tools;
        }
        if (const auto getSlots = library_.function<EditorMeshSlotTintToolsFn>(kEditorMeshSlotTintToolsSymbol)) {
            const auto* tools = getSlots();
            if (tools && tools->inspect && tools->apply) meshSlotTintTools = tools;
        }
        if (const auto meshPaint = library_.function<EditorMeshPaintToolsFn>(kEditorMeshPaintToolsSymbol)) {
            meshPaintTools = meshPaint();
        }
        if (const auto modeling = library_.function<EditorModelingToolsFn>(kEditorModelingToolsSymbol)) {
            modelingTools = modeling();
        }
        if (const auto foliage = library_.function<EditorFoliageToolsFn>(kEditorFoliageToolsSymbol)) {
            foliageTools = foliage();
        }
        if (const auto landscape = library_.function<EditorLandscapeToolsFn>(kEditorLandscapeToolsSymbol)) {
            landscapeTools = landscape();
        }
        landscapeMaterialName = library_.function<EditorLandscapeMaterialNameFn>(kEditorLandscapeMaterialNameSymbol);
        landscapeProjectMaterials = library_.function<EditorLandscapeProjectMaterialsFn>(kEditorLandscapeProjectMaterialsSymbol);
        landscapeMaterialStack = library_.function<EditorLandscapeMaterialStackFn>(kEditorLandscapeMaterialStackSymbol);
        const auto palettes = library_.function<EditorLandscapePaintToolsFn>(kEditorLandscapePaletteToolsSymbol);
        if (const auto paint = palettes ? palettes : library_.function<EditorLandscapePaintToolsFn>(kEditorLandscapePaintToolsSymbol)) {
            const auto* tools = paint();
            if (tools && tools->describe && tools->apply) {
                landscapePaintTools = tools;
                landscapePalettes = palettes != nullptr;
            }
        }
        sceneParent_ = library_.function<EditorSceneParentFn>(kEditorSceneParentSymbol);
        describeParts_ = library_.function<DescribeEditorAssetPartsFn>(kDescribeEditorAssetPartsSymbol);
        partImage_ = library_.function<EditorAssetPartImageFn>(kEditorAssetPartImageSymbol);
        describeAssetBrowser = library_.function<DescribeEditorAssetBrowserFn>(kDescribeEditorAssetBrowserSymbol);
        refreshStaticImport = library_.function<RefreshStaticImportFn>(kRefreshStaticImportSymbol);
        if (const auto getGameInput = library_.function<EditorSdlGameInputFn>(kEditorSdlGameInputSymbol)) {
            sdlGameInput_ = getGameInput();
            if (!validateEditorSdlGameInput(sdlGameInput_, error)) {
                throw std::runtime_error(error);
            }
        }
        if (const auto getSceneView = library_.function<EditorSceneViewFn>(kEditorSceneViewSymbol)) {
            sceneView_ = getSceneView();
            if (!validEditorSceneView(sceneView_)) {
                throw std::runtime_error("The editor plugin's optional scene view contract is incompatible.");
            }
        }
        if (const auto getProjection = library_.function<EditorSceneProjectionToolsFn>(kEditorSceneProjectionToolsSymbol)) {
            projectionTools = getProjection();
        }
        if (const auto getActorTools = library_.function<EditorSceneActorToolsFn>(kEditorSceneActorToolsSymbol))
            actorTools = getActorTools();
        actorInspector = library_.function<EditorSceneInspectorFn>(kEditorSceneInspectorSymbol);
        actorPrefab = library_.function<EditorSceneActorPrefabFn>(kEditorSceneActorPrefabSymbol);
        if (const auto getAuthoring = library_.function<EditorSceneActorAuthoringFn>(kEditorSceneActorAuthoringSymbol))
            actorAuthoring = getAuthoring();
        descriptorPath_ = path.generic_string();
        projectRoot_ = path.parent_path().generic_string();
        scenePath_ = scenePath.generic_string();
        const EditorProjectOpenContext context{
            .descriptor = &descriptor,
            .descriptorPath = descriptorPath_.c_str(),
            .projectRoot = projectRoot_.c_str(),
            .startupScenePath = scenePath_.c_str()
        };
        const auto startupDescriptor = std::ranges::find(descriptor.scenes, descriptor.startupSceneId, &ProjectScene::sceneId);
        std::filesystem::path authoredPath;
        if (startupDescriptor != descriptor.scenes.end() && resolveAuthoredScenePath(path, *startupDescriptor, authoredPath)) {
            loadedSceneSource = qt::snapshotSceneSource(authoredPath);
        }
        const auto sceneOpenFailure = [&](std::string_view fallback) {
            const auto message = error.empty() ? std::string(fallback) : error;
            if (restoreScene && descriptor.startupSceneId != defaultSceneId) {
                throw SavedSceneRejected(message);
            }
            throw std::runtime_error("Could not open scene " + descriptor.startupSceneId + ". " + message);
        };
        const auto runtimeStarted = EditorClock::now();
        if (!runtime_->open(context, &error)) {
            sceneOpenFailure("The editor plugin could not open the project scene.");
        }
        startup.projectRuntimeOpenMs = elapsedMilliseconds(runtimeStarted);
        if (!descriptor.assetPreviewPlugin.library.empty()) {
            auto previewDescriptor = descriptor;
            previewDescriptor.editorPlugin = descriptor.assetPreviewPlugin;
            std::filesystem::path previewPath;
            if (!moduleCopies_.assetPreview &&
                !resolveEditorPluginPath(path, previewDescriptor, PHLOSION_EDITOR_BUILD_CONFIGURATION, previewPath, &error)) {
                throw std::runtime_error(error);
            }
            assetRuntime_ = createEditorProjectRuntime(assetLibrary_, modulePath(previewPath, moduleCopies_.assetPreview, copyModules),
                                                       PHLOSION_EDITOR_BUILD_CONFIGURATION);
            const auto previewStarted = EditorClock::now();
            if (!assetRuntime_->open(context, &error)) {
                sceneOpenFailure("The asset-preview plugin could not open the project.");
            }
            startup.assetRuntimeOpenMs = elapsedMilliseconds(previewStarted);
        }
        startup.projectOpenMs = elapsedMilliseconds(startupBegan);
    }

    void releaseRuntimes() {
        describeParts_ = nullptr;
        partImage_ = nullptr;
        sceneParent_ = nullptr;
        sceneView_ = nullptr;
        sdlGameInput_ = nullptr;
        importedModelPreview_.reset();
        assetRuntime_.reset();
        runtime_.reset();
    }

    IEditorProjectRuntime& runtime() { return *runtime_; }
    QByteArray sceneParent(const char* id) const {
        return sceneParent_ ? QByteArray(sceneParent_(runtime_.get(), id)) : QByteArray{};
    }
    bool supportsAssetParts() const { return describeParts_ != nullptr; }
    std::string describeAssetParts(const WorkspaceAsset& asset) const {
        std::string records;
        if (describeParts_) describeParts_(runtime_.get(), asset.id.c_str(), &records);
        return records;
    }
    EditorAssetPartImage assetPartImage(const char* id, const char* key) const {
        return partImage_ ? partImage_(runtime_.get(), id, key) : EditorAssetPartImage{};
    }
    const EditorSdlGameInputExtension* sdlGameInput() const { return sdlGameInput_; }
    const ProjectModuleCopies& moduleCopies() const { return moduleCopies_; }
    IEditorProjectRuntime& assetPreviewProvider(const WorkspaceAsset& asset) {
        if (!asset.projectRuntimeAsset && asset.typeName == "Static Mesh") {
            if (!importedModelPreview_) {
                auto preview = std::make_unique<ModelPreviewRuntime>();
                std::string error;
                if (!preview->open({}, &error)) throw std::runtime_error(error);
                importedModelPreview_ = std::move(preview);
            }
            return *importedModelPreview_;
        }
        return asset.projectRuntimeAsset || !assetRuntime_ ? *runtime_ : *assetRuntime_;
    }
    EditorAssetPreviewSoundFn assetPreviewSoundProvider(const IEditorProjectRuntime& preview) const {
        if (&preview == importedModelPreview_.get()) return nullptr;
        const auto& library = &preview == runtime_.get() ? library_ : assetLibrary_;
        return library.function<EditorAssetPreviewSoundFn>(kEditorAssetPreviewSoundSymbol);
    }

    EditorSceneCameraPose beginSceneView() {
        EditorSceneCameraPose pose;
        if (sceneView_ && sceneView_->beginSceneView(runtime_.get(), &pose)) {
            return pose;
        }
        return {};
    }

    std::optional<EditorSceneWorldBounds> worldBounds(const char* stableId) const {
        EditorSceneWorldBounds bounds;
        if (stableId && sceneView_ && sceneView_->worldBounds && sceneView_->worldBounds(runtime_.get(), stableId, &bounds)) {
            return bounds;
        }
        return std::nullopt;
    }

    bool openScene(const ProjectScene& scene, std::string& error) {
        std::filesystem::path environmentPath;
        std::filesystem::path authoredPath;
        if (!resolveScenePath(path, descriptor, scene, environmentPath, &error) ||
            !resolveAuthoredScenePath(path, scene, authoredPath, &error)) {
            return false;
        }
        const auto environment = std::ranges::find(descriptor.environments, scene.environmentAssetId, &ProjectEnvironment::assetId);
        if (environment == descriptor.environments.end()) {
            error = "Unknown scene environment " + scene.environmentAssetId;
            return false;
        }
        const auto environmentFile = environmentPath.generic_string();
        const auto authoredFile = authoredPath.generic_string();
        const auto runtimeFile = scene.runtimePath.generic_string();
        const EditorProjectSceneContext context{
            .sceneId = scene.sceneId.c_str(),
            .displayName = scene.displayName.c_str(),
            .environmentAssetId = scene.environmentAssetId.c_str(),
            .environmentKind = environment->kind.c_str(),
            .environmentPath = environmentFile.c_str(),
            .authoredScenePath = authoredFile.c_str(),
            .runtimePath = runtimeFile.c_str(),
            .status = scene.status.c_str()
        };
        auto source = qt::snapshotSceneSource(authoredPath);
        if (!runtime_->openScene(context, &error)) {
            return false;
        }
        loadedSceneSource = std::move(source);
        return true;
    }

    const EditorClock::time_point startupBegan;
    qt::StartupTimings startup;
    ProjectDescriptor descriptor;
    AssetBrowserSources assetBrowserSources;
    std::string defaultSceneId;
    std::filesystem::path path;
    std::vector<std::string> enrolledRenderers;
    std::vector<std::string> rendererCandidates;
    std::string rendererPreference;
    std::string renderer;
    engine::render::WorldMaterialProfile worldMaterialProfile;
    std::optional<qt::CookAndPlayPrograms> cookAndPlay;
    std::optional<qt::ReviewExportProgram> reviewExport;
    qt::SceneSourceVersion loadedSceneSource;
    InitializeGameScenarioFn prepareScenario = nullptr;
    const EditorSharedPropertyTools* sharedProperties = nullptr;
    const EditorFixtureLightTools* fixtureLightTools = nullptr;
    const EditorSceneAttachmentTools* attachmentTools = nullptr;
    InspectCollisionFn inspectCollision = nullptr;
    const SceneGameStartTools* sceneStarts = nullptr;
    PickEditorSceneFn pickScene = nullptr;
    CheckEditorScenePlacementFn checkPlacement = nullptr;
    ResolveEditorSurfaceSnapFn resolveSurfaceSnap = nullptr;
    MeasureEditorSceneMeshFn measureSceneMesh = nullptr;
    ApplyEditorSceneTransformsFn applySceneTransforms = nullptr;
    PreviewEditorSceneTransformsFn previewSceneTransforms = nullptr;
    const EditorSceneRepeatTools* repeatTools = nullptr;
    DropEditorSceneAssetFn dropSceneAsset = nullptr;
    EditorPlaceActorCatalogFn placeActorCatalog = nullptr;
    const EditorLandscapeTools* landscapeTools = nullptr;
    EditorLandscapeMaterialNameFn landscapeMaterialName = nullptr;
    EditorLandscapeProjectMaterialsFn landscapeProjectMaterials = nullptr;
    EditorLandscapeMaterialStackFn landscapeMaterialStack = nullptr;
    const EditorLandscapePaintTools* landscapePaintTools = nullptr;
    bool landscapePalettes = false;
    const EditorSceneProjectionTools* projectionTools = nullptr;
    const EditorFoliageTools* foliageTools = nullptr;
    const EditorModelingTools* modelingTools = nullptr;
    InspectPublishedMaterialsFn inspectPublishedMaterials = nullptr;
    const EditorMeshMaterialTools* meshMaterialTools = nullptr;
    const EditorMeshSlotTintTools* meshSlotTintTools = nullptr;
    const EditorMeshTintTools* meshTintTools = nullptr;
    const EditorMeshPaintTools* meshPaintTools = nullptr;
    DescribeEditorAssetBrowserFn describeAssetBrowser = nullptr;
    RefreshStaticImportFn refreshStaticImport = nullptr;
    const EditorSceneActorTools* actorTools = nullptr;
    EditorSceneInspectorFn actorInspector = nullptr;
    EditorSceneActorPrefabFn actorPrefab = nullptr;
    const EditorSceneActorAuthoring* actorAuthoring = nullptr;

private:
    static const std::filesystem::path& modulePath(const std::filesystem::path& original,
                                                  std::shared_ptr<GameplayPluginCopy>& version, bool copy) {
        if (!version && copy) {
            std::string error;
            version = GameplayPluginCopy::create(original, error);
            if (!version) {
                throw std::runtime_error(error);
            }
        }
        return version ? version->path() : original;
    }

    ProjectModuleCopies moduleCopies_;
    DynamicLibrary library_;
    DynamicLibrary assetLibrary_;
    const EditorSceneViewExtension* sceneView_ = nullptr;
    EditorSceneParentFn sceneParent_ = nullptr;
    DescribeEditorAssetPartsFn describeParts_ = nullptr;
    EditorAssetPartImageFn partImage_ = nullptr;
    const EditorSdlGameInputExtension* sdlGameInput_ = nullptr;
    std::string descriptorPath_;
    std::string projectRoot_;
    std::string scenePath_;
    EditorProjectRuntimePtr runtime_{nullptr, nullptr};
    EditorProjectRuntimePtr assetRuntime_{nullptr, nullptr};
    std::unique_ptr<ModelPreviewRuntime> importedModelPreview_;
};

struct TransformChannel {
    const char* label;
    std::uint32_t capability;
    std::array<float, 3> EditorProjectLayoutObject::*value;
    std::array<float, 3> SceneTransform::*edit;
    double minimum;
    double step;
};

constexpr auto kTransformLimit = static_cast<double>(std::numeric_limits<float>::max());
constexpr std::array kTransformChannels{
    TransformChannel{"Translation", EditorProjectLayoutTranslate, &EditorProjectLayoutObject::translation,
                     &SceneTransform::translation, -kTransformLimit, 0.1},
    TransformChannel{"Rotation", EditorProjectLayoutRotate, &EditorProjectLayoutObject::rotationDegrees,
                     &SceneTransform::rotationDegrees, -kTransformLimit, 1.0},
    TransformChannel{"Scale", EditorProjectLayoutScale, &EditorProjectLayoutObject::scale,
                     &SceneTransform::scale, 0.000001, 0.1},
};

struct TransformToolControl {
    qt::TransformTool tool;
    Qt::Key key;
    const char* label;
    const char* hint;
};

constexpr std::array kTransformTools{
    TransformToolControl{qt::TransformTool::Move, Qt::Key_W, "Move", "Drag an arrow or the center to move the object."},
    TransformToolControl{qt::TransformTool::Rotate, Qt::Key_E, "Rotate", "Drag a colored ring to rotate around its axis."},
    TransformToolControl{qt::TransformTool::Scale, Qt::Key_R, "Scale", "Drag a square handle or the center to scale the object."},
};

QString objectDisplayName(const EditorProjectLayoutObject& object) {
    return QString::fromUtf8(object.displayName ? object.displayName : object.stableId);
}

class SceneObjectInspector final : public QWidget {
    struct Section {
        QWidget* container;
        QToolButton* heading;
        QFormLayout* form;
    };

public:
    explicit SceneObjectInspector(QWidget* parent) : QWidget(parent) {
        auto* layout = new QVBoxLayout(this);
        object_ = textLabel(this);
        auto font = object_->font();
        font.setBold(true);
        object_->setFont(font);
        layout->addWidget(object_);
        type_ = textLabel(this);
        layout->addWidget(type_);
        summary_ = textLabel(this);
        layout->addWidget(summary_);
        sharedProperties_ = new QPushButton(QStringLiteral("Edit Shared Properties…"), this);
        sharedProperties_->setToolTip(QStringLiteral("Review one Inspector field across the selection."));
        sharedProperties_->hide();
        layout->addWidget(sharedProperties_);

        actor_ = addSection(*layout, QStringLiteral("Actor"));
        name_ = new QLineEdit(this);
        name_->setAccessibleName(QStringLiteral("Object name"));
        name_->setToolTip(QStringLiteral("Press Enter to save the object name."));
        actor_.form->addRow(QStringLiteral("Name"), name_);
        folder_ = new QLineEdit(this);
        folder_->setAccessibleName(QStringLiteral("Hierarchy folder"));
        folder_->setPlaceholderText(QStringLiteral("Scene root"));
        folder_->setToolTip(QStringLiteral("Separate folder names with / and press Enter to move the object."));
        actor_.form->addRow(QStringLiteral("Folder"), folder_);
        enabled_ = new QCheckBox(QStringLiteral("Enabled in Scene"), this);
        actor_.form->addRow(enabled_);

        detailPanel_ = new QWidget(this);
        detailLayout_ = new QVBoxLayout(detailPanel_);
        detailLayout_->setContentsMargins(0, 0, 0, 0);
        cameraView_ = new QPushButton(this);
        detailLayout_->addWidget(cameraView_);
        prefabDefaults_ = new QPushButton(detailPanel_);
        detailLayout_->addWidget(prefabDefaults_);
        resetOverrides_ = new QPushButton(QStringLiteral("Reset Instance Overrides"), detailPanel_);
        resetOverrides_->setToolTip(QStringLiteral("Restore all overridden fields to their prefab defaults. Undo restores the overrides."));
        detailLayout_->addWidget(resetOverrides_);
        prefabDefaults_->hide();
        resetOverrides_->hide();
        actorLinks_ = new QPushButton(QStringLiteral("Edit Actor Links…"), detailPanel_);
        saveActorPrefab_ = new QPushButton(QStringLiteral("Save Actor as Prefab…"), detailPanel_);
        meshMaterial_ = new QPushButton(QStringLiteral("Assign Material…"), detailPanel_);
        meshMaterial_->setObjectName(QStringLiteral("assignMaterial"));
        meshMaterial_->setToolTip(QStringLiteral("Use another material or base color map on one imported slot."));
        detailLayout_->addWidget(meshMaterial_);
        meshMaterial_->hide();
        meshTint_ = new QPushButton(detailPanel_);
        sameMesh_ = new QPushButton(detailPanel_);
        detailLayout_->addWidget(meshTint_);
        detailLayout_->addWidget(sameMesh_);
        meshTint_->hide();
        sameMesh_->hide();
        detailLayout_->addWidget(actorLinks_);
        detailLayout_->addWidget(saveActorPrefab_);
        showActorAuthoring(false);
        componentPicker_ = new QComboBox(detailPanel_);
        componentPicker_->setAccessibleName(QStringLiteral("Inspector component"));
        componentPicker_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        componentPicker_->setMinimumContentsLength(18);
        connect(componentPicker_, &QComboBox::currentIndexChanged, this, [this](int index) {
            if (index > 0 && static_cast<std::size_t>(index) <= detailSections_.size())
                detailSections_[index - 1].heading->setChecked(true);
            filterDetails();
        });
        detailLayout_->addWidget(componentPicker_);
        detailSearch_ = new QLineEdit(detailPanel_);
        detailSearch_->setAccessibleName(QStringLiteral("Filter Inspector properties"));
        detailSearch_->setPlaceholderText(QStringLiteral("Filter properties"));
        detailSearch_->setClearButtonEnabled(true);
        detailSearch_->hide();
        connect(detailSearch_, &QLineEdit::textChanged, this, [this] { filterDetails(); });
        detailLayout_->addWidget(detailSearch_);
        noDetailMatches_ = new QLabel(QStringLiteral("No matching properties"), detailPanel_);
        noDetailMatches_->hide();
        detailLayout_->addWidget(noDetailMatches_);
        layout->addWidget(detailPanel_);

        transform_ = addSection(*layout, QStringLiteral("Transform"));
        const std::array axes{QStringLiteral("X"), QStringLiteral("Y"), QStringLiteral("Z")};
        for (std::size_t channel = 0; channel < kTransformChannels.size(); ++channel) {
            const auto& definition = kTransformChannels[channel];
            const auto name = QString::fromLatin1(definition.label);
            const auto title = definition.capability == EditorProjectLayoutRotate
                ? name + QStringLiteral(" (degrees)") : name;
            transform_.form->addRow(new QLabel(title, this));
            auto* vector = new QHBoxLayout;
            vector->setSpacing(4);
            for (std::size_t axis = 0; axis < axes.size(); ++axis) {
                vector->addWidget(new QLabel(axes[axis], this));
                auto* field = new QDoubleSpinBox(this);
                field->setDecimals(6);
                field->setRange(definition.minimum, kTransformLimit);
                field->setSingleStep(definition.step);
                field->setKeyboardTracking(false);
                field->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
                field->setAccessibleName(QStringLiteral("%1 %2").arg(name, axes[axis]));
                vector->addWidget(field, 1);
                fields_[channel][axis] = field;
            }
            transform_.form->addRow(vector);
        }
        reset_ = new QPushButton(this);
        transform_.form->addRow(reset_);

        source_ = addSection(*layout, QStringLiteral("Source"));
        sourceFolder_ = textLabel(this);
        source_.form->addRow(QStringLiteral("Folder"), sourceFolder_);
        sourceAsset_ = textLabel(this);
        sourceAsset_->setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard);
        source_.form->addRow(QStringLiteral("Asset"), sourceAsset_);
        browseAsset_ = new QPushButton(QStringLiteral("Browse Source Asset"), this);
        source_.form->addRow(browseAsset_);
        sourceReason_ = textLabel(this);
        source_.form->addRow(sourceReason_);
        layout->addStretch();
        showObject({.capabilities = 0u});
        showActorDetails({}, {}, false, false, false);
    }

    QDoubleSpinBox* field(std::size_t channel, std::size_t axis) const { return fields_[channel][axis]; }
    QPushButton* sharedPropertiesButton() const { return sharedProperties_; }
    QPushButton* resetButton() const { return reset_; }
    QPushButton* browseAssetButton() const { return browseAsset_; }
    QLineEdit* nameField() const { return name_; }
    QLineEdit* folderField() const { return folder_; }
    QCheckBox* enabledField() const { return enabled_; }
    QPushButton* cameraViewButton() const { return cameraView_; }
    QPushButton* prefabDefaultsButton() const { return prefabDefaults_; }
    QPushButton* resetOverridesButton() const { return resetOverrides_; }
    QPushButton* meshMaterialButton() const { return meshMaterial_; }
    QPushButton* meshTintButton() const { return meshTint_; }
    QPushButton* sameMeshButton() const { return sameMesh_; }
    QPushButton* actorLinksButton() const { return actorLinks_; }
    QPushButton* saveActorPrefabButton() const { return saveActorPrefab_; }
    void showActorAuthoring(bool links,bool prefab=false) {
        actorLinks_->setVisible(links);
        saveActorPrefab_->setVisible(prefab);
        actorAuthoringVisible_=links||prefab;
    }

    void showPrefab(const QByteArray& target, const QString& name, bool defaults, bool hasOverrides) {
        prefabDefaults_->setText(defaults
            ? QStringLiteral("Back to Placed Actor")
            : QStringLiteral("Open %1 Prefab Defaults").arg(name));
        prefabDefaults_->setVisible(!target.isEmpty());
        resetOverrides_->setVisible(!target.isEmpty() && !defaults && hasOverrides);
        if (defaults) {
            actor_.container->hide();
            transform_.container->hide();
            source_.container->hide();
        }
    }
    std::function<void(const QByteArray&, EditorProjectCommandValue)> actorFieldChanged;

    void showActorDetails(const QByteArray& actor, const ActorDetails& details,
                          bool editable, bool camera, bool viewing) {
        const auto& fields = details.fields;
        const bool showCamera = camera || viewing;
        cameraView_->setText(viewing ? QStringLiteral("Stop Viewing Camera") : QStringLiteral("View Through Camera"));
        cameraView_->setVisible(showCamera);
        const auto title = !details.category.empty() ? QString::fromStdString(details.category) :
            showCamera ? QStringLiteral("Camera") : QStringLiteral("Properties");
        detailPanel_->setVisible(showCamera || !fields.empty() || actorAuthoringVisible_ ||
                                 !meshTint_->isHidden() || !meshMaterial_->isHidden());
        const auto sameField = [](const ActorInspectorField& old, const ActorInspectorField& current) {
            return old.id == current.id && old.name == current.name && old.description == current.description &&
                old.kind == current.kind && old.section == current.section && old.readOnly == current.readOnly;
        };
        if (actor != detailActor_ || title != detailTitle_ || editable != detailEditable_ ||
            !std::ranges::equal(detailFields_, fields, sameField)) {
            if (detailActor_ != actor) {
                const QSignalBlocker blockSearch(detailSearch_);
                detailSearch_->clear();
            }
            detailActor_ = actor;
            detailTitle_ = title;
            detailEditable_ = editable;
            detailFields_ = fields;
            detailWidgets_.clear();
            for (auto& group : detailSections_) delete group.container;
            detailSections_.clear();
            const QSignalBlocker blockPicker(componentPicker_);
            componentPicker_->clear();
            componentPicker_->addItem(QStringLiteral("All components"));
            std::map<QString, std::size_t> forms;
            for (const auto& field : fields) {
                const auto section = field.section.empty() ? title : QString::fromStdString(field.section);
                const auto [group, created] = forms.try_emplace(section, detailSections_.size());
                if (created) {
                    auto controls = addSection(*detailLayout_, section);
                    controls.form->setRowWrapPolicy(QFormLayout::WrapLongRows);
                    detailSections_.push_back(controls);
                    componentPicker_->addItem(section);
                }
                const auto id = QByteArray::fromStdString(field.id);
                QWidget* input = nullptr;
                if (!editable || field.readOnly) {
                    auto* value = textLabel(this);
                    value->setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard);
                    input = value;
                } else if (field.kind == EditorProjectCommandFieldKind::Boolean) {
                    auto* check = new QCheckBox(this);
                    connect(check, &QCheckBox::toggled, this, [this, actor, id](bool value) {
                        if (actorFieldChanged) actorFieldChanged(actor, {.id = id.constData(), .booleanValue = value});
                    });
                    input = check;
                } else {
                    auto* spin = new QDoubleSpinBox(this);
                    spin->setDecimals(4);
                    spin->setKeyboardTracking(false);
                    connect(spin, &QDoubleSpinBox::valueChanged, this, [this, actor, id](double value) {
                        if (actorFieldChanged) actorFieldChanged(actor, {.id = id.constData(), .floatValue = static_cast<float>(value)});
                    });
                    input = spin;
                }
                const auto label = QString::fromStdString(field.name);
                input->setAccessibleName(label);
                input->setToolTip(QString::fromStdString(field.description));
                detailSections_[group->second].form->addRow(label, input);
                detailWidgets_.push_back({input, group->second,
                    label + QStringLiteral(" ") + section + QStringLiteral(" ") +
                    QString::fromStdString(field.id + " " + field.description)});
            }
            componentPicker_->setVisible(detailSections_.size() > 1);
            detailSearch_->setVisible(detailSections_.size() > 1 && fields.size() > 20);
            filterDetails();
        }
        for (std::size_t i = 0; i < fields.size(); ++i) {
            auto* input = detailWidgets_[i].widget;
            const auto& field = fields[i];
            const QSignalBlocker block(input);
            if (auto* value = qobject_cast<QLabel*>(input)) {
                const auto setting = field.textValue ? QString::fromStdString(*field.textValue) :
                    field.kind == EditorProjectCommandFieldKind::Boolean
                        ? (field.defaultBoolean ? QStringLiteral("Yes") : QStringLiteral("No"))
                        : QString::number(field.defaultFloat, 'g', 6);
                value->setText(setting);
                value->setToolTip(setting);
            } else if (auto* check = qobject_cast<QCheckBox*>(input)) {
                check->setChecked(field.defaultBoolean);
            } else if (auto* spin = qobject_cast<QDoubleSpinBox*>(input)) {
                spin->setRange(field.minimum, field.maximum);
                spin->setSingleStep(field.step);
                spin->setValue(field.defaultFloat);
            }
        }
    }

    void showObject(const EditorProjectLayoutObject& object, qsizetype selectedCount = 0,
                    std::optional<Qt::CheckState> groupEnabled = std::nullopt) {
        const bool multiple = selectedCount > 1;
        const bool single = !multiple && object.stableId;
        const auto label = multiple ? QStringLiteral("%1 objects selected").arg(selectedCount)
            : single ? objectDisplayName(object) : QStringLiteral("Select an object");
        object_->setText(label);
        type_->setText(single ? QString::fromUtf8(object.typeName) : QString{});
        type_->setVisible(!type_->text().isEmpty());
        summary_->setText(single ? QString::fromUtf8(object.inspectorSummary) : QString{});
        summary_->setVisible(!summary_->text().isEmpty());

        const bool canRename = (object.capabilities & EditorProjectLayoutRename) != 0;
        actor_.form->setRowVisible(name_, canRename);
        name_->setText(canRename ? label : QString{});
        const bool canReparent = (object.capabilities & EditorProjectLayoutReparent) != 0;
        actor_.form->setRowVisible(folder_, canReparent);
        folder_->setText(canReparent ? QString::fromUtf8(object.categoryPath) : QString{});
        const bool showEnabled = multiple ? groupEnabled.has_value() : (object.capabilities & EditorProjectLayoutSuppress) != 0;
        actor_.form->setRowVisible(enabled_, showEnabled);
        const auto enabledState = groupEnabled.value_or(object.suppressed ? Qt::Unchecked : Qt::Checked);
        {
            const QSignalBlocker block(enabled_);
            enabled_->setTristate(enabledState == Qt::PartiallyChecked);
            enabled_->setCheckState(enabledState);
        }
        actor_.container->setVisible(canRename || canReparent || showEnabled);

        const bool showTransform = single &&
            (object.viewportMask != EditorProjectLayoutViewportNone || object.coordinateSystem ||
             (object.capabilities & (EditorProjectLayoutTranslate | EditorProjectLayoutRotate | EditorProjectLayoutScale)));
        transform_.container->setVisible(showTransform);
        transform_.heading->setToolTip(QString::fromUtf8(object.coordinateSystem));
        reset_->setText(QString::fromUtf8(object.resetLabel ? object.resetLabel : "Reset Transform"));
        transform_.form->setRowVisible(reset_, (object.capabilities & EditorProjectLayoutReset) != 0);
        reset_->setEnabled(object.hasOverride);
        for (std::size_t channel = 0; channel < fields_.size(); ++channel) {
            const auto& definition = kTransformChannels[channel];
            const auto& values = object.*definition.value;
            for (std::size_t axis = 0; axis < values.size(); ++axis) {
                auto* field = fields_[channel][axis];
                const QSignalBlocker block(field);
                field->setValue(values[axis]);
                const bool editable = definition.capability == EditorProjectLayoutTranslate
                    ? editorProjectLayoutCanTranslateAxis(object.capabilities, axis)
                    : (object.capabilities & definition.capability) != 0;
                field->setToolTip(field->text());
                field->setReadOnly(!editable);
                field->setButtonSymbols(editable ? QAbstractSpinBox::UpDownArrows : QAbstractSpinBox::NoButtons);
            }
        }

        const auto folder = QString::fromUtf8(object.categoryPath);
        const auto asset = QString::fromUtf8(object.prefabAssetId);
        const auto reason = QString::fromUtf8(object.reason);
        const bool showFolder = single && !canReparent && !folder.isEmpty();
        const bool showAsset = single && !asset.isEmpty();
        const bool showReason = single && !reason.isEmpty() && reason != summary_->text();
        sourceFolder_->setText(folder);
        sourceAsset_->setText(asset);
        sourceReason_->setText(reason);
        source_.form->setRowVisible(sourceFolder_, showFolder);
        source_.form->setRowVisible(sourceAsset_, showAsset);
        source_.form->setRowVisible(browseAsset_, showAsset);
        source_.form->setRowVisible(sourceReason_, showReason);
        source_.container->setVisible(showFolder || showAsset || showReason);
    }

private:
    static QLabel* textLabel(QWidget* parent) {
        auto* label = new QLabel(parent);
        label->setTextFormat(Qt::PlainText);
        label->setWordWrap(true);
        label->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        return label;
    }

    Section addSection(QVBoxLayout& layout, const QString& title) {
        auto* container = new QWidget(this);
        auto* box = new QVBoxLayout(container);
        box->setContentsMargins(0, 0, 0, 0);
        auto* heading = new QToolButton(container);
        heading->setText(title);
        heading->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        heading->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        heading->setCheckable(true);
        heading->setChecked(true);
        heading->setArrowType(Qt::DownArrow);
        box->addWidget(heading);
        auto* content = new QWidget(container);
        auto* form = new QFormLayout(content);
        form->setContentsMargins(4, 0, 4, 4);
        form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
        box->addWidget(content);
        connect(heading, &QToolButton::toggled, content, [heading, content](bool expanded) {
            heading->setArrowType(expanded ? Qt::DownArrow : Qt::RightArrow);
            content->setVisible(expanded);
        });
        layout.addWidget(container);
        return {container, heading, form};
    }

    void filterDetails() {
        const auto query = detailSearch_->text().trimmed();
        const int component = componentPicker_->currentIndex() - 1;
        std::vector<bool> hasMatches(detailSections_.size());
        for (const auto& item : detailWidgets_) {
            const bool match = (component < 0 || item.section == static_cast<std::size_t>(component)) &&
                (query.isEmpty() || item.searchText.contains(query, Qt::CaseInsensitive));
            const auto& section = detailSections_[item.section];
            section.form->setRowVisible(item.widget, match);
            if (match) hasMatches[item.section] = true;
        }
        for (std::size_t i = 0; i < detailSections_.size(); ++i) {
            auto& section = detailSections_[i];
            section.container->setVisible(hasMatches[i]);
            if (hasMatches[i] && !query.isEmpty()) section.heading->setChecked(true);
        }
        noDetailMatches_->setVisible(!query.isEmpty() && std::ranges::none_of(hasMatches, [](bool match) { return match; }));
    }

    struct DetailWidget {
        QWidget* widget;
        std::size_t section;
        QString searchText;
    };

    Section actor_{}, transform_{}, source_{};
    QWidget* detailPanel_ = nullptr;
    QVBoxLayout* detailLayout_ = nullptr;
    QComboBox* componentPicker_ = nullptr;
    QLineEdit* detailSearch_ = nullptr;
    QLabel* noDetailMatches_ = nullptr;
    std::vector<Section> detailSections_;
    QLabel* object_ = nullptr;
    QLabel* type_ = nullptr;
    QPushButton* sharedProperties_ = nullptr;
    QLabel* summary_ = nullptr;
    QLineEdit* name_ = nullptr;
    QLineEdit* folder_ = nullptr;
    QCheckBox* enabled_ = nullptr;
    QPushButton* reset_ = nullptr;
    QPushButton* browseAsset_ = nullptr;
    QPushButton* cameraView_ = nullptr;
    QPushButton* prefabDefaults_ = nullptr;
    QPushButton* resetOverrides_ = nullptr;
    QPushButton* meshMaterial_ = nullptr;
    QPushButton* meshTint_ = nullptr;
    QPushButton* sameMesh_ = nullptr;
    QPushButton* actorLinks_ = nullptr;
    QPushButton* saveActorPrefab_ = nullptr;
    QLabel* sourceFolder_ = nullptr;
    QLabel* sourceAsset_ = nullptr;
    QLabel* sourceReason_ = nullptr;
    QByteArray detailActor_;
    QString detailTitle_;
    bool detailEditable_ = false;
    bool actorAuthoringVisible_ = false;
    std::vector<ActorInspectorField> detailFields_;
    std::vector<DetailWidget> detailWidgets_;
    std::array<std::array<QDoubleSpinBox*, 3>, kTransformChannels.size()> fields_{};
};

#ifdef __linux__
void sizeHiddenViewport(WId id, const QSize& size) {
    const auto* x11 = qGuiApp->nativeInterface<QNativeInterface::QX11Application>();
    if (!x11) {
        throw std::runtime_error("The Linux editor requires the Qt xcb platform for Vulkan.");
    }
    auto* connection = x11->connection();
    const auto window = static_cast<xcb_window_t>(id);
    const auto currentSize = [&] {
        const auto cookie = xcb_get_geometry(connection, window);
        const std::unique_ptr<xcb_get_geometry_reply_t, decltype(&std::free)> geometry(
            xcb_get_geometry_reply(connection, cookie, nullptr), &std::free);
        if (!geometry) {
            throw std::runtime_error("Could not read the hidden Qt viewport size.");
        }
        return QSize(geometry->width, geometry->height);
    };
    if (currentSize() == size) {
        return;
    }
    const std::array dimensions{static_cast<std::uint32_t>(size.width()), static_cast<std::uint32_t>(size.height())};
    const auto resize = xcb_configure_window_checked(connection, window,
        XCB_CONFIG_WINDOW_WIDTH | XCB_CONFIG_WINDOW_HEIGHT, dimensions.data());
    const std::unique_ptr<xcb_generic_error_t, decltype(&std::free)> error(
        xcb_request_check(connection, resize), &std::free);
    if (error || currentSize() != size) {
        throw std::runtime_error("Could not size the hidden editor viewport.");
    }
}

class SdlForeignWindow final {
public:
    explicit SdlForeignWindow(WId id) {
        if (QGuiApplication::platformName() != QStringLiteral("xcb")) {
            throw std::runtime_error("The Linux editor requires the Qt xcb platform for Vulkan.");
        }
        const char* hint = SDL_GetHint(SDL_HINT_VIDEO_FOREIGN_WINDOW_VULKAN);
        const std::optional<std::string> previous = hint ? std::optional<std::string>{hint} : std::nullopt;
        SDL_SetMainReady();
        if (SDL_InitSubSystem(SDL_INIT_VIDEO) != 0) {
            throw std::runtime_error("SDL video could not initialize: " + std::string(SDL_GetError()));
        }
        const char* driver = SDL_GetCurrentVideoDriver();
        if (!driver || std::string_view(driver) != "x11") {
            SDL_QuitSubSystem(SDL_INIT_VIDEO);
            throw std::runtime_error("The Linux editor requires SDL's x11 driver. Set SDL_VIDEODRIVER=x11.");
        }
        SDL_SetHintWithPriority(SDL_HINT_VIDEO_FOREIGN_WINDOW_VULKAN, "1", SDL_HINT_OVERRIDE);
        window_ = SDL_CreateWindowFrom(reinterpret_cast<void*>(id));
        if (previous) {
            SDL_SetHintWithPriority(SDL_HINT_VIDEO_FOREIGN_WINDOW_VULKAN, previous->c_str(), SDL_HINT_OVERRIDE);
        } else {
            SDL_ResetHint(SDL_HINT_VIDEO_FOREIGN_WINDOW_VULKAN);
        }
        if (!window_) {
            const std::string message = SDL_GetError();
            SDL_QuitSubSystem(SDL_INIT_VIDEO);
            throw std::runtime_error("SDL could not attach to the Qt viewport: " + message);
        }
    }
    ~SdlForeignWindow() {
        SDL_DestroyWindow(window_);
        SDL_QuitSubSystem(SDL_INIT_VIDEO);
    }
    SdlForeignWindow(const SdlForeignWindow&) = delete;
    SdlForeignWindow& operator=(const SdlForeignWindow&) = delete;
    SDL_Window* get() const { return window_; }

private:
    SDL_Window* window_ = nullptr;
};
#endif

class ViewportFrame final : public QWidget {
public:
    ViewportFrame(std::unique_ptr<QWindow> viewport, bool hidden, bool acceptsAssetDrops, QWidget& parent) : QWidget(&parent) {
        if (hidden) {
            hiddenSurface_ = std::move(viewport);
        } else {
            container_ = QWidget::createWindowContainer(viewport.release(), this);
            container_->setFocusPolicy(Qt::StrongFocus);
            container_->setAccessibleName(QStringLiteral("Scene and Game viewport"));
            container_->setAcceptDrops(acceptsAssetDrops);
            setFocusProxy(container_);
        }
        setMinimumSize(240, 160);
        auto colors = palette();
        colors.setColor(QPalette::Window, Qt::black);
        setPalette(colors);
        setAutoFillBackground(true);
    }

    static QSize fit(QSize size, QSize aspect) {
        if (aspect.isEmpty() || size.isEmpty()) {
            return size;
        }
        const auto fitted = fitGameViewport(size.width(), size.height(), aspect.width(), aspect.height());
        return QSize(fitted.width, fitted.height);
    }

    void setAspect(QSize aspect) {
        if (aspect_ != aspect) {
            aspect_ = aspect;
            layoutSurface();
        }
    }

protected:
    void resizeEvent(QResizeEvent*) override { layoutSurface(); }

private:
    void layoutSurface() {
        if (!container_) {
            return;
        }
        const auto surface = fit(size(), aspect_);
        container_->setGeometry((width() - surface.width()) / 2, (height() - surface.height()) / 2,
                                surface.width(), surface.height());
    }

    std::unique_ptr<QWindow> hiddenSurface_;
    QWidget* container_ = nullptr;
    QSize aspect_;
};

using ViewportBrush = std::variant<engine::scene::LandscapeBrush, EditorFoliageBrush, EditorModelingBrush, EditorMeshPaintBrush>;

struct WorkspaceSnapshot {
    std::string sceneId;
    qt::SceneCamera camera;
    QList<QByteArray> selection;
    QString gamePreview;
    QByteArray geometry;
    QByteArray dockState;
    qt::EditorMode editorMode = qt::EditorMode::Selection;
    int framesRendered = 0;
    std::size_t nextSceneOpen = 0;
    bool activeWindow = false;
};

class SceneViewport final : public QWindow {
public:
    SceneViewport(Project& project, QLabel& status,
                  qt::ProjectWindow& workspace, QAction& undo, QAction& redo,
                  const LaunchOptions& launch, bool showOpenError)
        : project_(project), runtime_(project.runtime()),
          sceneTransforms_(runtime_, project.applySceneTransforms, project.previewSceneTransforms, project.measureSceneMesh),
          sceneTransformScript_(launch.sceneTransformScript),
          game_(runtime_, project.sdlGameInput(), launch.fixedDelta, launch.inputReplay, project.prepareScenario),
          status_(&status), statusBar_(workspace.statusBar()), workspace_(&workspace), undo_(&undo), redo_(&redo),
          frameLimit_(launch.frameLimit), hiddenViewport_(launch.hiddenViewport),
          gameAspect_(launch.gameAspect), fixedDelta_(launch.fixedDelta),
          requestedAsset_(launch.assetPreview ? launch.assetPreview->asset : std::string{}),
          previewOrbitRate_(launch.assetPreview ? launch.assetPreview->orbitDegreesPerSecond : 0.0f),
          previewFinalZoom_(launch.assetPreview ? launch.assetPreview->finalZoom : std::nullopt),
          includeAssetParts_(launch.assetPreview && launch.assetPreview->includeParts),
          showOpenError_(showOpenError),
          sceneId_(project.descriptor.startupSceneId), startOnFirstFrame_(launch.playGamePreview),
          frameStartupSelection_(launch.frameSceneSelection) {
        if (!launch.metricsOutput.isEmpty()) {
            metrics_.emplace(launch.metricsOutput, launch.metricsWarmupSamples);
        }
        captureOutput_ = launch.viewportCapture;
        captureFrame_ = launch.viewportCaptureFrame;
        captureSequence_ = launch.viewportCaptureSequence;
        if (!captureSequence_.isEmpty()) {
            const QFileInfo directory(captureSequence_);
            if (directory.exists() || !directory.dir().mkdir(directory.fileName())) {
                throw std::runtime_error("The viewport sequence needs a new directory inside an existing directory.");
            }
        }
        scriptedCapture_ = !captureOutput_.isEmpty() || !captureSequence_.isEmpty();
        setTitle(QStringLiteral("Scene"));
        if (!hiddenViewport_.isEmpty()) {
            setFlags(Qt::Tool | Qt::FramelessWindowHint | Qt::WindowDoesNotAcceptFocus);
        }
        beginSceneView();
        if (launch.scenePlanView && !setProjection(EditorSceneProjection::Plan)) {
            throw std::runtime_error("The active scene does not offer Plan view.");
        }
        if (launch.sceneCameraPosition || launch.sceneCameraTarget) {
            auto pose = camera_.home();
            pose.position = launch.sceneCameraPosition.value_or(pose.position);
            pose.target = launch.sceneCameraTarget.value_or(pose.target);
            if (!camera_.restoreView(pose)) {
                throw std::runtime_error("The Scene camera requires a valid position and a distinct target.");
            }
        }
        timer_.setInterval(hiddenViewport_.isEmpty() ? 16 : 0);
        connect(&timer_, &QTimer::timeout, this, &SceneViewport::renderFrame);
        connect(&undo, &QAction::triggered, this, [this] { changeHistory(false); });
        connect(&redo, &QAction::triggered, this, [this] { changeHistory(true); });
        refreshPlacementControls();
    }

    ~SceneViewport() override { closeProject(); }

    bool metricsComplete() const { return !metrics_ || metricsWritten_; }
    bool recordingComplete() const { return !performance_ || performance_->automationComplete(); }
    bool viewportCaptureComplete() const {
        if (!captureSequence_.isEmpty()) return sequenceFramesSaved_ == frameLimit_ - captureFrame_;
        return !scriptedCapture_ || captureOutput_.isEmpty();
    }

    void saveViewportImage() {
        if (!captureOutput_.isEmpty()) {
            return;
        }
        QFileDialog dialog(workspace_, QStringLiteral("Save Viewport Image"),
            QFileInfo(project_.path).absolutePath(), QStringLiteral("PNG images (*.png)"));
        dialog.setAcceptMode(QFileDialog::AcceptSave);
        dialog.setDefaultSuffix(QStringLiteral("png"));
        dialog.selectFile(QStringLiteral("viewport.png"));
        if (dialog.exec() == QDialog::Accepted) {
            const auto path = dialog.selectedFiles().value(0);
            if (path.endsWith(QStringLiteral(".png"), Qt::CaseInsensitive)) {
                captureOutput_ = path;
            } else {
                showMessage(QStringLiteral("Use a .png filename to save a viewport image."), 5000);
            }
        }
    }

    void startHidden() {
        previewClock_.start();
        timer_.start();
    }

    void bindPerformance(qt::PerformancePanel& panel, QDockWidget& dock) {
        performance_ = &panel;
        connect(&dock, &QDockWidget::visibilityChanged, &panel, [&panel] { panel.resetLive(); });
    }

    void cancelPerformanceRecording(const QString& reason) {
        if (performance_) {
            performance_->cancelRecording(reason);
        }
    }

    WorkspaceSnapshot snapshot() const {
        return {sceneId_, camera_, selectedIds_, scenario_->currentData().toString(),
                workspace_->saveGeometry(), workspace_->saveState(1),
                editorModes_ ? editorModes_->activeMode() : qt::EditorMode::Selection, framesRendered_,
                nextSceneOpen_, workspace_->isActiveWindow()};
    }

    void restoreSnapshot(const WorkspaceSnapshot& state) {
        workspace_->restoreGeometry(state.geometry);
        workspace_->restoreState(state.dockState, 1);
        camera_ = state.camera;
        if (editorModes_) editorModes_->select(state.editorMode);
        refreshHierarchy(state.selection, false);
        const auto scenario = scenario_->findData(state.gamePreview);
        if (scenario >= 0) {
            scenario_->setCurrentIndex(scenario);
        }
        framesRendered_ = state.framesRendered;
        nextSceneOpen_ = state.nextSceneOpen;
    }

    void restoreEditorTools() {
        if (editorModes_) editorModes_->restoreLayout();
    }

    void setStandaloneBusy(std::function<bool()> busy) { standaloneBusy_ = std::move(busy); }
    void setRendererChanged(std::function<void(const QString&)> changed) { rendererChanged_ = std::move(changed); }
    void pauseForStandalone() {
        if (game_.playing()) {
            game_.togglePause();
            updateGameControls();
            updateStatus();
        }
    }
    void setFirstPresent(std::function<void()> callback) { firstPresent_ = std::move(callback); }
    void setFrameLimitComplete(std::function<void()> callback) { frameLimitComplete_ = std::move(callback); }
    void holdFrameLimit(bool value) { holdFrameLimit_ = value; }
    bool presented() const { return presented_; }
    const std::string& renderError() const { return renderError_; }

    void saveSceneCamera() {
        if (workspace_) {
            workspace_->saveSceneCamera(QString::fromStdString(sceneId_), camera_.viewPose());
        }
    }

    void selectStartupObjects(const QList<QByteArray>& ids) {
        auto ordered = ids;
        std::ranges::sort(ordered);
        refreshHierarchy(ordered, true);
        const auto missing = std::ranges::find_if(ids, [&](const auto& id) { return !selectedIds_.contains(id); });
        if (missing != ids.end()) {
            throw std::runtime_error("No Scene object with ID " + missing->toStdString() + ".");
        }
    }

    bool canReload() const {
        if (!presented_ || closed_ || (standaloneBusy_ && standaloneBusy_())) {
            return false;
        }
        return !hiddenViewport_.isEmpty() || (isExposed() && !drag_ && !cameraDrag_ && !brushStroke_ && !QApplication::activeModalWidget() &&
            QApplication::mouseButtons() == Qt::NoButton && !qobject_cast<QLineEdit*>(QApplication::focusWidget()) &&
            !qobject_cast<QDoubleSpinBox*>(QApplication::focusWidget()));
    }

    void closeProject() {
        if (closed_) {
            return;
        }
        closed_ = true;
        timer_.stop();
        cancelPerformanceRecording(QStringLiteral("Recording cancelled because the project closed."));
        cancelDrag();
        if (landscapePanel_) {
            landscapePanel_->onCreate = {};
            landscapePanel_->onRemove = {};
            landscapePanel_->onPaintEdit = {};
            landscapePanel_->onFrame = {};
            landscapePanel_->onModeChanged = {};
        }
        sceneTransforms_.cancel();
        sourceMonitor_.reset();
        releasePointer();
        game_.stop();
        closeAssetPreview();
        stopViewingCamera();
        // The runtimes release resources through the renderer. Keep their DLLs
        // loaded until pending resource cleanup and renderer teardown finish.
        project_.releaseRuntimes();
        releaseRenderer();
    }

    void addSceneGuideAction(QMenu& view, bool hide) {
        if (project_.inspectCollision) {
            collisionPreview_ = view.addAction(QStringLiteral("Show Selected Collision"));
            collisionPreview_->setCheckable(true);
            collisionPreview_->setStatusTip(QStringLiteral(
                "Select one or two objects. Cyan shows solids, purple shows triggers and amber shows travel."));
        }
        cutaway_ = view.addAction(QStringLiteral("Clip Foreground to Selection"));
        cutaway_->setCheckable(true);
        cutaway_->setToolTip(QStringLiteral("In Perspective, cut away geometry in front of one or two selected objects. "
                                           "Changing the selection clears the cutaway."));
        cutaway_->setStatusTip(cutaway_->toolTip());
        // Projects without an overlay use the runtime's default false/no-op hooks.
        if (!runtime_.layoutOverlayVisible()) return;
        sceneGuides_ = view.addAction(QStringLiteral("Show Scene Guides\tG"));
        sceneGuides_->setCheckable(true);
        sceneGuides_->setChecked(true);
        sceneGuides_->setStatusTip(QStringLiteral("Toggle the project's grid and placement guides in the Scene viewport."));
        connect(sceneGuides_, &QAction::triggered, this, [this](bool visible) {
            runtime_.setLayoutOverlayVisible(visible);
            sceneGuides_->setChecked(runtime_.layoutOverlayVisible());
        });
        if (hide) sceneGuides_->trigger();
    }

    void bindHierarchy(qt::SceneHierarchy& hierarchy) {
        hierarchy_ = &hierarchy;
        hierarchy.setFolderMoveHandler([this](const QByteArray& id, const QString& path) {
            return reparentObject(id, path);
        });
        auto& tree = hierarchy.tree();
        connect(&tree, &QTreeWidget::itemSelectionChanged, this, [this] {
            if (hierarchy_) {
                selectObjects(hierarchy_->selectedObjectIds());
            }
        });
        connect(&tree, &QTreeWidget::itemDoubleClicked, this, [this](QTreeWidgetItem* row) {
            const auto id = row->data(0, Qt::UserRole).toByteArray();
            if (id.isEmpty()) return;
            selectObjects({id});
            showScene();
            frameSelection();
        });
        auto* deleteKey = new QShortcut(QKeySequence(Qt::Key_Delete), &tree);
        deleteKey->setContext(Qt::WidgetWithChildrenShortcut);
        connect(deleteKey, &QShortcut::activated, this, [this] {
            if (remove_ && remove_->isEnabled()) {
                remove_->trigger();
            }
        });
        auto* frameKey = new QShortcut(QKeySequence(Qt::Key_F), &tree);
        frameKey->setContext(Qt::WidgetShortcut);
        connect(frameKey, &QShortcut::activated, this, &SceneViewport::frameSelection);
        tree.setContextMenuPolicy(Qt::CustomContextMenu);
        connect(&tree, &QTreeWidget::customContextMenuRequested, this, [this, &tree](const QPoint& at) {
            auto* row = tree.itemAt(at);
            if (!row) return;
            QMenu menu(&tree);
            if (row->data(0, Qt::UserRole).toByteArray().isEmpty()) {
                hierarchy_->addBranchSelectionAction(menu, *row);
                menu.exec(tree.viewport()->mapToGlobal(at));
                return;
            }
            if (!row->isSelected()) tree.setCurrentItem(row);
            auto* frame = menu.addAction(QStringLiteral("Frame Selection"));
            frame->setEnabled(editingScene() && selectionBounds().has_value());
            connect(frame, &QAction::triggered, this, &SceneViewport::frameSelection);
            hierarchy_->addAttachmentSelectionActions(menu, *row);
            if (cutaway_ && cutaway_->isEnabled()) menu.addAction(cutaway_);
            if (collisionPreview_ && editingScene() && !selectedIds_.isEmpty() && selectedIds_.size() <= 2)
                menu.addAction(collisionPreview_);
            if (editingScene() && project_.sharedProperties && selectedIds_.size() > 1)
                menu.addAction(QStringLiteral("Edit Shared Properties…"), this, &SceneViewport::editSharedProperties);
            if (fixtureLights_ && fixtureLights_->isEnabled()) menu.addAction(fixtureLights_);
            if (attachments_ && attachments_->isEnabled()) menu.addAction(attachments_);
            const auto object = selectedObject();
            if (editingScene() && singleSelectedId() && (object.capabilities & EditorProjectLayoutReparent)) {
                const QByteArray id(singleSelectedId());
                const auto current = QString::fromUtf8(object.categoryPath);
                menu.addAction(QStringLiteral("Move to Folder…"), this, [this, id, current] {
                    bool accepted = false;
                    const auto path = QInputDialog::getText(workspace_, QStringLiteral("Move to Folder"),
                        QStringLiteral("Folder path"), QLineEdit::Normal, current, &accepted);
                    if (accepted) reparentObject(id, path);
                });
                if (!current.isEmpty()) {
                    menu.addAction(QStringLiteral("Move to Scene Root"), this, [this, id] {
                        reparentObject(id, {});
                    });
                }
            }
            if (repeat_ && repeat_->isEnabled()) menu.addAction(repeat_);
            if (remove_) menu.addAction(remove_);
            if (browseSource_ && browseSource_->isEnabled()) menu.addAction(browseSource_);
            if (editingScene() && assets_ && object.prefabAssetId && qt::canInspectAssetParts(*assets_, object.prefabAssetId)) {
                const std::string id = object.prefabAssetId;
                menu.addAction(QStringLiteral("Inspect Source Asset Parts"), this, [this, id] {
                    if (assets_) qt::inspectAssetParts(*assets_, id);
                });
            }
            menu.exec(tree.viewport()->mapToGlobal(at));
        });
    }

    void bindInspector(SceneObjectInspector& inspector) {
        inspector_ = &inspector;
        connect(inspector.sharedPropertiesButton(), &QPushButton::clicked, this, &SceneViewport::editSharedProperties);
        connect(inspector.resetButton(), &QPushButton::clicked, this, &SceneViewport::resetTransform);
        connect(inspector.browseAssetButton(), &QPushButton::clicked, this, &SceneViewport::browseSelectedAsset);
        connect(inspector.nameField(), &QLineEdit::returnPressed, this, &SceneViewport::renameSelectedObject);
        connect(inspector.folderField(), &QLineEdit::returnPressed, this, &SceneViewport::reparentSelectedObject);
        connect(inspector.enabledField(), &QCheckBox::clicked, this, &SceneViewport::setSelectedObjectEnabled);
        connect(inspector.cameraViewButton(), &QPushButton::clicked, this, &SceneViewport::toggleActorCamera);
        connect(inspector.meshMaterialButton(), &QPushButton::clicked, this, &SceneViewport::editMeshMaterial);
        connect(inspector.meshTintButton(), &QPushButton::clicked, this, &SceneViewport::editMeshTint);
        connect(inspector.sameMeshButton(), &QPushButton::clicked, this, &SceneViewport::selectSameMesh);
        connect(inspector.actorLinksButton(), &QPushButton::clicked, this, &SceneViewport::editActorLinks);
        connect(inspector.saveActorPrefabButton(), &QPushButton::clicked, this, &SceneViewport::saveActorPrefab);
        connect(inspector.prefabDefaultsButton(), &QPushButton::clicked, this, [this] {
            editingPrefabDefaults_ = !editingPrefabDefaults_;
            refreshInspector();
        });
        connect(inspector.resetOverridesButton(), &QPushButton::clicked, this, [this] {
            if (inspector_ && selectedIds_.size() == 1 && inspector_->actorFieldChanged) {
                inspector_->actorFieldChanged(selectedIds_.front(), {.id = kEditorSceneResetActorOverrides});
            }
        });
        inspector.actorFieldChanged = [this](const QByteArray& actor, const EditorProjectCommandValue& value) {
            if (!editingScene() || !project_.actorTools || !project_.actorTools->setDetail ||
                selectedIds_.size() != 1 || selectedIds_.front() != inspectorActor_ ||
                (selectedIds_.front() != actor && inspectorTarget_ != actor)) return;
            cancelDrag();
            std::string error;
            const bool saved = sceneSaved(project_.actorTools->setDetail(&runtime_, actor.constData(), value, &error));
            refreshPlacementControls();
            if (!saved) showMessage(QString::fromStdString(error), 6000);
        };
        for (std::size_t channel = 0; channel < kTransformChannels.size(); ++channel) {
            for (std::size_t axis = 0; axis < 3; ++axis) {
                connect(inspector.field(channel, axis), &QDoubleSpinBox::valueChanged, this,
                    [this, channel, axis](double value) {
                        setTransformAxis(kTransformChannels[channel], axis, static_cast<float>(value));
                    });
            }
        }
        refreshPlacementControls();
    }

    void bindObjectActions(QAction& duplicate, QAction& repeat, QAction& remove, QAction& translateSelection, QAction& arrangeSelection,
                           QAction& snap, QAction& check, QAction& attachments, QAction& fixtureLights,
                           QAction& reviewPlan, QAction& reviewPlacement, QAction& browseSource) {
        duplicate_ = &duplicate;
        repeat_ = &repeat;
        repeat.setVisible(project_.repeatTools != nullptr);
        remove_ = &remove;
        translateSelection_ = &translateSelection;
        fixtureLights_ = &fixtureLights;
        fixtureLights.setVisible(project_.fixtureLightTools != nullptr);
        connect(&fixtureLights, &QAction::triggered, this, &SceneViewport::editFixtureLights);
        attachments_ = &attachments;
        attachments.setVisible(project_.attachmentTools != nullptr);
        connect(&attachments, &QAction::triggered, this, &SceneViewport::editAttachments);
        checkPlacement_ = &check;
        check.setVisible(project_.checkPlacement && project_.resolveSurfaceSnap);
        connect(&check, &QAction::triggered, this, &SceneViewport::checkSelectedPlacement);
        snapToSurface_ = &snap;
        snap.setVisible(project_.resolveSurfaceSnap != nullptr);
        arrangeSelection_ = &arrangeSelection;
        reviewPlan_ = &reviewPlan;
        reviewPlacement_ = &reviewPlacement;
        browseSource_ = &browseSource;
        connect(&duplicate, &QAction::triggered, this, &SceneViewport::duplicateSelectedObject);
        connect(&repeat, &QAction::triggered, this, &SceneViewport::repeatSelectedObjects);
        connect(&remove, &QAction::triggered, this, &SceneViewport::deleteSelectedObjects);
        connect(&translateSelection, &QAction::triggered, this, [this] { editSelectedPositions(false); });
        connect(&snap, &QAction::triggered, this, &SceneViewport::snapSelectionToSurface);
        connect(&arrangeSelection, &QAction::triggered, this, [this] { editSelectedPositions(true); });
        connect(&reviewPlan, &QAction::triggered, this, &SceneViewport::reviewTransformPlan);
        connect(&reviewPlacement, &QAction::triggered, this, &SceneViewport::reviewAssetPlacement);
        connect(&browseSource, &QAction::triggered, this, &SceneViewport::browseSelectedAsset);
        refreshPlacementControls();
    }

    void addCameraActions(QMenu& menu) {
        sceneCameraMenu_ = &menu;
        auto* copy = menu.addAction(QStringLiteral("&Copy Pose"));
        auto* paste = menu.addAction(QStringLiteral("&Paste Pose"));
        connect(copy, &QAction::triggered, this, [this] {
            if (editingScene()) {
                QGuiApplication::clipboard()->setText(QString::fromStdString(qt::sceneCameraJson(camera_.viewPose()).dump()));
                showMessage(QStringLiteral("Scene camera copied."), 3000);
            }
        });
        connect(paste, &QAction::triggered, this, [this] {
            if (!editingScene()) {
                return;
            }
            const auto text = QGuiApplication::clipboard()->text().toUtf8();
            const auto pose = qt::readSceneCameraJson(std::string_view(text.constData(), static_cast<std::size_t>(text.size())));
            if (!pose) {
                showMessage(QStringLiteral("Copy a Scene camera with valid position and target coordinates."), 5000);
                return;
            }
            if (restoreSceneCamera(*pose)) {
                showMessage(QStringLiteral("Scene camera restored."), 3000);
            }
        });
        menu.addSeparator();
        auto* save = menu.addAction(QStringLiteral("&Save Bookmark…"));
        auto* bookmarks = menu.addMenu(QStringLiteral("&Go to Bookmark"));
        auto* remove = menu.addAction(QStringLiteral("Re&move Bookmark…"));
        connect(save, &QAction::triggered, this, &SceneViewport::saveCameraBookmark);
        connect(bookmarks, &QMenu::aboutToShow, this, [this, bookmarks] { populateCameraBookmarks(*bookmarks); });
        connect(remove, &QAction::triggered, this, &SceneViewport::removeCameraBookmark);
        refreshPlacementControls();
    }

    void addSelectionSetActions(QMenu& menu) {
        selectionSetsMenu_ = &menu;
        saveSelectionSet_ = menu.addAction(QStringLiteral("&Save Selection Set…"));
        auto* select = menu.addAction(QStringLiteral("&Select Saved Set…"));
        auto* remove = menu.addAction(QStringLiteral("&Remove Selection Set…"));
        connect(saveSelectionSet_, &QAction::triggered, this, &SceneViewport::saveSelectionSet);
        connect(select, &QAction::triggered, this, [this] { chooseSelectionSet(false); });
        connect(remove, &QAction::triggered, this, [this] { chooseSelectionSet(true); });
        refreshPlacementControls();
    }

    void bindAssetBrowser(QDockWidget& browser) {
        assets_ = &browser;
        refreshPlacementControls();
    }

    void selectAssetInstances(std::string_view assetId) {
        if (game_.active() || !hierarchy_) return;
        QList<QByteArray> ids;
        for (std::size_t index = 0; index < runtime_.layoutObjectCount(); ++index) {
            const auto object = runtime_.layoutObject(index);
            if (object.stableId && (object.viewportMask & EditorProjectLayoutViewportScene)
                && object.prefabAssetId && assetId == object.prefabAssetId) ids.emplaceBack(object.stableId);
        }
        if (ids.isEmpty()) {
            showMessage(QStringLiteral("This asset has no instances in the active scene."), 3500);
            return;
        }
        showScene();
        refreshHierarchy(ids, true);
        for (auto* parent = hierarchy_->parentWidget(); parent; parent = parent->parentWidget()) {
            if (auto* dock = qobject_cast<QDockWidget*>(parent)) {
                dock->show();
                dock->raise();
                break;
            }
        }
        hierarchy_->tree().setFocus();
    }

    void bindAssetPreview(QStackedWidget& stack, qt::AssetPreview& panel) {
        inspectorStack_ = &stack;
        assetPreviewPanel_ = &panel;
    }

    void bindProjectCommands(QDockWidget& dock) {
        commands_ = &dock;
    }

    void bindPlaceActors(qt::PlaceActors& panel) {
        placeActorPanel_ = &panel;
        panel.onPlace = [viewport = QPointer<SceneViewport>(this)](const QString& id) {
            if (viewport) viewport->placeActor(id);
        };
        refreshPlacementControls();
    }

    void bindLandscape(qt::LandscapePanel& panel, QDockWidget& dock) {
        landscapePanel_ = &panel;
        panel.onCreate = [this](const EditorLandscapeCreate& request) {
            if (!editingScene()) return;
            cancelDrag();
            std::string error;
            if (sceneSaved(project_.landscapeTools->create(&runtime_, &request, &error))) {
                const auto info = project_.landscapeTools->describe(&runtime_);
                if (info.objectId) refreshHierarchy({QByteArray(info.objectId)}, true);
                else refreshHierarchy();
                frameLandscape();
                showMessage(QStringLiteral("Landscape saved."), 5000);
            } else if (!error.empty()) showMessage(QString::fromStdString(error), 8000);
            refreshBrushPanels();
        };
        panel.onRemove = [this] {
            if (!editingScene()) return;
            cancelDrag();
            std::string error;
            if (sceneSaved(project_.landscapeTools->remove(&runtime_, &error))) {
                refreshHierarchy();
                showMessage(QStringLiteral("Landscape removed. Undo restores it."), 5000);
            } else if (!error.empty()) showMessage(QString::fromStdString(error), 8000);
            refreshBrushPanels();
        };
        if (project_.landscapePaintTools) {
            panel.onPaintEdit = [this](const EditorLandscapePaintEdit& edit) {
                if (!editingScene()) return;
                cancelBrushStroke();
                std::string error;
                using Operation=EditorLandscapePaintOperation;
                const bool asset=edit.operation==Operation::SaveRecipe || edit.operation==Operation::ImportPalette ||
                    edit.operation==Operation::ExportPalette || edit.operation==Operation::ImportSurface;
                const bool saved=project_.landscapePaintTools->apply(&runtime_,edit,&error);
                if (saved) {
                    if (!asset) sceneSaved(true);
                    const auto message=edit.operation==Operation::ExportPalette ? QStringLiteral("Landscape palette exported.") :
                        asset ? QStringLiteral("Landscape material saved to the project.") :
                        QStringLiteral("Landscape paint settings saved.");
                    showMessage(message,4000);
                } else if (!error.empty()) showMessage(QString::fromStdString(error), 8000);
                refreshPlacementControls();
            };
        }
        panel.onFrame = [this] { frameLandscape(); };
        panel.onModeChanged = [this] { cancelBrushStroke(); };
        connect(&dock, &QDockWidget::visibilityChanged, this, [this](bool visible) {
            landscapeVisible_ = visible;
            if (!visible) cancelBrushStroke();
            refreshBrushPanels();
        });
        refreshBrushPanels();
    }

    void bindFoliage(qt::FoliagePanel& panel, QDockWidget& dock) {
        foliagePanel_ = &panel;
        panel.onBrushChanged = [this] { cancelBrushStroke(); };
        connect(&dock, &QDockWidget::visibilityChanged, this, [this](bool visible) {
            foliageVisible_ = visible;
            if (!visible) cancelBrushStroke();
            refreshBrushPanels();
        });
        refreshBrushPanels();
    }

    void bindModeling(qt::ModelingPanel& panel, QDockWidget& dock) {
        modelingPanel_ = &panel;
        panel.onBrushChanged = [this] { cancelBrushStroke(); };
        connect(&dock, &QDockWidget::visibilityChanged, this, [this](bool visible) {
            modelingVisible_ = visible;
            if (!visible) cancelBrushStroke();
            refreshBrushPanels();
        });
        refreshBrushPanels();
    }

    void bindMeshPaint(qt::MeshPaintPanel& panel, QDockWidget& dock) {
        meshPaintPanel_ = &panel;
        panel.onBrushChanged = [this] { cancelBrushStroke(); };
        connect(&dock, &QDockWidget::visibilityChanged, this, [this](bool visible) {
            meshPaintVisible_ = visible;
            if (!visible) cancelBrushStroke();
            refreshBrushPanels();
        });
        refreshBrushPanels();
    }

    void bindEditorModes(qt::EditorModes& modes) {
        editorModes_ = &modes;
        modes.onModeChanged = [viewport = QPointer<SceneViewport>(this)] {
            if (viewport) {
                viewport->cancelDrag();
                viewport->refreshPlacementControls();
            }
        };
        refreshBrushPanels();
    }

    void addTransformControls(QHBoxLayout& row, QWidget& parent) {
        transformControls_ = new QWidget(&parent);
        transformControls_->setStyleSheet(QStringLiteral(
            "QToolButton:checked:enabled { background-color: palette(highlight); color: palette(highlighted-text); }"));
        auto* layout = new QHBoxLayout(transformControls_);
        layout->setContentsMargins(0, 0, 0, 0);
        layout->setSpacing(4);
        projectionChoice_ = new QComboBox(transformControls_);
        projectionChoice_->setAccessibleName(QStringLiteral("Viewport projection"));
        projectionChoice_->addItem(QStringLiteral("Perspective"));
        projectionChoice_->addItem(QStringLiteral("Plan"));
        projectionChoice_->setToolTip(QStringLiteral("Perspective for free navigation. Plan for overhead layout editing."));
        layout->addWidget(projectionChoice_);
        connect(projectionChoice_, &QComboBox::activated, this, [this](int index) {
            setProjection(index == 0 ? EditorSceneProjection::Perspective : EditorSceneProjection::Plan);
            refreshPlacementControls();
            requestActivate();
        });
        auto* speed = new QDoubleSpinBox(transformControls_);
        speed->setAccessibleName(QStringLiteral("Camera speed"));
        speed->setPrefix(QStringLiteral("Speed "));
        speed->setSuffix(QStringLiteral(" m/s"));
        speed->setRange(0.25, 128.0);
        speed->setDecimals(2);
        speed->setValue(6.0);
        speed->setKeyboardTracking(false);
        speed->setToolTip(QStringLiteral("Flight speed. Hold right mouse + scroll to adjust while navigating."));
        cameraSpeed_ = speed;
        layout->addWidget(speed);
        selectionControls_ = new QWidget(transformControls_);
        auto* selectionLayout = new QHBoxLayout(selectionControls_);
        selectionLayout->setContentsMargins(0, 0, 0, 0);
        selectionLayout->setSpacing(4);
        auto* tools = new QButtonGroup(selectionControls_);
        for (std::size_t index = 0; index < kTransformTools.size(); ++index) {
            const auto& definition = kTransformTools[index];
            auto* button = new QToolButton(selectionControls_);
            button->setText(QString::fromLatin1(definition.label));
            button->setToolTip(QStringLiteral("%1 (%2)\n%3").arg(button->text(), QKeySequence(definition.key).toString(),
                                                                 QString::fromLatin1(definition.hint)));
            button->setCheckable(true);
            tools->addButton(button);
            selectionLayout->addWidget(button);
            toolButtons_[index] = button;
            connect(button, &QToolButton::clicked, this, [this, index] { selectTransformTool(kTransformTools[index]); });
        }
        snap_ = new QToolButton(selectionControls_);
        snap_->setText(QStringLiteral("Snap"));
        snap_->setToolTip(QStringLiteral("Snap viewport drags. Hold Ctrl to snap temporarily."));
        snap_->setCheckable(true);
        selectionLayout->addWidget(snap_);
        layout->addWidget(selectionControls_);
        frameSelection_ = new QToolButton(transformControls_);
        frameSelection_->setText(QStringLiteral("Frame"));
        frameSelection_->setToolTip(QStringLiteral("Frame the selection (F)"));
        layout->addWidget(frameSelection_);
        connect(frameSelection_, &QToolButton::clicked, this, &SceneViewport::frameSelection);
        auto* cutaway = new QToolButton(transformControls_);
        cutaway->setText(QStringLiteral("Exit Cutaway"));
        cutaway->setToolTip(QStringLiteral("Restore the foreground and keep this camera angle."));
        connect(cutaway, &QToolButton::clicked, this, [this] { cutaway_->setChecked(false); });
        cutaway->setVisible(cutaway_->isChecked());
        connect(cutaway_, &QAction::toggled, cutaway, &QWidget::setVisible);
        layout->addWidget(cutaway);
        auto* resetView = new QToolButton(transformControls_);
        resetView->setText(QStringLiteral("Reset View"));
        resetView->setToolTip(QStringLiteral("Return to the scene's starting camera (Home)"));
        layout->addWidget(resetView);
        connect(resetView, &QToolButton::clicked, this, &SceneViewport::resetView);
        row.addWidget(transformControls_);
        refreshPlacementControls();
    }

    void bindPreviewControls(QLabel& heading, QPushButton& back, QPushButton& resetPreview, QPushButton& previewParts) {
        heading_ = &heading;
        back_ = &back;
        resetPreview_ = &resetPreview;
        previewParts_ = &previewParts;
        back.hide();
        resetPreview.hide();
        previewParts.hide();
        connect(&back, &QPushButton::clicked, this, &SceneViewport::showScene);
        connect(&resetPreview, &QPushButton::clicked, this, &SceneViewport::resetAssetView);
        connect(&previewParts, &QPushButton::clicked, this, [this] {
            if (assets_ && previewAsset_ && !qt::inspectAssetParts(*assets_, previewAsset_->id)) {
                showMessage(QStringLiteral("Asset Parts are unavailable while the browser is inspecting another asset."));
            }
        });
    }

    void bindScenePicker(QComboBox& picker, QAction& reload, std::function<bool(std::optional<int>)> openScene,
                         const std::vector<ScheduledSceneOpen>& schedule) {
        openScene_ = std::move(openScene);
        connect(&picker, &QComboBox::activated, this, [this](int index) { openScene_(index); });
        connect(&reload, &QAction::triggered, this, [this] { openScene_(std::nullopt); });
        const auto& scenes = project_.descriptor.scenes;
        for (const auto& [frame, sceneId] : schedule) {
            if (sceneId.empty()) {
                sceneOpens_.emplace_back(frame, std::nullopt);
                continue;
            }
            const auto scene = std::ranges::find(scenes, sceneId, &ProjectScene::sceneId);
            if (scene == scenes.end()) {
                throw std::runtime_error("Unknown scheduled scene: " + sceneId);
            }
            sceneOpens_.emplace_back(frame, static_cast<int>(scene - scenes.begin()));
        }
    }

    void bindSceneSource(QPushButton& reloadChangedScene) {
        sourceMonitor_ = std::make_unique<qt::SceneSourceMonitor>([button = QPointer<QPushButton>(&reloadChangedScene)](bool changed) {
            if (button) {
                button->setVisible(changed);
            }
        });
        sourceMonitor_->sceneLoaded(project_.loadedSceneSource);
    }

    void addGameControls(QToolBar& toolbar, ViewportFrame& frame, const QString& previewId) {
        workspaceToolbar_ = &toolbar;
        auto& parent = *new QWidget(&toolbar);
        parent.setObjectName(QStringLiteral("WorkspacePlayControls"));
        auto& row = *new QHBoxLayout(&parent);
        row.setContentsMargins(editorModes_ ? 6 : 0, 0, 0, 0);
        row.setSpacing(4);
        toolbar.addWidget(&parent);
        viewportFrame_ = &frame;
        scenario_ = new QComboBox(&parent);
        scenario_->setAccessibleName(QStringLiteral("Game scenario"));
        scenario_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        scenario_->setMinimumContentsLength(14);
        gameToggle_ = new QPushButton(QStringLiteral("Play Game"), &parent);
        gameToggle_->setToolTip(QStringLiteral("Play or pause Game (F8)"));
        gameStep_ = new QPushButton(QStringLiteral("Step"), &parent);
        gameStop_ = new QPushButton(QStringLiteral("Stop Game"), &parent);
        gameStop_->setToolTip(QStringLiteral("Return to Scene (Shift+F8)"));
        row.addWidget(scenario_);
        row.addWidget(gameToggle_);
        row.addWidget(gameStep_);
        row.addWidget(gameStop_);
        connect(gameToggle_, &QPushButton::clicked, this, &SceneViewport::startOrPauseGame);
        connect(gameStep_, &QPushButton::clicked, this, [this] {
            if (game_.step()) {
                showMessage(game_.replayReviewFrames() ? QStringLiteral("Advancing one replay frame.")
                    : QStringLiteral("Advanced one 60 Hz tick."), 4000);
            }
        });
        connect(gameStop_, &QPushButton::clicked, this, &SceneViewport::showScene);
        const auto& sceneId = project_.descriptor.startupSceneId;
        refreshGameScenarios(sceneId);
        if (!previewId.isEmpty()) {
            const auto index = scenario_->findData(previewId);
            if (index < 0) {
                throw std::runtime_error("Game preview " + previewId.toStdString() + " is unavailable in scene " + sceneId);
            }
            scenario_->setCurrentIndex(index);
        }
        if (startOnFirstFrame_ && scenario_->count() == 0) {
            throw std::runtime_error("No game preview is available in scene " + sceneId);
        }
    }

    void addGameActions(QMenu* profilesMenu) {
        auto* menu = profilesMenu ? profilesMenu : workspace_->menuBar()->addMenu(QStringLiteral("&Play"));
        if (!profilesMenu) {
            gameOnlyMenuAction_ = menu->menuAction();
        }
        const auto actions = menu->actions();
        auto* before = actions.isEmpty() ? nullptr : actions.front();
        gamePlayAction_ = new QAction(menu);
        gameStopAction_ = new QAction(QStringLiteral("Stop Game"), menu);
        gamePlayAction_->setShortcut(QKeySequence(Qt::Key_F8));
        gameStopAction_->setShortcut(QKeySequence(Qt::SHIFT | Qt::Key_F8));
        gamePlayAction_->setAutoRepeat(false);
        gameStopAction_->setAutoRepeat(false);
        menu->insertAction(before, gamePlayAction_);
        menu->insertAction(before, gameStopAction_);
        if (before) {
            menu->insertSeparator(before);
        }
        connect(gamePlayAction_, &QAction::triggered, this, &SceneViewport::startOrPauseGame);
        connect(gameStopAction_, &QAction::triggered, this, &SceneViewport::showScene);
        updateGameControls();
    }

    void addReplayReviewAction(QMenu& view) {
        if (!game_.supportsReplayReview()) {
            return;
        }
        gameReviewAction_ = view.addAction(QStringLiteral("Review Game &Input Replay…"));
        gameReviewAction_->setEnabled(false);
        connect(gameReviewAction_, &QAction::triggered, this, &SceneViewport::openReplayReview);
    }

    bool switchScene(const ProjectScene& scene) {
        const auto requestedAt = EditorClock::now();
        const bool reopen = scene.sceneId == sceneId_;
        const auto previousCamera = camera_.viewPose();
        cancelDrag();
        releasePointer();
        stopViewingCamera();
        game_.suspend();
        std::string error;
        const auto openStarted = EditorClock::now();
        if (!project_.openScene(scene, error)) {
            showMessage(QStringLiteral("Could not open %1. %2")
                .arg(QString::fromStdString(scene.displayName), QString::fromStdString(error)), 10000);
            return false;
        }
        if (pendingReplayReview_) {
            pendingReplayReview_.reset();
            startOnFirstFrame_ = false;
        }
        if (sourceMonitor_) {
            sourceMonitor_->sceneLoaded(project_.loadedSceneSource);
        }
        pendingSceneOpen_ = PendingSceneOpen{requestedAt, {
            .scene = scene.sceneId, .title = QString::fromStdString(scene.displayName),
            .reload = reopen, .openMs = elapsedMilliseconds(openStarted)
        }};
        saveSceneCamera();
        sceneTransforms_.sceneOpened();
        game_.sceneChanged();
        sceneId_ = scene.sceneId;
        scenePreferenceDirty_ = scenePreferenceDirty_ || !reopen;
        beginSceneView();
        closeAssetPreview();
        hoveredHandle_.reset();
        if (reopen) {
            camera_.restoreView(previousCamera);
            if (hierarchy_) {
                selectedIds_ = hierarchy_->refresh(selectedIds_);
            }
        } else {
            selectedIds_.clear();
        }
        runtime_.selectLayoutObject(singleSelectedId());
        heading_->setText(QStringLiteral("Scene"));
        back_->hide();
        unsetCursor();
        sceneNeedsPrewarm_ = true;
        refreshGameScenarios(scene.sceneId);
        refreshPlacementControls();
        updateStatus();
        showMessage((reopen ? QStringLiteral("Reloaded %1.") : QStringLiteral("Opened %1."))
            .arg(QString::fromStdString(scene.displayName)), 5000);
        return true;
    }

    void previewAsset(const WorkspaceAsset& asset, const AssetPreviewLaunch* launch = nullptr) {
        if (game_.active()) {
            showScene();
        }
        cancelDrag();
        releasePointer();
        stopViewingCamera();
        if (previewRuntime_) closeAssetPreview();
        std::string error;
        const auto path = resolveAssetPreviewPath(project_.path.parent_path(), asset);
        auto& preview = project_.assetPreviewProvider(asset);
        if (!preview.selectAssetPreview(asset.id.c_str(), path.c_str(), &error)) {
            showScene();
            if (error.empty()) {
                error = "The asset preview could not be opened.";
            }
            if (launch) {
                throw std::runtime_error(asset.id + ": " + error);
            }
            showMessage(QString::fromStdString(error), 8000);
            return;
        }
        previewRuntime_ = &preview;
        previewAsset_ = asset;
        previewFraming_ = launch ? launch->framing : qt::AssetPreviewFraming{};
        previewCameraNeedsReset_ = true;
        hoveredHandle_.reset();
        unsetCursor();
        std::optional<EditorProjectAssetPreviewOptions> startup;
        if (launch) {
            const auto info = preview.assetPreviewInfo();
            if (launch->animation && *launch->animation >= 0 &&
                static_cast<std::size_t>(*launch->animation) >= info.animationCount) {
                throw std::runtime_error("Animation index is out of range for " + asset.id + ".");
            }
            int animation = launch->animation.value_or(info.animationIndex);
            if (launch->animationName) {
                animation = -1;
                for (std::size_t index = 0; index < info.animationCount; ++index) {
                    const auto clip = preview.assetPreviewAnimation(index);
                    if (clip.name && *launch->animationName == clip.name) {
                        if (animation >= 0)
                            throw std::runtime_error("Animation name is ambiguous for " + asset.id + ": " + *launch->animationName);
                        animation = static_cast<int>(index);
                    }
                }
                if (animation < 0)
                    throw std::runtime_error("Animation was not found for " + asset.id + ": " + *launch->animationName);
            }
            startup = EditorProjectAssetPreviewOptions{
                .animationIndex = animation,
                .graphicsQuality = launch->quality.value_or(info.graphicsQuality),
                .materialDebugView = launch->material.value_or(info.materialDebugView),
                .lightingProfile = launch->lighting.value_or(info.lightingProfile),
                .seekTimeSeconds = launch->time.value_or(0.0f),
                .seekRequested = launch->time.has_value(),
                .animationPlaying = !launch->time.has_value()
            };
            std::cout << "[Qt Asset Preview] asset=" << asset.id << '\n' << std::flush;
        }
        if (assetPreviewPanel_ && inspectorStack_) {
            assetPreviewPanel_->open(preview, QString::fromStdString(asset.displayName),
                                     startup ? &*startup : nullptr, project_.assetPreviewSoundProvider(preview),
                                     launch && launch->sound);
            inspectorStack_->setCurrentWidget(assetPreviewPanel_);
        }
        refreshPlacementControls();
        previewClock_.start();
        heading_->setText(QStringLiteral("Asset Preview — %1").arg(QString::fromStdString(asset.displayName)));
        back_->show();
        resetPreview_->show();
        previewParts_->setVisible(assets_ && qt::canInspectAssetParts(*assets_, asset.id));
        const auto info = preview.assetPreviewInfo();
        showMessage(info.ready && info.vertexCount != 0
            ? QStringLiteral("%1 vertices · %2 triangles").arg(info.vertexCount).arg(info.triangleCount)
            : QStringLiteral("Previewing %1.").arg(QString::fromStdString(asset.displayName)));
        updateStatus();
    }

    void applyStartupPlacement(const GuardedAssetPlacementPlan& plan) {
        const auto& asset = plan.resolve(project_.descriptor.projectId, sceneId_, qt::assetBrowserAssets(*assets_), runtime_);
        std::string error;
        if (!placeAsset(asset, nullptr, &error)) throw std::runtime_error(error);
    }

    bool placeAsset(const WorkspaceAsset& asset, const EditorSceneAssetDrop* position = nullptr,
                    std::string* diagnostic = nullptr) {
        if (game_.active() || !asset.sceneInstantiable) {
            if (diagnostic) *diagnostic = "The active scene cannot place this asset.";
            return false;
        }
        return placeSceneObject(asset.id, asset.displayName, position, diagnostic);
    }

    bool placeSceneObject(const std::string& id, const std::string& displayName,
                          const EditorSceneAssetDrop* position = nullptr, std::string* diagnostic = nullptr) {
        cancelDrag();
        releasePointer();
        std::string createdId;
        std::string error;
        const bool saved = position
            ? project_.dropSceneAsset(&runtime_, id.c_str(), position, &createdId, &error)
            : runtime_.instantiateAsset(id.c_str(), &createdId, &error);
        if (!sceneSaved(saved)) {
            if (error.empty()) error = "Could not add the asset to the scene.";
            if (diagnostic) *diagnostic = error;
            showMessage(QString::fromStdString(error), 8000);
            return false;
        }
        showScene();
        if (createdId.empty()) {
            refreshHierarchy();
        } else {
            refreshHierarchy({QByteArray::fromStdString(createdId)}, true);
        }
        refreshPlacementControls();
        showMessage(QStringLiteral("Added %1 to the scene.").arg(QString::fromStdString(displayName)), 5000);
        return true;
    }

    void runProjectCommand(const QByteArray& id, std::span<const EditorProjectCommandValue> values) {
        if (previewRuntime_) {
            return;
        }
        cancelDrag();
        releasePointer();
        EditorProjectCommandResult result;
        std::string error;
        if (!runtime_.executeProjectCommand(id.constData(), values.data(), values.size(), result, &error)) {
            showMessage(error.empty() ? QStringLiteral("The project command failed.") : QString::fromStdString(error), 8000);
            return;
        }
        const auto status = result.status && *result.status ? QString::fromUtf8(result.status)
                                                          : QStringLiteral("Project command completed.");
        if (result.sceneChanged) {
            sceneNeedsPrewarm_ = true;
            refreshHierarchy();
        }
        if (result.assetsChanged && assets_) {
            qt::reloadAssetBrowser(*assets_, true);
        }
        if ((result.sceneChanged || result.assetsChanged) && commands_) {
            qt::reloadProjectCommands(*commands_);
        }
        refreshPlacementControls();
        showMessage(status, 8000);
    }

    void selectObjects(QList<QByteArray> ids, bool returnToScene = true) {
        if (closed_ || ids == selectedIds_) {
            return;
        }
        if (returnToScene) {
            showScene();
        }
        cancelDrag();
        hoveredHandle_.reset();
        if (cutaway_) cutaway_->setChecked(false);
        selectedIds_ = std::move(ids);
        runtime_.selectLayoutObject(singleSelectedId());
        refreshPlacementControls();
        const auto object = selectedObject();
        if (object.capabilities & qt::transformCapability(transformTool_)) {
            showMessage(QString::fromLatin1(kTransformTools[static_cast<std::size_t>(transformTool_)].hint));
        } else if (selectedIds_.size() > 1) {
            showMessage(QStringLiteral("%1 objects selected.").arg(selectedIds_.size()));
        } else {
            showMessage(object.stableId ? QString{} : QStringLiteral("Select an object in Scene or the Outliner."));
        }
    }

private:
    struct CameraDrag {
        Qt::MouseButton button;
        QPointF last;
        qt::SceneCameraGesture gesture;
        QSet<int> heldKeys;
        bool boost = false;
    };

    struct PlacementDrag {
        EditorProjectLayoutObject object;
        qt::TransformGizmo gizmo;
        qt::TransformGizmo::Drag gesture;
        SceneTransformTarget target;
        std::vector<SceneTransformEdit> group;
    };

    void refreshGameScenarios(std::string_view sceneId) {
        const auto selected = scenario_->currentData().toString().toStdString();
        scenario_->clear();
        std::vector<std::pair<std::string, std::string>> scenarios;
        for (std::size_t index = 0; index < runtime_.gamePreviewCount(); ++index) {
            const auto preview = runtime_.gamePreview(index);
            const std::string_view owner = preview.sceneId ? preview.sceneId : "";
            if (!preview.id || !*preview.id || (!owner.empty() && owner != sceneId)) {
                continue;
            }
            scenarios.emplace_back(preview.id, owner);
            scenario_->addItem(QString::fromUtf8(preview.displayName ? preview.displayName : preview.id),
                               QString::fromUtf8(preview.id));
            if (preview.description) {
                scenario_->setItemData(scenario_->count() - 1, QString::fromUtf8(preview.description), Qt::ToolTipRole);
            }
        }
        std::vector<GamePreviewRoute> routes;
        for (const auto& [id, owner] : scenarios) {
            routes.push_back({id, owner});
        }
        if (const auto preferred = preferredGamePreviewRoute(routes, sceneId, selected)) {
            scenario_->setCurrentIndex(static_cast<int>(*preferred));
        }
        updateGameControls();
    }

    void closeAssetPreview() {
        previewRuntime_ = nullptr;
        previewAsset_.reset();
        if (resetPreview_) {
            resetPreview_->hide();
        }
        if (previewParts_) previewParts_->hide();
        if (assetPreviewPanel_ && inspectorStack_) {
            assetPreviewPanel_->closePreview();
            inspectorStack_->setCurrentWidget(inspector_);
        }
    }

    void showScene() {
        const bool wasPlaying = game_.active();
        if (previewRuntime_ || wasPlaying) {
            releasePointer();
            game_.stop();
            closeAssetPreview();
            if (wasPlaying && commands_) {
                qt::reloadProjectCommands(*commands_);
            }
            heading_->setText(QStringLiteral("Scene"));
            back_->hide();
            showMessage(QStringLiteral("Scene viewport restored."), 3000);
            updateStatus();
            updateGameControls();
        }
    }

    bool startGame(const QSize& size, std::string& error, std::optional<qt::GameReplayReview> review = std::nullopt) {
        cancelDrag();
        releasePointer();
        stopViewingCamera();
        const auto id = scenario_->currentData().toString().toUtf8();
        const bool preparing = frameLimit_ == 0 && hiddenViewport_.isEmpty() &&
            statusBar_ && statusBar_->isVisible() && game_.needsPreparation(id.constData());
        if (preparing) {
            showMessage(QStringLiteral("Preparing Game…"));
            statusBar_->repaint();
        }
        if (!game_.start(id.constData(), *renderer_, size.width(), size.height(), error, std::move(review))) {
            if (preparing) statusBar_->clearMessage();
            if (error.empty()) {
                error = "The game preview could not be opened.";
            }
            return false;
        }
        if (preparing) showMessage(QStringLiteral("Game preview ready."), 3000);
        if (performance_) {
            performance_->setGamePreparation(QString::fromStdString(sceneId_), QString::fromUtf8(id), game_.lastPreparation());
        }
        closeAssetPreview();
        if (commands_) {
            qt::reloadProjectCommands(*commands_);
        }
        back_->hide();
        unsetCursor();
        // Keep the Scene toolbar out of the layout before the Game title and controls expand.
        if (transformControls_) {
            transformControls_->hide();
        }
        heading_->setText(QStringLiteral("Game — %1").arg(scenario_->currentText()));
        return true;
    }

    void openReplayReview() {
        if (!gameReviewAction_ || !gameReviewAction_->isEnabled() || !openScene_) {
            return;
        }
        const auto path = QFileDialog::getOpenFileName(workspace_, QStringLiteral("Open Game Input Replay"),
            QString::fromStdString(project_.path.parent_path().string()), QStringLiteral("Input replay (*.json)"));
        if (path.isEmpty()) {
            return;
        }
        bool accepted = false;
        const auto frames = QInputDialog::getInt(workspace_, QStringLiteral("Replay Length"),
            QStringLiteral("Last replay frame to show"), 600, 1, 10000, 1, &accepted);
        if (!accepted) {
            return;
        }
        try {
            auto review = qt::GameReplayReview::load(QFileInfo(path).filesystemFilePath(), frames);
            if (openScene_(std::nullopt)) {
                pendingReplayReview_ = std::move(review);
                startOnFirstFrame_ = true;
                updateGameControls();
                requestActivate();
            }
        } catch (const std::exception& error) {
            showMessage(QStringLiteral("Could not open the replay. %1").arg(QString::fromUtf8(error.what())), 10000);
        }
    }

    void startOrPauseGame() { startOrPause(nullptr); }

    void startOrPause(const SceneGameStart* point) {
        if (game_.active()) {
            game_.togglePause();
        } else {
            if (!renderer_) {
                return;
            }
            if (game_.needsSceneReloadBeforeLivePlay() && (!openScene_ || !openScene_(std::nullopt))) {
                return;
            }
            const auto previous = scenario_->currentIndex();
            if (point) {
                const int index = scenario_->findData(QString::fromStdString(point->scenario));
                if (index < 0 || !project_.sceneStarts) {
                    showMessage(QStringLiteral("The requested scenario is unavailable in this scene."), 8000);
                    return;
                }
                scenario_->setCurrentIndex(index);
            }
            std::string error;
            if (!startGame(ViewportFrame::fit(pixelSize_, gameAspect_), error) ||
                (point && !project_.sceneStarts->place(&runtime_, *point, &error))) {
                if (game_.active()) showScene();
                if (point) scenario_->setCurrentIndex(previous);
                showMessage(QString::fromStdString(error), 8000);
                return;
            }
        }
        updateGameControls();
        updateStatus();
        showMessage(game_.playing() ? QStringLiteral("Game preview running.") : QStringLiteral("Game preview paused."));
        requestActivate();
    }

    void updateGameControls() {
        if (!gameToggle_) {
            return;
        }
        const bool active = game_.active();
        viewportFrame_->setAspect(active || startOnFirstFrame_ ? gameAspect_ : QSize());
        const bool hasScenario = scenario_->count() > 0;
        const bool canStart = hasScenario && renderer_ && !startOnFirstFrame_;
        workspaceToolbar_->setVisible(editorModes_ || hasScenario);
        scenario_->setVisible(scenario_->count() > 1);
        scenario_->setEnabled(!active && !startOnFirstFrame_);
        gameToggle_->setVisible(hasScenario);
        gameToggle_->setEnabled(canStart && !game_.replayReviewComplete());
        gameToggle_->setText(game_.replayReviewComplete() ? QStringLiteral("Replay Finished")
            : active ? (game_.playing() ? QStringLiteral("Pause") : QStringLiteral("Resume")) : QStringLiteral("Play Game"));
        gameStep_->setVisible(active);
        gameStep_->setText(game_.replayReviewFrames() ? QStringLiteral("Step Frame") : QStringLiteral("Step"));
        gameStep_->setEnabled(game_.canStep());
        gameStop_->setVisible(active);
        if (gamePlayAction_) {
            if (gameOnlyMenuAction_) {
                gameOnlyMenuAction_->setVisible(hasScenario);
            }
            gamePlayAction_->setVisible(hasScenario);
            gamePlayAction_->setEnabled(gameToggle_->isEnabled());
            gamePlayAction_->setText(game_.replayReviewComplete() ? QStringLiteral("Replay Finished")
                : active ? (game_.playing() ? QStringLiteral("Pause Game") : QStringLiteral("Resume Game"))
                         : QStringLiteral("Play Game"));
            gameStopAction_->setVisible(hasScenario);
            gameStopAction_->setEnabled(active);
        }
        if (gameReviewAction_) {
            gameReviewAction_->setEnabled(canStart && !active);
        }
        refreshPlacementControls();
    }

    void exposeEvent(QExposeEvent*) override {
        if (!hiddenViewport_.isEmpty()) {
            return;
        }
        if (isExposed()) {
            if (!timer_.isActive()) {
                if (game_.usesSdlInput()) {
                    game_.releaseInput();
                }
                previewClock_.start();
                timer_.start();
            }
        } else {
            timer_.stop();
            previousPerformancePresent_.reset();
            cancelPerformanceRecording(QStringLiteral("Recording cancelled because the viewport was hidden."));
            if (performance_) {
                performance_->resetLive();
            }
            game_.suspend();
            cancelDrag();
            releasePointer();
        }
    }

    bool event(QEvent* event) override {
        if (closed_) {
            return QWindow::event(event);
        }
        if (event->type() == QEvent::DragEnter || event->type() == QEvent::DragMove || event->type() == QEvent::Drop) {
            return handleAssetDrop(*static_cast<QDropEvent*>(event));
        }
        if (event->type() == QEvent::ShortcutOverride && game_.active() && game_.usesSdlInput()) {
            const auto* key = static_cast<const QKeyEvent*>(event);
            if (key->key() == Qt::Key_Tab || key->key() == Qt::Key_Backtab || key->key() == Qt::Key_Escape) {
                event->accept();
                return true;
            }
        }
        if (event->type() == QEvent::ShortcutOverride && flyingCamera()) {
            const auto* key = static_cast<const QKeyEvent*>(event);
            if (flightModifiers(*key) &&
                (key->key() == Qt::Key_Shift || flightAxis(key->key()) != glm::vec3(0))) {
                event->accept();
                return true;
            }
        }
        if (event->type() == QEvent::PlatformSurface
            && static_cast<QPlatformSurfaceEvent*>(event)->surfaceEventType()
                == QPlatformSurfaceEvent::SurfaceAboutToBeDestroyed) {
            timer_.stop();
            cancelDrag();
            releasePointer();
            if (game_.active() && heading_ && back_) {
                showScene();
            }
            game_.rendererReleased();
            releaseRenderer();
        } else if (event->type() == QEvent::WindowDeactivate) {
            game_.releaseInput();
            cancelDrag();
            releasePointer();
        } else if (event->type() == QEvent::Leave) {
            clearBrushCursor();
            hoveredHandle_.reset();
        }
        return QWindow::event(event);
    }

    bool handleAssetDrop(QDropEvent& event) {
        const auto* source = qobject_cast<QWidget*>(event.source());
        if (!project_.dropSceneAsset || !editingScene() || !renderer_ || !source ||
            !event.possibleActions().testFlag(Qt::CopyAction)) {
            event.ignore();
            return true;
        }

        const bool dropping = event.type() == QEvent::Drop;
        const auto pixel = event.position() * devicePixelRatio();
        const EditorSceneAssetDrop position{static_cast<float>(pixel.x()), static_cast<float>(pixel.y()),
                                            pixelSize_.width(), pixelSize_.height()};
        const auto actorMime = QString::fromLatin1(qt::kPlaceActorDragMime);
        bool accepted = false;
        if (placeActorPanel_ && placeActorPanel_->isAncestorOf(source) && event.mimeData()->hasFormat(actorMime)) {
            const auto id = QString::fromUtf8(event.mimeData()->data(actorMime));
            accepted = dropping ? placeActor(id, &position) : placeActorName(id).has_value();
        } else if (assets_ && assets_->widget()->isAncestorOf(source)) {
            const auto id = event.mimeData()->data(QString::fromLatin1(qt::kSceneAssetDragMime)).toStdString();
            const auto catalog = qt::assetBrowserAssets(*assets_);
            const auto asset = std::ranges::find(catalog, id, &WorkspaceAsset::id);
            accepted = asset != catalog.end() && asset->sceneInstantiable && !asset->id.empty() &&
                (!dropping || placeAsset(*asset, &position));
        }
        if (accepted) {
            event.setDropAction(Qt::CopyAction);
            event.accept();
        } else {
            event.ignore();
        }
        return true;
    }

    void focusInEvent(QFocusEvent*) override {
        if (game_.usesSdlInput()) {
            game_.releaseInput();
        }
        focused_ = true;
        updateStatus();
    }

    void focusOutEvent(QFocusEvent*) override {
        focused_ = false;
        game_.releaseInput();
        cancelDrag();
        releasePointer();
        updateStatus();
    }

    void mousePressEvent(QMouseEvent* event) override {
        requestActivate();
        if (game_.active()) {
            game_.pointer(*event, InputEvent::Type::MouseDown, devicePixelRatio());
            return;
        }
        if (beginCameraDrag(*event)) {
            event->accept();
            return;
        }
        if (event->button() == Qt::LeftButton && !previewRuntime_ && !cameraDrag_) {
            if (const auto brush = activeBrush(event->modifiers())) {
                std::string error;
                if (setMouseGrabEnabled(true)) {
                    if (dispatchBrush(EditorLandscapeStrokePhase::Begin, event->position(), *brush, &error))
                        brushStroke_ = *brush;
                    else setMouseGrabEnabled(false);
                }
                if (!error.empty()) showMessage(QString::fromStdString(error), 8000);
                event->accept();
                return;
            }
            const bool toggle = event->modifiers().testFlag(Qt::ControlModifier);
            const bool choose = project_.pickScene && event->modifiers().testFlag(Qt::ShiftModifier);
            if (choose || toggle || !beginDrag(event->position())) {
                selectInScene(event->position(), toggle, choose);
            }
        }
    }

    void mouseMoveEvent(QMouseEvent* event) override {
        if (game_.active()) {
            game_.pointer(*event, InputEvent::Type::MouseMove, devicePixelRatio());
            return;
        }
        if (brushStroke_) {
            if (event->buttons() & Qt::LeftButton)
                dispatchBrush(EditorLandscapeStrokePhase::Move, event->position(), *brushStroke_);
            else cancelBrushStroke();
        } else if (drag_) {
            if (event->buttons() & Qt::LeftButton) {
                previewDrag(event->position(), event->modifiers());
            }
        } else if (cameraDrag_) {
            if (event->buttons().testFlag(cameraDrag_->button)) {
                moveCamera(event->position(), event->buttons());
                wrapFlightPointer(event->globalPosition().toPoint());
            } else {
                releasePointer();
            }
        } else if (const auto brush = activeBrush(event->modifiers())) {
            hoveredHandle_.reset();
            const bool hit = dispatchBrush(EditorLandscapeStrokePhase::Hover, event->position(), *brush);
            setCursor(hit ? Qt::CrossCursor : Qt::ArrowCursor);
        } else if (!previewRuntime_) {
            const auto gizmo = transformGizmo(gizmoObject());
            hoveredHandle_ = gizmo ? gizmo->hit(event->position()) : std::nullopt;
            if (hoveredHandle_) {
                setCursor(Qt::OpenHandCursor);
            } else {
                setCursor(pickSceneMarker(event->position()) ? Qt::PointingHandCursor : Qt::ArrowCursor);
            }
        }
    }

    void mouseReleaseEvent(QMouseEvent* event) override {
        if (game_.active()) {
            game_.pointer(*event, InputEvent::Type::MouseUp, devicePixelRatio());
        } else if (event->button() == Qt::LeftButton && brushStroke_) {
            const auto brush = *brushStroke_;
            brushStroke_.reset();
            setMouseGrabEnabled(false);
            dispatchBrush(EditorLandscapeStrokePhase::Move, event->position(), brush);
            std::string error, created;
            if (sceneSaved(dispatchBrush(EditorLandscapeStrokePhase::End, event->position(), brush, &error, &created))) {
                refreshHierarchy(created.empty() ? selectedIds_ : QList<QByteArray>{QByteArray::fromStdString(created)}, true);
            } else if (!error.empty()) showMessage(QString::fromStdString(error), 8000);
            refreshPlacementControls();
        } else if (event->button() == Qt::LeftButton && drag_) {
            finishDrag(event->position(), event->modifiers());
        } else if (cameraDrag_ && event->button() == cameraDrag_->button) {
            moveCamera(event->position(), event->buttons());
            advanceCameraFlight();
            releasePointer();
        }
    }

    void mouseDoubleClickEvent(QMouseEvent* event) override {
        if (game_.active() && game_.usesSdlInput()) {
            game_.pointer(*event, InputEvent::Type::MouseDown, devicePixelRatio());
        } else {
            QWindow::mouseDoubleClickEvent(event);
        }
    }

    void keyPressEvent(QKeyEvent* event) override {
        if (cameraFlightKey(*event, true)) {
            event->accept();
        } else if (event->key() == Qt::Key_Escape && brushStroke_) {
            cancelBrushStroke();
            event->accept();
        } else if (workspace_ && workspace_->triggerWorkspaceShortcut(*event)) {
            event->accept();
        } else if (workspace_ && event->matches(QKeySequence::Open)) {
            workspace_->openProjectDialog();
        } else if (event->key() == Qt::Key_Escape &&
                   (previewRuntime_ || (game_.active() &&
                    (!game_.usesSdlInput() || event->modifiers().testFlag(Qt::ShiftModifier))))) {
            showScene();
        } else if (game_.key(*event, true)) {
            event->accept();
        } else if (event->key() == Qt::Key_Escape && drag_) {
            cancelDrag();
            showMessage(QStringLiteral("Transform cancelled."), 4000);
        } else if (event->key() == Qt::Key_Escape && cameraDrag_) {
            releasePointer();
        } else if (undo_ && undo_->isEnabled() && event->matches(QKeySequence::Undo)) {
            undo_->trigger();
        } else if (redo_ && redo_->isEnabled() && event->matches(QKeySequence::Redo)) {
            redo_->trigger();
        } else if (remove_ && remove_->isEnabled() && event->matches(QKeySequence::Delete)) {
            remove_->trigger();
            event->accept();
        } else if (!game_.active() && !drag_ && !cameraDrag_ && nudgeCamera(*event)) {
            event->accept();
        } else if (previewRuntime_ && !cameraDrag_ && event->modifiers() == Qt::NoModifier &&
                   (event->key() == Qt::Key_Home || event->key() == Qt::Key_F)) {
            resetAssetView();
            event->accept();
        } else if (editingScene() && !cameraDrag_ && event->modifiers() == Qt::NoModifier) {
            const auto tool = std::ranges::find(kTransformTools, static_cast<Qt::Key>(event->key()), &TransformToolControl::key);
            if (event->key() == Qt::Key_End && !drag_ && snapToSurface_ && snapToSurface_->isEnabled()) {
                if (!event->isAutoRepeat()) snapToSurface_->trigger();
                event->accept();
                return;
            }
            if (event->key() == Qt::Key_G && sceneGuides_) {
                if (!event->isAutoRepeat()) sceneGuides_->trigger();
                event->accept();
            } else if (event->key() == Qt::Key_F) {
                frameSelection();
                event->accept();
            } else if (event->key() == Qt::Key_Home) {
                resetView();
                event->accept();
            } else if (tool != kTransformTools.end()) {
                selectTransformTool(*tool);
                event->accept();
            } else {
                QWindow::keyPressEvent(event);
            }
        } else {
            QWindow::keyPressEvent(event);
        }
    }

    void keyReleaseEvent(QKeyEvent* event) override {
        if (cameraFlightKey(*event, false) || game_.key(*event, false)) {
            event->accept();
        } else {
            QWindow::keyReleaseEvent(event);
        }
    }

    void wheelEvent(QWheelEvent* event) override {
        if (game_.active()) {
            game_.wheel(*event, devicePixelRatio());
        } else if (!drag_ && !brushStroke_) {
            const auto steps = event->angleDelta().y() != 0
                ? static_cast<float>(event->angleDelta().y()) / 120.0f
                : static_cast<float>(event->pixelDelta().y()) / 40.0f;
            if (steps == 0.0f) return;
            hoveredHandle_.reset();
            if (flyingCamera() && cameraSpeed_) {
                advanceCameraFlight();
                cameraSpeed_->setValue(cameraSpeed_->value() * std::pow(1.25, steps));
                showMessage(QStringLiteral("Camera speed %1 m/s").arg(cameraSpeed_->value(), 0, 'f', 2), 1800);
            } else if (previewRuntime_ || projection() == EditorSceneProjection::Plan) {
                navigationCamera().zoom(steps);
            } else if (!cameraDrag_) {
                stopViewingCamera();
                camera_.fly({0, 0, 1}, steps * flightSpeed() * 0.22f);
            }
            event->accept();
        } else {
            QWindow::wheelEvent(event);
        }
    }

#ifdef _WIN32
    bool nativeEvent(const QByteArray& type, void* message, qintptr* result) override {
        if (static_cast<const MSG*>(message)->message == WM_CAPTURECHANGED) {
            clearCameraDrag();
            // Qt can release capture before delivering the normal button-up event.
            if (drag_ && GetKeyState(VK_LBUTTON) < 0) {
                cancelDrag();
            }
        }
        return QWindow::nativeEvent(type, message, result);
    }
#endif

    EditorProjectLayoutObject selectedObject() const {
        if (selectedIds_.size() == 1) {
            const auto& id = selectedIds_.front();
            const auto matches = [&id](const EditorProjectLayoutObject& object) {
                return object.stableId && id == object.stableId;
            };
            const auto count = runtime_.layoutObjectCount();
            if (selectedIndex_ < count) {
                const auto object = runtime_.layoutObject(selectedIndex_);
                if (matches(object)) {
                    return object;
                }
            }
            for (std::size_t index = 0; index < count; ++index) {
                const auto object = runtime_.layoutObject(index);
                if (matches(object)) {
                    selectedIndex_ = index;
                    return object;
                }
            }
        }
        return {.capabilities = 0u};
    }

    const char* singleSelectedId() const {
        return selectedIds_.size() == 1 ? selectedIds_.front().constData() : nullptr;
    }

    const char* pickSceneMarker(QPointF position) const {
        const char* picked = nullptr;
        qreal nearest = qt::kScenePickRadius;
        const auto count = runtime_.layoutObjectCount();
        for (std::size_t index = 0; index < count; ++index) {
            const auto object = runtime_.layoutObject(index);
            if (const auto center = qt::sceneObjectCenter(object, pixelSize_, pixelRatio_)) {
                const auto offset = position - *center;
                const qreal distance = std::hypot(offset.x(), offset.y());
                if (distance < nearest) {
                    nearest = distance;
                    picked = object.stableId;
                }
            }
        }
        return picked;
    }

    void selectInScene(QPointF position, bool toggle, bool choose) {
        if (!hierarchy_) return;
        const auto* marker = pickSceneMarker(position);
        if (project_.pickScene) {
            const auto physical = position * pixelRatio_;
            const EditorSceneAssetDrop pixel{static_cast<float>(physical.x()), static_cast<float>(physical.y()),
                                             pixelSize_.width(), pixelSize_.height()};
            std::vector<ScenePick> hits;
            if (project_.pickScene(&runtime_, &pixel, marker, &hits)) {
                const auto scene = sceneId_;
                qt::GameStartChoice play;
                const bool offer = choose && project_.sceneStarts && !game_.needsSceneReloadBeforeLivePlay() &&
                    project_.sceneStarts->query(&runtime_, pixel, play.request);
                const auto target = qt::pickSceneEntry(hits, choose, mapToGlobal(position.toPoint()), workspace_,
                                                       offer ? &play : nullptr);
                if (!editingScene() || scene != sceneId_) return;
                if (play.chosen) startOrPause(&play.request);
                else if (target && hierarchy_) hierarchy_->selectObject(*target, toggle);
                else if (choose && hits.empty() && !offer) showMessage(QStringLiteral("No objects under the pointer."), 3000);
                return;
            }
        }
        hierarchy_->selectObject(marker ? QByteArray(marker) : QByteArray{}, toggle);
    }

    bool editingScene() const { return !game_.active() && !previewRuntime_; }

    bool restoreSceneCamera(const EditorSceneCameraPose& pose) {
        if (!editingScene()) {
            return false;
        }
        cancelDrag();
        releasePointer();
        hoveredHandle_.reset();
        return camera_.restoreView(pose);
    }

    void saveCameraBookmark() {
        if (!workspace_ || !editingScene()) {
            return;
        }
        const auto scene = QString::fromStdString(sceneId_);
        const auto pose = camera_.viewPose();
        bool accepted = false;
        const auto name = QInputDialog::getText(workspace_, QStringLiteral("Save Camera Bookmark"),
            QStringLiteral("Bookmark name"), QLineEdit::Normal, {}, &accepted).trimmed();
        if (!accepted || !workspace_ || !editingScene() || scene != QString::fromStdString(sceneId_)) {
            return;
        }
        if (name.isEmpty()) {
            showMessage(QStringLiteral("Enter a name to save a camera bookmark."), 5000);
        } else if (workspace_->saveSceneCameraBookmark(scene, name, pose)) {
            showMessage(QStringLiteral("Saved camera bookmark %1.").arg(name), 4000);
        } else {
            showMessage(QStringLiteral("The camera bookmark could not be saved."), 5000);
        }
    }

    void populateCameraBookmarks(QMenu& menu) {
        menu.clear();
        if (!workspace_ || !editingScene()) {
            return;
        }
        const auto scene = QString::fromStdString(sceneId_);
        for (const auto& bookmark : workspace_->sceneCameraBookmarks(scene)) {
            auto label = bookmark.name;
            label.replace(QStringLiteral("&"), QStringLiteral("&&"));
            auto* action = menu.addAction(label);
            connect(action, &QAction::triggered, this, [this, scene, bookmark] {
                if (scene == QString::fromStdString(sceneId_) && restoreSceneCamera(bookmark.pose)) {
                    showMessage(QStringLiteral("Restored camera bookmark %1.").arg(bookmark.name), 4000);
                }
            });
        }
        if (menu.isEmpty()) {
            menu.addAction(QStringLiteral("No bookmarks for this scene"))->setEnabled(false);
        }
    }

    void removeCameraBookmark() {
        if (!workspace_ || !editingScene()) {
            return;
        }
        const auto scene = QString::fromStdString(sceneId_);
        QStringList names;
        for (const auto& bookmark : workspace_->sceneCameraBookmarks(scene)) {
            names.append(bookmark.name);
        }
        if (names.isEmpty()) {
            showMessage(QStringLiteral("No camera bookmarks for this scene."), 4000);
            return;
        }
        bool accepted = false;
        const auto name = QInputDialog::getItem(workspace_, QStringLiteral("Remove Camera Bookmark"),
            QStringLiteral("Bookmark"), names, 0, false, &accepted);
        if (!accepted || !workspace_ || !editingScene() || scene != QString::fromStdString(sceneId_)) {
            return;
        }
        showMessage(workspace_->removeSceneCameraBookmark(scene, name)
            ? QStringLiteral("Removed camera bookmark %1.").arg(name)
            : QStringLiteral("The camera bookmark could not be removed."), 5000);
    }

    void beginSceneView() {
        if (cutaway_) cutaway_->setChecked(false);
        if (!camera_.setHome(project_.beginSceneView())) {
            std::cerr << "[Qt Scene] Invalid project camera pose. Using the default camera.\n";
        }
        if (workspace_) {
            if (const auto remembered = workspace_->sceneCamera(QString::fromStdString(sceneId_))) {
                camera_.restoreView(*remembered);
            }
        }
    }

    std::optional<EditorSceneWorldBounds> selectionBounds() const {
        std::optional<EditorSceneWorldBounds> combined;
        for (const auto& id : selectedIds_) {
            const auto bounds = project_.worldBounds(id.constData());
            if (!bounds) {
                continue;
            }
            if (!combined) {
                combined = bounds;
                continue;
            }
            for (std::size_t axis = 0; axis < combined->minimum.size(); ++axis) {
                combined->minimum[axis] = std::min(combined->minimum[axis], bounds->minimum[axis]);
                combined->maximum[axis] = std::max(combined->maximum[axis], bounds->maximum[axis]);
            }
        }
        return combined;
    }

    void frameSelection() {
        if (!editingScene()) {
            return;
        }
        cancelDrag();
        releasePointer();
        const auto bounds = selectionBounds();
        if (!bounds || !camera_.frame(*bounds)) {
            showMessage(QStringLiteral("The selection cannot be framed."), 5000);
            return;
        }
        hoveredHandle_.reset();
        requestActivate();
        showMessage(QStringLiteral("Framed selection."), 3000);
    }

    void resetView() {
        if (!editingScene()) {
            return;
        }
        cancelDrag();
        releasePointer();
        if (cutaway_) cutaway_->setChecked(false);
        camera_.reset();
        hoveredHandle_.reset();
        requestActivate();
        showMessage(QStringLiteral("Scene camera reset."), 3000);
    }

    void resetAssetView() {
        releasePointer();
        previewCameraNeedsReset_ = true;
        requestActivate();
    }

    void selectTransformTool(const TransformToolControl& control) {
        const auto object = gizmoObject();
        if (!editingScene() || brushModeActive() ||
            (!selectedIds_.isEmpty() && !(object.capabilities & qt::transformCapability(control.tool)))) {
            return;
        }
        cancelDrag();
        hoveredHandle_.reset();
        transformTool_ = control.tool;
        toolButtons_[static_cast<std::size_t>(transformTool_)]->setChecked(true);
        showMessage(QString::fromLatin1(control.hint), 5000);
    }

    EditorProjectLayoutObject gizmoObject() const {
        if (selectedIds_.size() <= 1) return selectedObject();
        if (!project_.applySceneTransforms || !sceneTransforms_.supportsBatchPreview()) return {.capabilities = 0};
        std::vector<EditorProjectLayoutObject> objects;
        objects.reserve(static_cast<std::size_t>(selectedIds_.size()));
        std::string coordinates;
        const auto count = runtime_.layoutObjectCount();
        for (std::size_t i = 0; i < count; ++i) {
            auto object = runtime_.layoutObject(i);
            if (!object.stableId) continue;
            const auto id = std::ranges::lower_bound(selectedIds_, QByteArray(object.stableId));
            if (id == selectedIds_.end() || *id != object.stableId) continue;
            if (!object.coordinateSystem || !*object.coordinateSystem) return {.capabilities = 0};
            if (objects.empty()) coordinates = object.coordinateSystem;
            if (coordinates != object.coordinateSystem) return {.capabilities = 0};
            object.stableId = id->constData();
            object.coordinateSystem = coordinates.c_str();
            objects.push_back(object);
        }
        if (objects.size() != static_cast<std::size_t>(selectedIds_.size())) return {.capabilities = 0};
        return qt::groupMoveHandle(objects, pixelSize_, pixelRatio_);
    }

    std::optional<qt::TransformGizmo> transformGizmo(const EditorProjectLayoutObject& object) const {
        if (brushModeActive()) return std::nullopt;
        return qt::TransformGizmo::project(object, transformTool_, pixelSize_, pixelRatio_);
    }

    bool beginDrag(QPointF position) {
        cancelDrag();
        const auto object = gizmoObject();
        const auto gizmo = transformGizmo(object);
        const auto handle = gizmo ? gizmo->hit(position) : std::nullopt;
        if (!handle) {
            return false;
        }
        PlacementDrag drag{object, *gizmo, gizmo->beginDrag(*handle, position), {}, {}};
        if (selectedIds_.size() > 1) {
            drag.group = selectedEdits();
            if (drag.group.empty()) return true;
        } else {
            auto target = sceneTransforms_.inspect(object.stableId);
            if (!target) return true;
            drag.target = std::move(*target);
        }
        if (setMouseGrabEnabled(true)) {
            drag_ = std::move(drag);
            setCursor(Qt::ClosedHandCursor);
        }
        return true;
    }

    bool previewDrag(QPointF position, Qt::KeyboardModifiers modifiers) {
        auto& drag = *drag_;
        auto transform = drag.target.transform;
        drag.gizmo.apply(drag.gesture, position, snap_->isChecked() || modifiers.testFlag(Qt::ControlModifier),
                         drag.object, transform);
        std::string error;
        if (!drag.group.empty()) {
            if (!qt::offsetSelection(drag.group, transform.translation)) return true;
            sceneTransforms_.cancel();
            if (sceneTransforms_.previewBatch(drag.group, error)) return true;
            cancelDrag();
            showMessage(QString::fromStdString(error), 8000);
            return false;
        }
        const auto preview = sceneTransforms_.preview(drag.target, transform, error);
        if (preview == SceneTransformPreview::Rejected) {
            cancelDrag();
            showMessage(QString::fromStdString(error), 8000);
            return false;
        }
        if (preview == SceneTransformPreview::Updated) {
            refreshInspector();
        }
        return true;
    }

    void finishDrag(QPointF position, Qt::KeyboardModifiers modifiers) {
        if (!previewDrag(position, modifiers)) {
            return;
        }
        if (!sceneTransforms_.hasPreview()) {
            releaseDrag();
            return;
        }
        std::string error;
        const bool group = !drag_->group.empty();
        if (group) sceneTransforms_.cancel();
        if (!sceneSaved(group ? sceneTransforms_.applyBatch(drag_->group, error) : sceneTransforms_.commit(error))) {
            cancelDrag();
            showMessage(QString::fromStdString(error), 8000);
            return;
        }
        releaseDrag();
        if (group) refreshHierarchy();
        refreshPlacementControls();
        showMessage(QStringLiteral("Transform saved."), 5000);
    }

    void cancelDrag() {
        cancelBrushStroke();
        if (drag_) {
            sceneTransforms_.cancel();
            releaseDrag();
            refreshInspector();
        }
    }

    void releaseDrag() {
        drag_.reset();
        hoveredHandle_.reset();
#ifdef _WIN32
        if (GetCapture() == reinterpret_cast<HWND>(winId())) {
            setMouseGrabEnabled(false);
        }
#else
        setMouseGrabEnabled(false);
#endif
        unsetCursor();
    }

    bool sceneSaved(bool saved) {
        if (saved && sourceMonitor_) {
            sourceMonitor_->sceneSaved();
        }
        return saved;
    }

    void changeHistory(bool redo) {
        cancelDrag();
        std::string error;
        const bool saved = sceneSaved(redo ? sceneTransforms_.redo(error) : sceneTransforms_.undo(error));
        if (saved) {
            refreshHierarchy();
            if (commands_) {
                qt::reloadProjectCommands(*commands_);
            }
        }
        refreshPlacementControls();
        showMessage(saved
            ? (redo ? QStringLiteral("Scene edit redone and saved.") : QStringLiteral("Scene edit undone and saved."))
            : QString::fromStdString(error), 5000);
    }

    void setTransformAxis(const TransformChannel& channel, std::size_t axis, float value) {
        cancelDrag();
        const auto* selected = singleSelectedId();
        if (!editingScene() || !selected) {
            return;
        }
        const auto target = sceneTransforms_.inspect(selected);
        if (!target || !(target->capabilities & channel.capability) || value == (target->transform.*channel.edit)[axis]) {
            return;
        }
        auto edit = target->transform;
        (edit.*channel.edit)[axis] = value;
        std::string error;
        const bool saved = sceneSaved(sceneTransforms_.apply(*target, edit, error));
        refreshPlacementControls();
        showMessage(saved ? QStringLiteral("Transform saved.") : QString::fromStdString(error), 5000);
    }

    void renameSelectedObject() {
        cancelDrag();
        const auto object = selectedObject();
        if (!editingScene() || !inspector_ || !(object.capabilities & EditorProjectLayoutRename)) {
            return;
        }
        const auto name = inspector_->nameField()->text().trimmed().toUtf8();
        std::string error;
        const bool saved = sceneSaved(!name.isEmpty() && runtime_.renameLayoutObject({singleSelectedId(), name.constData()}, &error));
        if (saved) {
            refreshHierarchy();
        }
        refreshPlacementControls();
        showMessage(saved ? QStringLiteral("Object name saved.") : name.isEmpty() ? QStringLiteral("Enter an object name.")
            : QString::fromStdString(error), 5000);
    }

    void setSelectedObjectEnabled(bool enabled) {
        cancelDrag();
        if (!editingScene()) {
            return;
        }
        if (selectedIds_.size() > 1) {
            setSelectionEnabled(enabled);
            return;
        }
        const auto* selected = singleSelectedId();
        if (!selected) {
            return;
        }
        const auto target = sceneTransforms_.inspect(selected);
        if (!target || !(target->capabilities & EditorProjectLayoutSuppress) || enabled == !target->transform.suppressed) {
            return;
        }
        auto edit = target->transform;
        edit.suppressed = !enabled;
        std::string error;
        const bool saved = sceneSaved(sceneTransforms_.apply(*target, edit, error));
        if (saved) {
            hoveredHandle_.reset();
            refreshHierarchy();
        }
        refreshPlacementControls();
        const auto message = enabled ? QStringLiteral("Object enabled.") : QStringLiteral("Object disabled.");
        showMessage(saved ? message : QString::fromStdString(error), 5000);
    }

    std::optional<Qt::CheckState> selectionEnabledState() const {
        if (!project_.applySceneTransforms || selectedIds_.size() < 2) {
            return std::nullopt;
        }
        qsizetype matched = 0;
        qsizetype enabled = 0;
        const auto count = runtime_.layoutObjectCount();
        for (std::size_t index = 0; index < count; ++index) {
            const auto object = runtime_.layoutObject(index);
            if (!object.stableId || !std::ranges::binary_search(selectedIds_, QByteArray(object.stableId))) {
                continue;
            }
            if (!(object.capabilities & EditorProjectLayoutSuppress)) {
                return std::nullopt;
            }
            ++matched;
            if (!object.suppressed) {
                ++enabled;
            }
        }
        if (matched != selectedIds_.size()) {
            return std::nullopt;
        }
        if (enabled == 0) {
            return Qt::Unchecked;
        }
        return enabled == matched ? Qt::Checked : Qt::PartiallyChecked;
    }

    void setSelectionEnabled(bool enabled) {
        if (!project_.applySceneTransforms) {
            return;
        }
        auto selected = inspectSelectedTransforms();
        std::vector<SceneTransformEdit> edits;
        edits.reserve(selected.size());
        for (auto& target : selected) {
            if (!target || !(target->capabilities & EditorProjectLayoutSuppress)) {
                refreshPlacementControls();
                showMessage(QStringLiteral("The selection is no longer editable together."), 5000);
                return;
            }
            if (target->transform.suppressed == enabled) {
                auto edit = target->transform;
                edit.suppressed = !enabled;
                edits.push_back({std::move(*target), edit});
            }
        }
        if (edits.empty()) {
            refreshPlacementControls();
            return;
        }
        std::string error;
        const bool saved = sceneSaved(sceneTransforms_.applyBatch(edits, error));
        if (saved) {
            hoveredHandle_.reset();
            refreshHierarchy();
        }
        refreshPlacementControls();
        const auto message = enabled ? QStringLiteral("Enabled %1 objects and saved the scene.").arg(edits.size())
                                     : QStringLiteral("Disabled %1 objects and saved the scene.").arg(edits.size());
        showMessage(saved ? message : QString::fromStdString(error), 5000);
    }

    std::vector<std::optional<SceneTransformTarget>> inspectSelectedTransforms() const {
        std::vector<std::string_view> ids;
        ids.reserve(static_cast<std::size_t>(selectedIds_.size()));
        for (const auto& id : selectedIds_) {
            ids.emplace_back(id.constData(), static_cast<std::size_t>(id.size()));
        }
        return sceneTransforms_.inspectBatch(ids);
    }

    void saveSelectionSet() {
        if (!editingScene() || selectedIds_.isEmpty()) {
            return;
        }
        cancelDrag();
        bool accepted = false;
        const auto name = QInputDialog::getText(workspace_, QStringLiteral("Save Selection Set"),
            QStringLiteral("Name"), QLineEdit::Normal, {}, &accepted).trimmed();
        if (!accepted) {
            return;
        }
        if (name.isEmpty()) {
            showMessage(QStringLiteral("Enter a name to save a selection set."), 5000);
        } else if (workspace_->saveSceneSelectionSet(QString::fromStdString(sceneId_), name, selectedIds_)) {
            showMessage(QStringLiteral("Saved %1 with %2 selected objects.").arg(name).arg(selectedIds_.size()), 5000);
        } else {
            showMessage(QStringLiteral("The selection set could not be saved."), 5000);
        }
    }

    void chooseSelectionSet(bool remove) {
        if (!editingScene() || !hierarchy_) {
            return;
        }
        cancelDrag();
        const auto scene = QString::fromStdString(sceneId_);
        const auto sets = workspace_->sceneSelectionSets(scene);
        if (sets.empty()) {
            showMessage(QStringLiteral("No saved selection sets in this scene."), 5000);
            return;
        }
        QStringList names;
        for (const auto& set : sets) {
            names.push_back(set.name);
        }
        bool accepted = false;
        const auto name = QInputDialog::getItem(workspace_, remove ? QStringLiteral("Remove Selection Set")
            : QStringLiteral("Select Saved Set"), QStringLiteral("Selection set"), names, 0, false, &accepted);
        if (!accepted) {
            return;
        }
        if (remove) {
            showMessage(workspace_->removeSceneSelectionSet(scene, name)
                ? QStringLiteral("Removed selection set %1.").arg(name)
                : QStringLiteral("The selection set could not be removed."), 5000);
            return;
        }

        const auto set = std::ranges::find(sets, name, &qt::SceneSelectionSet::name);
        if (set == sets.end()) {
            return;
        }
        std::vector<std::string_view> ids;
        ids.reserve(static_cast<std::size_t>(set->objectIds.size()));
        for (const auto& id : set->objectIds) {
            ids.emplace_back(id.constData(), static_cast<std::size_t>(id.size()));
        }
        const auto live = sceneTransforms_.inspectBatch(ids);
        QList<QByteArray> selection;
        for (std::size_t index = 0; index < live.size(); ++index) {
            if (live[index]) {
                selection.push_back(set->objectIds[static_cast<qsizetype>(index)]);
            }
        }
        if (selection.isEmpty()) {
            showMessage(QStringLiteral("The objects in %1 are unavailable in this scene.").arg(name), 5000);
            return;
        }
        refreshHierarchy(selection, true);
        showMessage(QStringLiteral("Selected %1 of %2 objects from %3.")
            .arg(selectedIds_.size()).arg(set->objectIds.size()).arg(name), 5000);
    }

    void reparentSelectedObject() {
        if (inspector_) reparentObject(QByteArray(singleSelectedId()), inspector_->folderField()->text());
    }

    bool reparentObject(const QByteArray& id, const QString& folder) {
        cancelDrag();
        const auto object = selectedObject();
        if (!editingScene() || id.isEmpty() || id != singleSelectedId() || !(object.capabilities & EditorProjectLayoutReparent)) {
            return false;
        }
        const auto path = folder.trimmed().toUtf8();
        std::string error;
        const bool saved = sceneSaved(runtime_.reparentLayoutObject({id.constData(), path.constData()}, &error));
        if (saved) {
            refreshHierarchy(selectedIds_, true);
        }
        refreshPlacementControls();
        showMessage(saved ? QStringLiteral("Object moved and saved.") : QString::fromStdString(error), 5000);
        return saved;
    }

    static std::vector<const char*> objectIds(const QList<QByteArray>& selection) {
        std::vector<const char*> ids;
        ids.reserve(static_cast<std::size_t>(selection.size()));
        for (const auto& id : selection) ids.push_back(id.constData());
        return ids;
    }

    bool canRepeatSelection() const {
        if (!project_.repeatTools || selectedIds_.isEmpty()) return false;
        const auto ids = objectIds(selectedIds_);
        return project_.repeatTools->maxCopies(&runtime_, ids.data(), ids.size()) > 0;
    }

    void repeatSelectedObjects() {
        cancelDrag();
        if (!editingScene() || !canRepeatSelection()) return;
        const auto selection = selectedIds_;
        const auto ids = objectIds(selection);
        const auto first = sceneTransforms_.inspect(ids.front());
        if (!first) return;
        std::vector<std::string> created;
        const bool saved = qt::showRepeatSelectionDialog(*workspace_, QString::fromStdString(first->coordinateSystem),
            ids, runtime_, *project_.repeatTools, created, project_.measureSceneMesh);
        if (sceneSaved(saved)) {
            QList<QByteArray> copies;
            for (const auto& id : created) copies.push_back(QByteArray::fromStdString(id));
            std::ranges::sort(copies);
            refreshHierarchy(copies, true);
            showMessage(QStringLiteral("Created %1 objects in one scene edit.").arg(copies.size()), 5000);
        }
        refreshPlacementControls();
    }

    void duplicateSelectedObject() {
        cancelDrag();
        if (!editingScene() || !(selectedObject().capabilities & EditorProjectLayoutDuplicate)) {
            return;
        }
        std::string createdId;
        std::string error;
        const bool saved = sceneSaved(runtime_.duplicateLayoutObject(singleSelectedId(), &createdId, &error));
        if (saved) {
            if (createdId.empty()) {
                refreshHierarchy();
            } else {
                refreshHierarchy({QByteArray::fromStdString(createdId)}, true);
            }
        }
        refreshPlacementControls();
        showMessage(saved ? QStringLiteral("Object duplicated and saved.") : QString::fromStdString(error), 5000);
    }

    struct PositionSelection {
        QString coordinateSystem;
        std::array<bool, 3> editableAxes{true, true, true};
    };

    std::optional<PositionSelection> positionSelection() const {
        if (!project_.applySceneTransforms || selectedIds_.empty()) {
            return std::nullopt;
        }
        std::string coordinateSystem;
        PositionSelection selection;
        qsizetype eligible = 0;
        const bool single = selectedIds_.size() == 1;
        const auto count = single ? 1u : runtime_.layoutObjectCount();
        for (std::size_t index = 0; index < count; ++index) {
            const auto object = single ? selectedObject() : runtime_.layoutObject(index);
            if (!object.stableId || !std::ranges::binary_search(selectedIds_, QByteArray(object.stableId))) {
                continue;
            }
            if (!(object.capabilities & EditorProjectLayoutTranslate) || object.useGridTranslationEditor ||
                !object.coordinateSystem || !*object.coordinateSystem ||
                (!coordinateSystem.empty() && coordinateSystem != object.coordinateSystem)) {
                return std::nullopt;
            }
            if (coordinateSystem.empty()) {
                coordinateSystem = object.coordinateSystem;
            }
            for (std::size_t axis = 0; axis < selection.editableAxes.size(); ++axis) {
                selection.editableAxes[axis] = selection.editableAxes[axis] &&
                    editorProjectLayoutCanTranslateAxis(object.capabilities, axis);
            }
            ++eligible;
        }
        if (eligible != selectedIds_.size() ||
            std::ranges::none_of(selection.editableAxes, [](bool editable) { return editable; })) {
            return std::nullopt;
        }
        selection.coordinateSystem = QString::fromStdString(coordinateSystem);
        return selection;
    }

    std::vector<SceneTransformEdit> selectedEdits() {
        auto selected = inspectSelectedTransforms();
        std::vector<SceneTransformEdit> edits;
        edits.reserve(selected.size());
        for (auto& target : selected) {
            if (!target) {
                showMessage(QStringLiteral("An object in the selection is no longer available."), 5000);
                return {};
            }
            const auto transform = target->transform;
            edits.push_back({std::move(*target), transform});
        }
        return edits;
    }

    void checkSelectedPlacement() {
        if (!editingScene() || drag_ || cameraDrag_) return;
        const auto edits = selectedEdits();
        if (edits.empty()) return;
        qt::PlacementSelection selection;
        if (sceneSaved(qt::showPlacementCheck(*workspace_, edits, sceneTransforms_, runtime_,
                                             project_.resolveSurfaceSnap, project_.checkPlacement, selection))) {
            refreshHierarchy();
            showMessage(QStringLiteral("Snapped the selection and saved the scene."), 5000);
        } else if (!selection.ids.empty()) {
            QList<QByteArray> ids;
            for (const auto& id : selection.ids) ids.push_back(QByteArray::fromStdString(id));
            std::ranges::sort(ids);
            refreshHierarchy(ids, true);
            if (selection.framePair) {
                if (selectedIds_ == ids) {
                    if (collisionPreview_) collisionPreview_->setChecked(true);
                    frameSelection();
                    if (cutaway_ && cutaway_->isEnabled()) {
                        cutaway_->setChecked(true);
                        showMessage(QStringLiteral("Framed pair. Click Exit Cutaway to restore the foreground."), 5500);
                    }
                } else {
                    showMessage(QStringLiteral("Cannot find both objects. Check placement again."), 5000);
                }
            }
        }
        refreshPlacementControls();
    }

    void snapSelectionToSurface() {
        if (!editingScene() || drag_ || cameraDrag_) return;
        const auto edits = selectedEdits();
        if (edits.empty()) return;
        std::string error;
        const auto moved = sceneTransforms_.snapToSurface(edits, project_.resolveSurfaceSnap, error);
        if (!moved) {
            showMessage(QString::fromStdString(error), 6500);
        } else if (!*moved) {
            showMessage(QStringLiteral("The selection is already on its supporting surfaces."), 4000);
        } else {
            sceneSaved(true);
            refreshHierarchy();
            refreshPlacementControls();
            showMessage(QStringLiteral("Snapped %1 of %2 to the surface below and saved the scene.")
                .arg(*moved).arg(edits.size()), 5000);
        }
    }

    void editSelectedPositions(bool arrange) {
        cancelDrag();
        const auto selection = positionSelection();
        if (!editingScene() || !selection) return;
        auto edits = selectedEdits();
        if (edits.empty()) return;

        const auto showDialog = arrange ? qt::showArrangeSelectionDialog : qt::showTranslateSelectionDialog;
        if (sceneSaved(showDialog(*workspace_, selection->coordinateSystem, selection->editableAxes, edits, sceneTransforms_))) {
            refreshHierarchy();
            refreshPlacementControls();
            const auto operation = arrange ? QStringLiteral("Arranged %1 objects and saved the scene.")
                                           : QStringLiteral("Moved %1 objects and saved the scene.");
            showMessage(edits.size() == 1 ? QStringLiteral("Moved object and saved the scene.")
                                          : operation.arg(edits.size()), 5000);
        }
    }

    void reviewTransformPlan() {
        cancelDrag();
        if (!editingScene()) {
            return;
        }
        const auto path = QFileDialog::getOpenFileName(workspace_, QStringLiteral("Open Scene Transform Plan"),
            QFileInfo(project_.path).absolutePath(), QStringLiteral("JSON plans (*.json)"));
        if (path.isEmpty()) {
            return;
        }
        try {
            const auto plan = GuardedSceneTransformPlan::read(QFileInfo(path).filesystemFilePath());
            QString error;
            if (sceneSaved(qt::reviewSceneTransformPlan(*workspace_, plan, project_.descriptor.projectId, sceneId_,
                                                       sceneTransforms_, error))) {
                refreshHierarchy();
                refreshPlacementControls();
                showMessage(QStringLiteral("Scene transform plan saved."), 5000);
            } else if (!error.isEmpty()) {
                showMessage(error, 10000);
            }
        } catch (const std::exception& error) {
            showMessage(QString::fromUtf8(error.what()), 10000);
        }
    }

    void reviewAssetPlacement() {
        cancelDrag();
        if (!editingScene() || !assets_) {
            return;
        }
        const auto path = QFileDialog::getOpenFileName(workspace_, QStringLiteral("Open Asset Placement Plan"),
            QFileInfo(project_.path).absolutePath(), QStringLiteral("JSON plans (*.json)"));
        if (path.isEmpty()) {
            return;
        }
        try {
            const auto plan = GuardedAssetPlacementPlan::read(QFileInfo(path).filesystemFilePath());
            const auto resolve = [&]() -> const WorkspaceAsset& {
                return plan.resolve(project_.descriptor.projectId, sceneId_, qt::assetBrowserAssets(*assets_), runtime_);
            };
            const auto asset = resolve();
            if (asset.previewable3d) {
                previewAsset(asset);
            }
            QMessageBox review(QMessageBox::Question, QStringLiteral("Review Asset Placement"),
                QStringLiteral("Add %1 to the current scene?").arg(QString::fromStdString(asset.displayName)),
                QMessageBox::Cancel, workspace_);
            review.setTextFormat(Qt::PlainText);
            review.setInformativeText(QString::fromStdString(asset.id));
            auto* add = review.addButton(QStringLiteral("Add to Scene"), QMessageBox::AcceptRole);
            review.setDefaultButton(QMessageBox::Cancel);
            review.exec();
            if (review.clickedButton() == add) {
                const auto approved = resolve();
                placeAsset(approved);
            } else if (previewRuntime_) {
                showScene();
            }
        } catch (const std::exception& error) {
            if (previewRuntime_) {
                showScene();
            }
            showMessage(QString::fromUtf8(error.what()), 10000);
        }
    }

    bool canDeleteSelection() const {
        if (selectedIds_.size() <= 1) {
            return (selectedObject().capabilities & EditorProjectLayoutDelete) != 0;
        }
        constexpr std::uint32_t capabilities = EditorProjectLayoutDelete | EditorProjectLayoutBatchDelete;
        qsizetype eligible = 0;
        const auto count = runtime_.layoutObjectCount();
        for (std::size_t index = 0; index < count; ++index) {
            const auto object = runtime_.layoutObject(index);
            if (object.stableId && std::ranges::binary_search(selectedIds_, QByteArray(object.stableId))) {
                if ((object.capabilities & capabilities) != capabilities) {
                    return false;
                }
                ++eligible;
            }
        }
        return eligible == selectedIds_.size();
    }

    void deleteSelectedObjects() {
        cancelDrag();
        if (!editingScene() || !canDeleteSelection()) {
            return;
        }
        const auto count = selectedIds_.size();
        std::string error;
        bool saved = false;
        if (count == 1) {
            saved = runtime_.deleteLayoutObject(singleSelectedId(), &error);
        } else {
            const auto ids = objectIds(selectedIds_);
            saved = runtime_.deleteLayoutObjects(ids.data(), ids.size(), &error);
        }
        refreshHierarchy();
        refreshPlacementControls();
        const auto message = count == 1 ? QStringLiteral("Object deleted and saved.")
            : QStringLiteral("%1 objects deleted and saved.").arg(count);
        showMessage(sceneSaved(saved) ? message : QString::fromStdString(error), 5000);
    }

    void refreshHierarchy() { refreshHierarchy(selectedIds_); }

    void refreshHierarchy(const QList<QByteArray>& preferredIds, bool reveal = false) {
        if (hierarchy_) {
            selectObjects(hierarchy_->refresh(preferredIds, reveal), false);
        }
        if (assets_) qt::refreshAssetBrowserUsage(*assets_);
    }

    void resetTransform() {
        cancelDrag();
        const auto object = selectedObject();
        if (!editingScene() || !(object.capabilities & EditorProjectLayoutReset) || !object.hasOverride) {
            return;
        }
        std::string error;
        const bool saved = sceneSaved(runtime_.resetLayoutObjectOverride(singleSelectedId(), &error));
        if (saved) {
            refreshHierarchy();
        }
        refreshPlacementControls();
        showMessage(saved ? QStringLiteral("Transform reset.") : QString::fromStdString(error), 5000);
        if (saved) {
            requestActivate();
        }
    }

    void refreshInspector() {
        if (inspector_) {
            inspector_->showObject(selectedObject(), selectedIds_.size(), selectionEnabledState());
            refreshActorDetails();
        }
    }

    bool findActorCamera(const QByteArray& id, EditorSceneCameraPose& pose) const {
        return !id.isEmpty() && project_.actorTools && project_.actorTools->cameraPose &&
            project_.actorTools->cameraPose(&runtime_, id.constData(), &pose);
    }

    std::optional<MeshTintSelection> inspectMeshTint() const {
        const auto* tools = project_.meshTintTools;
        if (!editingScene() || !tools || selectedIds_.isEmpty()) return std::nullopt;
        MeshTintSelection result;
        if (!tools->inspect(&runtime_, objectIds(selectedIds_), &result)) return std::nullopt;
        return result;
    }

    void selectSameMesh() {
        if (const auto state = inspectMeshTint(); state && !state->sameMeshIds.empty()) {
            QList<QByteArray> ids;
            for (const auto& id : state->sameMeshIds) ids.append(QByteArray::fromStdString(id));
            refreshHierarchy(ids, true);
        }
    }

    void editSharedProperties() {
        cancelDrag();
        const auto* tools = project_.sharedProperties;
        if (!editingScene() || !tools || selectedIds_.size() < 2) return;
        std::vector<qt::PropertyTarget> targets;
        const auto count = runtime_.layoutObjectCount();
        for (std::size_t index = 0; index < count; ++index) {
            const auto object = runtime_.layoutObject(index);
            const QByteArray id(object.stableId);
            if (id.isEmpty() || !std::ranges::binary_search(selectedIds_, id)) continue;
            const auto name = objectDisplayName(object);
            if ((object.capabilities & EditorProjectLayoutReadOnlyDetails) || !tools->available(&runtime_, id.constData())) {
                showMessage(QStringLiteral("%1 does not support shared edits. Remove it from the selection.").arg(name), 6000);
                return;
            }
            auto details = readActorDetails(runtime_, project_.actorTools, project_.actorInspector, id.constData());
            if (!details) {
                showMessage(QStringLiteral("Could not read the Inspector for %1.").arg(name), 5000);
                return;
            }
            targets.push_back({id.toStdString(), name.toStdString(), std::move(*details)});
        }
        if (targets.size() != static_cast<std::size_t>(selectedIds_.size())) {
            showMessage(QStringLiteral("The selection changed. Select the objects again."), 5000);
            return;
        }
        std::string error;
        if (sceneSaved(qt::editSharedProperties(*workspace_, runtime_, *tools, targets, error))) {
            refreshHierarchy(selectedIds_, true);
            showMessage(QStringLiteral("Saved the shared property."), 5000);
        } else if (!error.empty()) {
            showMessage(QString::fromStdString(error), 6000);
        }
        refreshPlacementControls();
    }

    void editFixtureLights() {
        cancelDrag();
        const auto* tools = project_.fixtureLightTools;
        if (!editingScene() || !tools) return;
        std::vector<std::string> reveal;
        if (sceneSaved(qt::editFixtureLights(*workspace_, runtime_, *tools, objectIds(selectedIds_), reveal))) {
            refreshHierarchy(selectedIds_, true);
            showMessage(QStringLiteral("Saved the fixture lights."), 5000);
        } else if (!reveal.empty()) {
            QList<QByteArray> ids;
            for (const auto& id : reveal) ids.push_back(QByteArray::fromStdString(id));
            std::ranges::sort(ids);
            refreshHierarchy(ids, true);
        }
        refreshPlacementControls();
    }

    void editAttachments() {
        cancelDrag();
        const auto* tools = project_.attachmentTools;
        if (!editingScene() || !tools) return;
        const auto selected = selectedIds_;
        const auto ids = objectIds(selected);
        SceneAttachmentSelection state;
        std::string error;
        if (!tools->inspect(&runtime_, ids, &state, &error)) {
            showMessage(QString::fromStdString(error), 5000);
            return;
        }
        const auto parent = qt::chooseSceneParent(workspace_, state);
        if (!parent) return;
        if (!editingScene() || selected != selectedIds_) {
            showMessage(QStringLiteral("The selection changed. Reopen Edit Attachments."), 5000);
            return;
        }
        const bool saved = sceneSaved(tools->apply(&runtime_, ids, state, parent->c_str(), &error));
        if (saved) refreshHierarchy(selected, true);
        refreshPlacementControls();
        showMessage(saved ? QStringLiteral("Attachments saved. World transforms preserved.")
                          : QString::fromStdString(error), 5000);
    }

    void editMeshMaterial() {
        cancelDrag();
        const auto* tools = project_.meshMaterialTools;
        const auto selected = selectedIds_;
        MeshMaterialSelection state;
        if (!editingScene() || !tools || !tools->inspect(&runtime_, objectIds(selected), &state)) return;
        // Copy IDs only. The Content Browser can refresh while the picker is open.
        qt::PublishedMeshMaterials library;
        library.runtime = &runtime_;
        library.inspect = project_.inspectPublishedMaterials;
        if (assets_ && library.inspect) {
            for (const auto& asset : qt::assetBrowserAssets(*assets_)) {
                if (!asset.staticImportMount.empty() && asset.sceneInstantiable &&
                    library.inspect(&runtime_, asset.id.c_str(), nullptr, nullptr)) {
                    library.assets.push_back(asset.id);
                }
            }
        }
        const auto edit = qt::chooseMeshMaterial(workspace_, state, &library);
        if (!edit) return;
        if (!editingScene() || selected != selectedIds_) {
            showMessage(QStringLiteral("The selection changed. Reopen Assign Material."), 6000);
            return;
        }
        std::string error;
        for (auto& source : library.chosen) state.sources.push_back(std::move(source));
        const bool saved = sceneSaved(tools->apply(&runtime_, objectIds(selected), state, *edit, &error));
        refreshPlacementControls();
        showMessage(saved ? QStringLiteral("Material saved. Undo restores the previous assignment.")
                          : QString::fromStdString(error), 5000);
    }

    void editMeshTint() {
        cancelDrag();
        const auto state = inspectMeshTint();
        if (!state) return;
        const auto selected = selectedIds_;
        MeshTintSurfaces surfaces;
        const auto* tools = project_.meshSlotTintTools;
        if (tools && !tools->inspect(&runtime_, objectIds(selected), &surfaces)) surfaces = {};
        const auto edit = qt::chooseMeshTint(workspace_, *state, static_cast<int>(selected.size()), surfaces);
        if (!edit) return;
        if (selected != selectedIds_ || state != inspectMeshTint()) {
            showMessage(QStringLiteral("The selection or its tints changed. Reopen Material Tint."), 6000);
            return;
        }
        std::string error;
        const bool saved = sceneSaved(edit->slot
            ? tools && tools->apply(&runtime_, objectIds(selected), surfaces, *edit->slot, edit->edit, &error)
            : project_.meshTintTools->apply(&runtime_, objectIds(selected), edit->edit, &error));
        refreshPlacementControls();
        showMessage(saved ? QStringLiteral("Material tint saved. Undo restores the previous colors and links.")
                          : QString::fromStdString(error), 5000);
    }

    void editActorLinks() {
        const auto* tools = project_.actorAuthoring;
        if (!editingScene() || selectedIds_.size() != 1 || !tools || !tools->describeLinks || !tools->setLink) return;
        const auto actor = selectedIds_.front();
        std::string records;
        if (!tools->describeLinks(&runtime_, actor.constData(), &records)) return;
        const auto links = nlohmann::json::parse(records, nullptr, false);
        if (!links.is_array() || links.empty()) {
            showMessage(QStringLiteral("This actor has no asset or gameplay links."), 4500);
            return;
        }
        QStringList labels;
        for (const auto& link : links) labels.append(QString::fromStdString(link.at("label").get<std::string>()));
        bool accepted=false;
        const auto property=QInputDialog::getItem(workspace_,QStringLiteral("Actor Links"),
            QStringLiteral("Property"),labels,0,false,&accepted);
        if (!accepted) return;
        const auto& link=links[static_cast<std::size_t>(labels.indexOf(property))];
        const auto key=link.at("id").get<std::string>();
        const auto current=link.at("value").get<std::string>();
        const auto& options=link.at("options");
        QStringList choices;
        int index=0;
        for (const auto& option : options) {
            const auto id=option.at("id").get<std::string>();
            if (id==current) index=choices.size();
            const auto name=QString::fromStdString(option.at("label").get<std::string>());
            choices.append(id.empty()?name:QStringLiteral("%1 (%2)").arg(name,QString::fromStdString(id)));
        }
        if (choices.isEmpty()) return;
        const auto choice=QInputDialog::getItem(workspace_,QStringLiteral("Actor Links"),property,choices,index,false,&accepted);
        if (!accepted || selectedIds_.size()!=1 || selectedIds_.front()!=actor) return;
        const auto value=options[static_cast<std::size_t>(choices.indexOf(choice))].at("id").get<std::string>();
        cancelDrag();
        std::string error;
        const auto saved=sceneSaved(tools->setLink(&runtime_,actor.constData(),key.c_str(),value.c_str(),&error));
        refreshPlacementControls();
        if (!saved) showMessage(QString::fromStdString(error),6000);
    }

    void saveActorPrefab() {
        const auto* tools=project_.actorAuthoring;
        if (!editingScene() || selectedIds_.isEmpty() || !tools || !tools->savePrefab) return;
        const auto actors=selectedIds_;
        bool accepted=false;
        const auto initial=actors.size()==1?objectDisplayName(selectedObject()):QStringLiteral("Actor Group");
        const auto name=QInputDialog::getText(workspace_,QStringLiteral("Save Selection as Prefab"),QStringLiteral("Prefab name"),
            QLineEdit::Normal,initial,&accepted).trimmed().toUtf8();
        if (!accepted || name.isEmpty() || selectedIds_!=actors) return;
        cancelDrag();
        std::vector<const char*> ids;
        for (const auto& actor:actors) ids.push_back(actor.constData());
        std::string error;
        if (!tools->savePrefab(&runtime_,ids.data(),ids.size(),name.constData(),&error)) {
            showMessage(QString::fromStdString(error),6000);
            return;
        }
        if (assets_) qt::reloadAssetBrowser(*assets_,true);
        refreshPlacementControls();
        showMessage(QStringLiteral("Saved prefab to Content Browser and Place Actors."),4500);
    }

    void refreshActorDetails() {
        if (!inspector_) return;
        const auto actor = editingScene() && selectedIds_.size() == 1 ? selectedIds_.front() : QByteArray{};
        if (actor != inspectorActor_) {
            inspectorActor_ = actor;
            editingPrefabDefaults_ = false;
        }
        const auto prefab = !actor.isEmpty() && project_.actorPrefab
            ? project_.actorPrefab(&runtime_, actor.constData()) : EditorSceneActorPrefab{};
        const QByteArray prefabTarget(prefab.targetId);
        const auto prefabName = QString::fromUtf8(prefab.displayName);
        if (prefabTarget.isEmpty()) editingPrefabDefaults_ = false;
        inspectorTarget_ = editingPrefabDefaults_ ? prefabTarget : actor;
        inspector_->showPrefab(prefabTarget, prefabName, editingPrefabDefaults_, prefab.hasOverrides);
        const auto* actorTools=project_.actorAuthoring;
        const bool canSave=editingScene()&&actorTools&&actorTools->supports&&!selectedIds_.isEmpty()&&
            std::ranges::all_of(selectedIds_,[&](const auto& id){return actorTools->supports(&runtime_,id.constData());});
        const auto tint = inspectMeshTint();
        inspector_->sharedPropertiesButton()->setVisible(editingScene() && project_.sharedProperties && selectedIds_.size() > 1);
        qt::showMeshTintButtons(*inspector_->meshTintButton(), *inspector_->sameMeshButton(),
                                tint ? &*tint : nullptr, static_cast<int>(selectedIds_.size()));
        const auto* materials = project_.meshMaterialTools;
        inspector_->meshMaterialButton()->setVisible(editingScene() && materials && !selectedIds_.isEmpty() &&
            materials->available(&runtime_, objectIds(selectedIds_)));
        inspector_->showActorAuthoring(canSave&&!actor.isEmpty(),canSave);
        const auto details = !inspectorTarget_.isEmpty()
            ? readActorDetails(runtime_, project_.actorTools, project_.actorInspector, inspectorTarget_.constData())
            : std::nullopt;
        EditorSceneCameraPose pose;
        const bool camera = findActorCamera(actor, pose);
        const bool editable = project_.actorTools && project_.actorTools->setDetail &&
            !(selectedObject().capabilities & EditorProjectLayoutReadOnlyDetails);
        inspector_->showActorDetails(inspectorTarget_, details.value_or(ActorDetails{}), editable,
            camera && !editingPrefabDefaults_, !viewedCamera_.isEmpty());
    }

    void refreshCutaway() {
        if (!cutaway_) return;
        const bool available = editingScene() && viewedCamera_.isEmpty() && selectedIds_.size() <= 2 &&
            projection() != EditorSceneProjection::Plan && frameSelection_ && frameSelection_->isEnabled();
        cutaway_->setEnabled(available);
        if (!available) cutaway_->setChecked(false);
    }

    void stopViewingCamera() {
        if (viewedCamera_.isEmpty()) return;
        viewedCamera_.clear();
        refreshCutaway();
        if (project_.actorTools && project_.actorTools->setCameraViewing)
            project_.actorTools->setCameraViewing(&runtime_, false);
        if (heading_) heading_->setText(QStringLiteral("Scene"));
        refreshActorDetails();
    }

    void toggleActorCamera() {
        if (!viewedCamera_.isEmpty()) {
            stopViewingCamera();
            return;
        }
        if (!editingScene() || selectedIds_.size() != 1) return;
        EditorSceneCameraPose pose;
        if (!findActorCamera(selectedIds_.front(), pose) || !actorCamera_.restoreView(pose)) return;
        cancelDrag();
        releasePointer();
        viewedCamera_ = selectedIds_.front();
        refreshCutaway();
        if (project_.actorTools->setCameraViewing) project_.actorTools->setCameraViewing(&runtime_, true);
        heading_->setText(QStringLiteral("Camera View — %1").arg(objectDisplayName(selectedObject())));
        refreshActorDetails();
    }

    void browseSelectedAsset() {
        const auto object = selectedObject();
        if (editingScene() && assets_ && object.prefabAssetId) {
            if (!qt::revealAssetInBrowser(*assets_, object.prefabAssetId)) {
                showMessage(QStringLiteral("The source asset is unavailable in this project."), 3500);
            }
        }
    }

    std::optional<std::string> placeActorName(const QString& id) const {
        if (id.isEmpty() || !editingScene() || !project_.placeActorCatalog) return std::nullopt;
        const auto catalog = project_.placeActorCatalog(&runtime_);
        for (std::size_t i = 0; catalog.data && i < catalog.size; ++i) {
            const auto& item = catalog.data[i];
            if (item.id && item.name && id == QString::fromUtf8(item.id)) return std::string(item.name);
        }
        return std::nullopt;
    }

    bool placeActor(const QString& id, const EditorSceneAssetDrop* position = nullptr) {
        const auto name = placeActorName(id);
        if (!name || !placeSceneObject(id.toStdString(), *name, position)) return false;
        if (placeActorPanel_) placeActorPanel_->recordPlacement(id);
        return true;
    }

    void refreshBrushPanels() {
        const bool editing = editingScene();
        if (landscapePanel_) {
            const auto info = project_.landscapeTools->describe(&runtime_);
            if (editorModes_) editorModes_->setAvailable(qt::EditorMode::Landscape, info.available);
            std::optional<QString> material;
            if (project_.landscapeMaterialName)
                material = QString::fromUtf8(project_.landscapeMaterialName(&runtime_));
            if (project_.landscapePaintTools)
                landscapePanel_->refreshPaint(project_.landscapePaintTools->describe(&runtime_),
                    project_.landscapeProjectMaterials ? project_.landscapeProjectMaterials(&runtime_) : EditorLandscapeProjectMaterials{},
                    project_.landscapeMaterialStack ? project_.landscapeMaterialStack(&runtime_) : EditorLandscapeMaterialStack{},
                    project_.landscapePalettes);
            landscapePanel_->refresh(info, editing && currentMode() == qt::EditorMode::Landscape, material);
        }
        if (foliagePanel_) {
            const auto info = project_.foliageTools->describe(&runtime_);
            if (editorModes_) editorModes_->setAvailable(qt::EditorMode::Foliage, info.available);
            foliagePanel_->refresh(info, editing && currentMode() == qt::EditorMode::Foliage);
        }
        if (modelingPanel_) {
            const auto available = project_.modelingTools->available(&runtime_);
            if (editorModes_) editorModes_->setAvailable(qt::EditorMode::Modeling, available);
            modelingPanel_->setEnabled(available && editing && currentMode() == qt::EditorMode::Modeling);
        }
        if (meshPaintPanel_) {
            const auto available = project_.meshPaintTools->available(&runtime_);
            if (editorModes_) editorModes_->setAvailable(qt::EditorMode::MeshPaint, available);
            meshPaintPanel_->setEnabled(available && editing && currentMode() == qt::EditorMode::MeshPaint);
        }
    }

    qt::EditorMode currentMode() const {
        return editorModes_ ? editorModes_->activeMode() : qt::EditorMode::Selection;
    }

    bool brushModeActive() const { return currentMode() != qt::EditorMode::Selection; }

    std::optional<ViewportBrush> activeBrush(Qt::KeyboardModifiers modifiers) const {
        if (!editingScene()) return {};
        if (currentMode() == qt::EditorMode::MeshPaint && meshPaintVisible_ && meshPaintPanel_ && meshPaintPanel_->isEnabled())
            return meshPaintPanel_->brush(modifiers.testFlag(Qt::ShiftModifier));
        if (currentMode() == qt::EditorMode::Modeling && modelingVisible_ && modelingPanel_ && modelingPanel_->isEnabled())
            return modelingPanel_->brush();
        if (currentMode() == qt::EditorMode::Foliage && foliageVisible_ && foliagePanel_) {
            if (auto brush = foliagePanel_->brush(modifiers.testFlag(Qt::ShiftModifier))) return std::move(*brush);
        }
        if (currentMode() == qt::EditorMode::Landscape && landscapeVisible_ && landscapePanel_) {
            if (const auto brush = landscapePanel_->brush(modifiers.testFlag(Qt::ShiftModifier))) return *brush;
        }
        return {};
    }

    bool dispatchBrush(EditorLandscapeStrokePhase phase, const QPointF& position,
                       const ViewportBrush& brush, std::string* error = nullptr, std::string* created = nullptr) {
        const auto physical = position * devicePixelRatio();
        const EditorSceneAssetDrop pixel{static_cast<float>(physical.x()),static_cast<float>(physical.y()),
                                         pixelSize_.width(),pixelSize_.height()};
        if (const auto* paint = std::get_if<EditorMeshPaintBrush>(&brush)) {
            if (!meshPaintPanel_) return false;
            const EditorMeshPaintStroke request{phase,pixel,*paint};
            return project_.meshPaintTools->stroke(&runtime_, &request, error);
        }
        if (const auto* modeling = std::get_if<EditorModelingBrush>(&brush)) {
            if (!modelingPanel_) return false;
            const EditorModelingStroke request{phase,pixel,*modeling};
            return project_.modelingTools->stroke(&runtime_, &request, created, error);
        }
        if (const auto* foliage = std::get_if<EditorFoliageBrush>(&brush)) {
            if (!foliagePanel_) return false;
            const EditorFoliageStroke request{phase,pixel,*foliage};
            return project_.foliageTools->stroke(&runtime_, &request, error);
        }
        if (!landscapePanel_) return false;
        const EditorLandscapeStroke request{phase,pixel,std::get<engine::scene::LandscapeBrush>(brush)};
        return project_.landscapeTools->stroke(&runtime_, &request, error);
    }

    void clearBrushCursor() {
        if (landscapePanel_) dispatchBrush(EditorLandscapeStrokePhase::Leave, {}, engine::scene::LandscapeBrush{});
        if (foliagePanel_) dispatchBrush(EditorLandscapeStrokePhase::Leave, {}, EditorFoliageBrush{});
        if (modelingPanel_) dispatchBrush(EditorLandscapeStrokePhase::Leave, {}, EditorModelingBrush{});
        if (meshPaintPanel_) dispatchBrush(EditorLandscapeStrokePhase::Leave, {}, EditorMeshPaintBrush{});
    }

    void cancelBrushStroke() {
        if (brushStroke_) {
            const auto brush = std::move(*brushStroke_);
            brushStroke_.reset();
            setMouseGrabEnabled(false);
            dispatchBrush(EditorLandscapeStrokePhase::Cancel, {}, brush);
            unsetCursor();
        } else {
            clearBrushCursor();
            if (!cameraDrag_ && brushModeActive()) unsetCursor();
        }
    }

    void frameLandscape() {
        if (!editingScene()) return;
        const auto info = project_.landscapeTools->describe(&runtime_);
        if (!info.exists) return;
        cancelDrag();
        releasePointer();
        EditorSceneWorldBounds bounds;
        std::copy_n(info.minimum, 3, bounds.minimum.begin());
        std::copy_n(info.maximum, 3, bounds.maximum.begin());
        camera_.frame(bounds);
    }

    void refreshPlacementControls() {
        const bool editing = editingScene();
        refreshBrushPanels();
        if (placeActorPanel_) {
            placeActorPanel_->setSceneEditing(editing);
            placeActorPanel_->setCatalog(project_.placeActorCatalog(&runtime_));
        }
        if (assets_) {
            qt::setAssetPlacementEnabled(*assets_, !game_.active());
        }
        if (commands_) {
            commands_->widget()->setEnabled(!previewRuntime_);
        }
        if (undo_ && redo_) {
            undo_->setEnabled(editing && runtime_.canUndoSceneEdit());
            redo_->setEnabled(editing && runtime_.canRedoSceneEdit());
        }
        const auto object = selectedObject();
        const bool canBrowse = editing && assets_ && object.prefabAssetId && *object.prefabAssetId &&
            std::ranges::any_of(qt::assetBrowserAssets(*assets_), [&](const WorkspaceAsset& asset) {
                return asset.id == object.prefabAssetId;
            });
        if (browseSource_) browseSource_->setEnabled(canBrowse);
        if (duplicate_ && remove_) {
            duplicate_->setEnabled(editing && (object.capabilities & EditorProjectLayoutDuplicate));
            repeat_->setEnabled(editing && canRepeatSelection());
            remove_->setText(selectedIds_.size() > 1 ? QStringLiteral("De&lete %1 Selected Objects").arg(selectedIds_.size())
                                                    : QStringLiteral("De&lete Object"));
            remove_->setEnabled(editing && canDeleteSelection());
        }
        if (snapToSurface_ && project_.resolveSurfaceSnap) {
            const auto ids = objectIds(selectedIds_);
            snapToSurface_->setEnabled(editing && !ids.empty() &&
                project_.resolveSurfaceSnap(&runtime_, ids.data(), ids.size(), nullptr, nullptr));
        }
        if (fixtureLights_) {
            fixtureLights_->setEnabled(editing && project_.fixtureLightTools &&
                                       project_.fixtureLightTools->inspect(&runtime_, nullptr));
        }
        if (attachments_) {
            attachments_->setEnabled(editing && project_.attachmentTools && !selectedIds_.empty() &&
                project_.attachmentTools->inspect(&runtime_, objectIds(selectedIds_), nullptr, nullptr));
        }
        if (checkPlacement_) checkPlacement_->setEnabled(project_.checkPlacement && snapToSurface_ && snapToSurface_->isEnabled());
        const bool editablePositions = editing && positionSelection().has_value();
        if (translateSelection_ && arrangeSelection_) {
            translateSelection_->setEnabled(editablePositions);
            arrangeSelection_->setEnabled(editablePositions && selectedIds_.size() > 1);
        }
        if (reviewPlan_) {
            reviewPlan_->setEnabled(editing && runtime_.layoutObjectCount() > 0);
        }
        if (reviewPlacement_) {
            reviewPlacement_->setEnabled(editing && assets_);
        }
        if (collisionPreview_) collisionPreview_->setEnabled(editing);
        if (sceneGuides_) {
            sceneGuides_->setEnabled(editing);
            sceneGuides_->setChecked(runtime_.layoutOverlayVisible());
        }
        if (sceneCameraMenu_) {
            sceneCameraMenu_->menuAction()->setEnabled(editing);
        }
        if (selectionSetsMenu_ && saveSelectionSet_) {
            selectionSetsMenu_->menuAction()->setEnabled(editing);
            saveSelectionSet_->setEnabled(editing && !selectedIds_.isEmpty());
        }
        if (inspector_) {
            inspector_->setEnabled(editing);
            inspector_->showObject(object, selectedIds_.size(), selectionEnabledState());
            inspector_->browseAssetButton()->setEnabled(canBrowse);
            refreshActorDetails();
        }
        if (transformControls_) {
            // Reserve the Game layout before sizing the first swapchain.
            transformControls_->setVisible(editing && !startOnFirstFrame_);
            refreshProjectionChoice();
            selectionControls_->setVisible(!brushModeActive());
            const auto supports = [&](const TransformToolControl& control) {
                if (selectedIds_.size() > 1) {
                    return control.tool == qt::TransformTool::Move && editablePositions && sceneTransforms_.supportsBatchPreview();
                }
                return !object.stableId || (object.capabilities & qt::transformCapability(control.tool));
            };
            const auto first = std::ranges::find_if(kTransformTools, supports);
            if (first != kTransformTools.end() && !supports(kTransformTools[static_cast<std::size_t>(transformTool_)])) {
                transformTool_ = first->tool;
            }
            for (std::size_t index = 0; index < kTransformTools.size(); ++index) {
                toolButtons_[index]->setEnabled(supports(kTransformTools[index]));
            }
            toolButtons_[static_cast<std::size_t>(transformTool_)]->setChecked(true);
            snap_->setEnabled(first != kTransformTools.end());
            frameSelection_->setEnabled(editing && selectionBounds().has_value());
            refreshCutaway();
        }
    }

    void showMessage(const QString& message, int milliseconds = 0) {
        if (statusBar_) {
            statusBar_->showMessage(message, milliseconds);
        }
    }

    qt::SceneCamera& navigationCamera() { return previewRuntime_ ? previewCamera_ : camera_; }

    EditorSceneProjection projection() const {
        const auto* tools = project_.projectionTools;
        return tools && tools->current ? tools->current(&runtime_) : EditorSceneProjection::Unsupported;
    }

    bool setProjection(EditorSceneProjection view) {
        const auto* tools = project_.projectionTools;
        if (!editingScene() || !tools || !tools->set) return false;
        cancelDrag();
        releasePointer();
        stopViewingCamera();
        return tools->set(&runtime_, view);
    }

    void refreshProjectionChoice() {
        if (!projectionChoice_) return;
        const auto current = projection();
        projectionChoice_->setVisible(current != EditorSceneProjection::Unsupported);
        const QSignalBlocker blocker(projectionChoice_);
        projectionChoice_->setCurrentIndex(current == EditorSceneProjection::Plan ? 1 : 0);
    }

    bool beginCameraDrag(const QMouseEvent& event) {
        using Button = qt::SceneCameraButton;
        using Gesture = qt::SceneCameraGesture;
        if (brushStroke_ || drag_ || cameraDrag_) return false;
        auto button = Button::Other;
        switch (event.button()) {
        case Qt::LeftButton: button = Button::Left; break;
        case Qt::MiddleButton: button = Button::Middle; break;
        case Qt::RightButton: button = Button::Right; break;
        default: break;
        }
        const auto action = qt::sceneCameraGesture(button, event.modifiers().testFlag(Qt::AltModifier),
            !previewRuntime_ && projection() == EditorSceneProjection::Plan, previewRuntime_ != nullptr);
        if (!action) return false;
        if (!setMouseGrabEnabled(true)) return true;
        stopViewingCamera();
        cameraDrag_ = CameraDrag{event.button(), event.position(), *action, {},
                                 event.modifiers().testFlag(Qt::ShiftModifier)};
        flightClock_.start();
        clearBrushCursor();
        hoveredHandle_.reset();
        setCursor(*action == Gesture::Pan ? Qt::SizeAllCursor : Qt::ClosedHandCursor);
        updateStatus();
        return true;
    }

    void moveCamera(QPointF position, Qt::MouseButtons buttons) {
        using Gesture = qt::SceneCameraGesture;
        auto& drag = *cameraDrag_;
        const auto delta = position - drag.last;
        drag.last = position;
        if (delta.isNull()) return;
        const auto dx = static_cast<float>(delta.x()), dy = static_cast<float>(delta.y());
        auto& camera = navigationCamera();
        const auto gesture = drag.gesture == Gesture::Look && buttons.testFlag(Qt::LeftButton)
            ? Gesture::Pan : drag.gesture;
        switch (gesture) {
        case Gesture::Look: camera.look(dx, dy); break;
        case Gesture::Orbit: camera.orbit(dx, dy); break;
        case Gesture::Pan:
            camera.pan(dx, dy, static_cast<float>(height()), !previewRuntime_ && projection() == EditorSceneProjection::Plan);
            break;
        case Gesture::Dolly: camera.zoom((dx - dy) / 24.0f); break;
        }
    }

    void wrapFlightPointer(QPoint global) {
        if (!flyingCamera()) return;
        const auto* screen = QGuiApplication::screenAt(global);
        if (!screen || screen->geometry().adjusted(2, 2, -2, -2).contains(global)) return;
        const QPoint center = mapToGlobal(QPoint(width() / 2, height() / 2));
        const QPoint anchor = screen->geometry().contains(center) ? center : screen->geometry().center();
        QCursor::setPos(anchor);
        if (QCursor::pos() == anchor) cameraDrag_->last = mapFromGlobal(anchor);
    }

    static glm::vec3 flightAxis(int key) {
        switch (key) {
        case Qt::Key_W: case Qt::Key_Up: return {0, 0, 1};
        case Qt::Key_S: case Qt::Key_Down: return {0, 0, -1};
        case Qt::Key_A: case Qt::Key_Left: return {-1, 0, 0};
        case Qt::Key_D: case Qt::Key_Right: return {1, 0, 0};
        case Qt::Key_E: case Qt::Key_PageUp: return {0, 1, 0};
        case Qt::Key_Q: case Qt::Key_PageDown: return {0, -1, 0};
        default: return {};
        }
    }

    static bool flightModifiers(const QKeyEvent& event) {
        return !(event.modifiers() & (Qt::AltModifier | Qt::ControlModifier | Qt::MetaModifier));
    }

    bool flyingCamera() const {
        return cameraDrag_ && cameraDrag_->gesture == qt::SceneCameraGesture::Look;
    }

    float flightSpeed() const {
        return cameraSpeed_ ? static_cast<float>(cameraSpeed_->value()) : 6.0f;
    }

    bool cameraFlightKey(const QKeyEvent& event, bool down) {
        if (!flyingCamera() || (down && !flightModifiers(event))) return false;
        const int key = event.key();
        if (key != Qt::Key_Shift && flightAxis(key) == glm::vec3(0)) return false;
        if (!event.isAutoRepeat()) {
            advanceCameraFlight();
            if (key == Qt::Key_Shift) cameraDrag_->boost = down;
            else if (down) cameraDrag_->heldKeys.insert(key);
            else cameraDrag_->heldKeys.remove(key);
        }
        return true;
    }

    void advanceCameraFlight() {
        if (!flyingCamera()) return;
        const auto elapsed = std::clamp(static_cast<double>(flightClock_.nsecsElapsed()) * 1e-9, 0.0, 0.06);
        flightClock_.restart();
        glm::vec3 input(0);
        for (const int key : cameraDrag_->heldKeys) input += flightAxis(key);
        if (input != glm::vec3(0)) {
            input = glm::clamp(input, glm::vec3(-1), glm::vec3(1));
            camera_.fly(input, static_cast<float>(elapsed) * flightSpeed() * (cameraDrag_->boost ? 3.0f : 1.0f));
        }
    }

    bool nudgeCamera(const QKeyEvent& event) {
        if (event.modifiers() != Qt::NoModifier && event.modifiers() != Qt::ShiftModifier) {
            return false;
        }
        constexpr float pixels = 16.0f;
        float dx = 0.0f;
        float dy = 0.0f;
        switch (event.key()) {
        case Qt::Key_Left: dx = -pixels; break;
        case Qt::Key_Right: dx = pixels; break;
        case Qt::Key_Up: dy = -pixels; break;
        case Qt::Key_Down: dy = pixels; break;
        default: return false;
        }
        hoveredHandle_.reset();
        if (event.modifiers().testFlag(Qt::ShiftModifier)) {
            navigationCamera().pan(dx, dy, static_cast<float>(height()));
        } else {
            navigationCamera().orbit(dx, dy);
        }
        return true;
    }

    void releasePointer() {
        if (clearCameraDrag()) {
            setMouseGrabEnabled(false);
        }
    }

    bool clearCameraDrag() {
        if (!cameraDrag_) {
            return false;
        }
        cameraDrag_.reset();
        unsetCursor();
        updateStatus();
        return true;
    }

    void updateStatus() {
        if (!status_) {
            return;
        }
        const auto input = game_.replayReviewFrames()
            ? QStringLiteral("Replay frame %1 of %2").arg(game_.replayReviewFrame()).arg(game_.replayReviewFrames())
            : game_.active() ? (game_.playing() ? QStringLiteral("Game playing") : QStringLiteral("Game paused"))
            : cameraDrag_ ? [this] {
                switch (cameraDrag_->gesture) {
                case qt::SceneCameraGesture::Look: return QStringLiteral("Fly camera");
                case qt::SceneCameraGesture::Pan: return QStringLiteral("Panning");
                case qt::SceneCameraGesture::Orbit: return QStringLiteral("Orbiting");
                case qt::SceneCameraGesture::Dolly: return QStringLiteral("Dollying");
                }
                return QString{};
            }()
            : previewRuntime_ ? QStringLiteral("Asset preview")
            : focused_ ? QStringLiteral("Scene focused") : QStringLiteral("Scene unfocused");
        status_->setText(QStringLiteral("%1   ·   %2 × %3 px   ·   %4%   ·   %5")
            .arg(rendererName(project_.renderer))
            .arg(pixelSize_.width()).arg(pixelSize_.height())
            .arg(qRound(devicePixelRatio() * 100.0)).arg(input));
    }

    void releaseRenderer() {
        captureQueued_ = false;
        renderer_.reset();
#ifdef __linux__
        sdlWindow_.reset();
        hiddenNativeId_ = 0;
        hiddenNativeSize_ = {};
#endif
    }

    void initializeRenderer(WId nativeId, const QSize& size) {
#ifdef _WIN32
        const engine::render::Win32RenderWindow window{reinterpret_cast<HWND>(nativeId)};
#else
        sdlWindow_ = std::make_unique<SdlForeignWindow>(nativeId);
        auto* window = sdlWindow_->get();
#endif
        const bool vsync = hiddenViewport_.isEmpty();
        // Recreating a native surface keeps the backend that owns the runtime's
        // render resources. A backend change reopens the workspace instead.
        const auto candidates = rendererInitialized_
            ? std::span<const std::string>(&project_.renderer, 1)
            : std::span<const std::string>(project_.rendererCandidates);
        std::string failures;
        for (const auto& candidate : candidates) {
            try {
                if (candidate == "vulkan") {
                    renderer_ = std::make_unique<VulkanRenderBackend>(
                        window, size.width(), size.height(), vsync, std::string{}, project_.worldMaterialProfile);
                } else {
#ifdef _WIN32
                    renderer_ = std::make_unique<D3D12RenderBackend>(
                        window, size.width(), size.height(), vsync, std::string{}, project_.worldMaterialProfile);
#else
                    throw std::runtime_error("The Linux Qt editor supports Vulkan.");
#endif
                }
            } catch (const engine::render::PreparationCancelled&) {
                throw;
            } catch (const std::exception& error) {
                const auto failure = candidate + " initialization failed. " + error.what();
                std::cerr << "[Qt Renderer] " << failure << '\n';
                failures += "\n" + failure;
                continue;
            }
            project_.renderer = candidate;
            rendererInitialized_ = true;
            if (rendererChanged_) {
                rendererChanged_(QString::fromStdString(candidate));
            }
            return;
        }
        throw std::runtime_error("The Qt editor could not initialize its renderer." + failures);
    }

    using PerformanceClock = std::chrono::steady_clock;

    const char* viewName() const {
        return previewRuntime_ ? "Asset Preview" : game_.active() ? "Game" : "Scene";
    }

    QSize drawableSize(WId nativeId) {
#ifdef _WIN32
        const auto hwnd = reinterpret_cast<HWND>(nativeId);
        RECT client{};
        if (!GetClientRect(hwnd, &client)) {
            return {};
        }
        const QSize current(static_cast<int>(client.right), static_cast<int>(client.bottom));
        if (hiddenViewport_.isEmpty()) {
            return current;
        }
        const auto requested = ViewportFrame::fit(hiddenViewport_,
            game_.active() || startOnFirstFrame_ ? gameAspect_ : QSize());
        if (requested != current &&
            (!SetWindowPos(hwnd, nullptr, 0, 0, requested.width(), requested.height(),
                           SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE) ||
             !GetClientRect(hwnd, &client) || client.right != requested.width() || client.bottom != requested.height())) {
            throw std::runtime_error("Could not size the hidden editor viewport.");
        }
        return requested;
#else
        const double scale = devicePixelRatio();
        if (hiddenViewport_.isEmpty()) {
            return {qRound(width() * scale), qRound(height() * scale)};
        }
        const auto requested = ViewportFrame::fit(hiddenViewport_,
            game_.active() || startOnFirstFrame_ ? gameAspect_ : QSize());
        if (hiddenNativeId_ != nativeId || hiddenNativeSize_ != requested) {
            const QSize logical(qRound(requested.width() / scale), qRound(requested.height() / scale));
            if (logical != size()) {
                resize(logical);
            }
            if (QSize(qRound(logical.width() * scale), qRound(logical.height() * scale)) != requested) {
                sizeHiddenViewport(nativeId, requested);
            }
            hiddenNativeId_ = nativeId;
            hiddenNativeSize_ = requested;
        }
        return requested;
#endif
    }

    void observePerformance(EditorPerformanceSample sample, PerformanceClock::time_point presentedAt,
                            bool trackPerformance, const Camera3D& camera) {
        IRenderBackend::BackendFrameTimings timings{};
        const bool hasTimings = renderer_->getLastFrameTimings(timings);
        sample.presentMs = hasTimings ? timings.presentWaitMs : 0.0;
        sample.gpuMs = timings.gpuFrameMs;
        sample.gpuValid = hasTimings && timings.gpuFrameValid;
        if (metrics_) {
            metrics_->add(sample, hasTimings);
        }
        if (!trackPerformance) {
            previousPerformancePresent_.reset();
            return;
        }
        sample.frameMs = previousPerformancePresent_
            ? std::chrono::duration<double, std::milli>(presentedAt - *previousPerformancePresent_).count() : 0.0;
        previousPerformancePresent_ = presentedAt;
        IRenderBackend::BackendFrameStats stats{};
        renderer_->getLastFrameStats(stats);
        sample.drawCalls = stats.drawCalls;
        sample.triangles = stats.triangles;

        std::optional<qt::PerformanceContext> context;
        if (performance_->wantsRecordingContext(framesRendered_)) {
            if (standaloneBusy_ && standaloneBusy_()) {
                cancelPerformanceRecording(QStringLiteral("Recording cancelled because standalone play is busy."));
                return;
            }
            const auto info = previewRuntime_ ? previewRuntime_->assetPreviewInfo() : EditorProjectAssetPreviewInfo{};
            context = qt::PerformanceContext{
                .scene = QString::fromStdString(sceneId_),
                .preview = previewAsset_ ? QString::fromStdString(previewAsset_->id)
                    : game_.active() ? scenario_->currentData().toString() : QString{},
                .view = QString::fromLatin1(viewName()),
                .backend = QString::fromUtf8(renderer_->backendId()),
                .gpu = QString::fromStdString(renderer_->activeGpuName()),
                .drawable = pixelSize_, .playing = game_.playing(), .fixedDelta = fixedDelta_,
                .animation = info.animationIndex, .quality = info.graphicsQuality,
                .lighting = info.lightingProfile, .material = info.materialDebugView
            };
        }
        performance_->observe(sample, context ? &*context : nullptr, camera, runtime_);
    }

    void finishViewportCapture(const QString& error = {}) {
        const auto path = std::exchange(captureOutput_, {});
        captureQueued_ = false;
        if (!error.isEmpty()) {
            if (scriptedCapture_) throw std::runtime_error(error.toStdString());
            showMessage(error, 7000);
            return;
        }
        showMessage(QStringLiteral("Saved viewport image to %1.").arg(QDir::toNativeSeparators(path)), 7000);
    }

    const char* previewAnimationName(const EditorProjectAssetPreviewInfo& info) const {
        if (previewRuntime_ && info.animationIndex >= 0 &&
            static_cast<std::size_t>(info.animationIndex) < info.animationCount) {
            if (const auto clip = previewRuntime_->assetPreviewAnimation(info.animationIndex); clip.name)
                return clip.name;
        }
        return "";
    }

    void writeViewportCapture(engine::render::CapturedFrame frame, const Camera3D& camera) {
        if (frame.rgba.empty()) {
            finishViewportCapture(QStringLiteral("Could not read the viewport pixels."));
            return;
        }
        const QImage image(frame.rgba.data(), frame.width, frame.height, qsizetype(frame.width) * 4, QImage::Format_RGBA8888);
        QSaveFile output(captureOutput_);
        if (!output.open(QIODevice::WriteOnly) || !image.save(&output, "PNG") || !output.commit()) {
            finishViewportCapture(QStringLiteral("Could not save the viewport image to %1.").arg(QDir::toNativeSeparators(captureOutput_)));
            return;
        }
        std::cout << "[Qt Capture] size=" << frame.width << 'x' << frame.height;
        if (scriptedCapture_) std::cout << " frame=" << framesRendered_;
        std::cout << '\n' << std::flush;
        if (!captureSequence_.isEmpty()) {
            const auto position = camera.getPosition();
            const auto target = camera.getTarget();
            const auto info = previewRuntime_ ? previewRuntime_->assetPreviewInfo() : EditorProjectAssetPreviewInfo{};
            std::cout << "[Qt Capture Frame] " << nlohmann::json{
                {"frame", framesRendered_}, {"file", QFileInfo(captureOutput_).fileName().toStdString()},
                {"position", {position.x, position.y, position.z}}, {"target", {target.x, target.y, target.z}},
                {"animation_index", info.animationIndex}, {"animation_name", previewAnimationName(info)},
                {"animation_seconds", info.animationTimeSeconds}, {"triangle_count", info.triangleCount}
            }.dump() << '\n' << std::flush;
            ++sequenceFramesSaved_;
            captureOutput_.clear();
            captureQueued_ = false;
            return;
        }
        finishViewportCapture();
    }

    void renderFrame() {
        if (closed_) {
            return;
        }
        try {
            const bool trackPerformance = performance_ && performance_->wantsFrame();
            const bool sampleTimings = metrics_.has_value() || trackPerformance;
            const auto timestamp = [sampleTimings] { return sampleTimings ? PerformanceClock::now() : PerformanceClock::time_point{}; };
            const auto milliseconds = [](PerformanceClock::time_point start, PerformanceClock::time_point end) {
                return std::chrono::duration<double, std::milli>(end - start).count();
            };
            const auto frameStart = timestamp();
            const auto nativeId = winId();
            const QSize size = drawableSize(nativeId);
            if (size.isEmpty()) {
                if (!hiddenViewport_.isEmpty()) {
                    throw std::runtime_error("Could not create the hidden editor viewport.");
                }
                previousPerformancePresent_.reset();
                cancelPerformanceRecording(QStringLiteral("Recording cancelled because the viewport was unavailable."));
                game_.suspend();
                return;
            }
            if (!renderer_) {
                const auto rendererStarted = EditorClock::now();
                initializeRenderer(nativeId, size);
                if (!presented_) {
                    project_.startup.rendererInitMs = elapsedMilliseconds(rendererStarted);
                }
                sceneNeedsPrewarm_ = true;
                updateGameControls();
            } else if (size != pixelSize_) {
                cancelDrag();
                renderer_->onResize(size.width(), size.height());
            }
            if (size != pixelSize_ || pixelRatio_ != devicePixelRatio()) {
                cancelDrag();
                releasePointer();
                pixelSize_ = size;
                pixelRatio_ = devicePixelRatio();
                const auto aspect = static_cast<float>(size.width()) / static_cast<float>(size.height());
                camera_.setAspectRatio(aspect);
                previewCamera_.setAspectRatio(aspect);
                updateStatus();
                std::cout << "[Qt Scene] renderer=" << renderer_->backendId()
                          << " pixels=" << size.width() << 'x' << size.height()
                          << " scale=" << pixelRatio_ << '\n' << std::flush;
            }
            if (sceneNeedsPrewarm_) {
                if (std::exchange(frameStartupSelection_, false)) {
                    const auto bounds = selectionBounds();
                    if (!bounds || !camera_.frame(*bounds)) {
                        throw std::runtime_error("The requested Scene selection has no frameable bounds.");
                    }
                }
                const auto position = camera_.view().getPosition();
                const auto direction = camera_.view().getDirection();
                const auto target = camera_.view().getTarget();
                const auto prewarmStarted = EditorClock::now();
                runtime_.prewarm(*renderer_, {glm::value_ptr(position), glm::value_ptr(direction), glm::value_ptr(target)});
                const auto prewarmMs = elapsedMilliseconds(prewarmStarted);
                if (!presented_) {
                    project_.startup.scenePrewarmMs += prewarmMs;
                }
                if (pendingSceneOpen_) {
                    pendingSceneOpen_->timings.prewarmMs += prewarmMs;
                }
                sceneNeedsPrewarm_ = false;
            }
            if (startOnFirstFrame_) {
                startOnFirstFrame_ = false;
                std::string error;
                const auto gameStarted = EditorClock::now();
                auto review = std::exchange(pendingReplayReview_, std::nullopt);
                const bool interactiveReview = review.has_value();
                if (!startGame(size, error, std::move(review))) {
                    if (interactiveReview) {
                        showMessage(QString::fromStdString(error), 10000);
                        updateGameControls();
                        return;
                    }
                    throw std::runtime_error(error);
                }
                if (!presented_) {
                    project_.startup.gamePreviewStartMs = elapsedMilliseconds(gameStarted);
                }
                updateGameControls();
                updateStatus();
                std::cout << "[Qt Game] preview=" << scenario_->currentData().toString().toStdString()
                          << " scene=" << project_.descriptor.startupSceneId << '\n' << std::flush;
                if (interactiveReview) {
                    std::cout << "[Qt Replay] started frames=" << game_.replayReviewFrames() << '\n' << std::flush;
                }
                return;
            }
            if (sceneTransformScript_) {
                sceneTransformScript_->runFrame(framesRendered_, sceneTransforms_);
            }
            advanceCameraFlight();
            Camera3D activeCamera = camera_.view();
            if (!viewedCamera_.isEmpty()) {
                EditorSceneCameraPose pose;
                if (findActorCamera(viewedCamera_, pose) && actorCamera_.restoreView(pose)) {
                    actorCamera_.setAspectRatio(static_cast<float>(size.width()) / size.height());
                    activeCamera = actorCamera_.view();
                } else {
                    stopViewingCamera();
                }
            }
            bool assetReady = false;
            double simulationMs = 0;
            if (game_.active()) {
                game_.camera().setAspectRatio(static_cast<float>(size.width()) / static_cast<float>(size.height()));
                const auto* focus = QApplication::focusWidget();
                const bool editingText = qobject_cast<const QLineEdit*>(focus) ||
                    qobject_cast<const QDoubleSpinBox*>(focus);
                const EditorSdlGameInputContext inputContext{
                    .windowFocused = workspace_ && workspace_->isActiveWindow() && !QApplication::activeModalWidget(),
                    .activeGameViewport = true,
                    .playing = game_.playing(),
                    .paused = !game_.playing(),
                    .viewportFocused = focused_,
                    .viewportHovered = QRect(QPoint{}, this->size()).contains(mapFromGlobal(QCursor::pos())),
                    .textEditing = editingText,
                    .viewport = {0, 0, size.width(), size.height()}
                };
                const auto simulationStart = timestamp();
                const bool reviewWasComplete = game_.replayReviewComplete();
                game_.update(inputContext);
                simulationMs = milliseconds(simulationStart, timestamp());
                activeCamera = game_.camera();
                gameStep_->setEnabled(game_.canStep());
                if (game_.replayReviewFrames()) {
                    if (game_.replayReviewComplete() && !reviewWasComplete) {
                        updateGameControls();
                        std::cout << "[Qt Replay] finished frame=" << game_.replayReviewFrame()
                                  << " ticks=" << game_.fixedTicks() << '\n' << std::flush;
                    }
                    updateStatus();
                }
            } else if (previewRuntime_) {
                const auto elapsed = static_cast<float>(previewClock_.restart()) * 0.001f;
                previewRuntime_->updateAssetPreview(fixedDelta_.value_or(std::min(elapsed, 0.1f)));
                const auto info = previewRuntime_->assetPreviewInfo();
                assetReady = info.ready;
                if (assetPreviewPanel_) {
                    assetPreviewPanel_->updatePreview(info);
                }
                if (assetReady) {
                    if (previewCameraNeedsReset_ || previewOrbitRate_ != 0.0f || previewFinalZoom_) {
                        const auto aspect = static_cast<float>(size.width()) / static_cast<float>(size.height());
                        auto framing = previewFraming_;
                        if (previewOrbitRate_ != 0.0f) {
                            const double yaw = framing.yawDegrees.value_or(framing.back ? 180.0f : 0.0f);
                            const double turn = static_cast<double>(framesRendered_) * *fixedDelta_ * previewOrbitRate_;
                            framing.yawDegrees = static_cast<float>(std::remainder(yaw + turn, 360.0));
                        }
                        if (previewFinalZoom_) {
                            const float progress = std::clamp(static_cast<float>(framesRendered_) /
                                static_cast<float>(frameLimit_ - 1), 0.0f, 1.0f);
                            framing.zoom = std::lerp(framing.zoom, *previewFinalZoom_, progress);
                        }
                        previewCamera_.setHome(qt::assetPreviewHome(camera_.home(), info.boundsRadius,
                                                                    info.boundsCenterY, aspect, framing));
                        previewCameraNeedsReset_ = false;
                    }
                    activeCamera = previewCamera_.view();
                }
            } else {
                runtime_.update(0.0f);
            }
            runtime_.prepareFrame(*renderer_);
            auto lens = activeCamera.getProjectionMatrix();
            if (cutaway_ && cutaway_->isChecked() && editingScene() && viewedCamera_.isEmpty() &&
                projection() != EditorSceneProjection::Plan) {
                if (const auto bounds = selectionBounds()) lens = camera_.cutawayProjection(*bounds);
            }
            const auto viewProjection = lens * activeCamera.getViewMatrix();
            const auto activePosition = activeCamera.getPosition();
            const auto activeDirection = activeCamera.getDirection();
            const auto activeTarget = activeCamera.getTarget();
            renderer_->beginFrame(0.02f, 0.02f, 0.02f, 1.0f);
            const EditorProjectRenderContext context{
                .renderer = renderer_.get(),
                .viewProjectionMatrix4x4 = glm::value_ptr(viewProjection),
                .surfaceWidth = size.width(),
                .surfaceHeight = size.height(),
                .cameraWorldPosition3 = glm::value_ptr(activePosition),
                .cameraForward3 = glm::value_ptr(activeDirection),
                .cameraTarget3 = glm::value_ptr(activeTarget),
                .fixedUpdateRemainderSeconds = game_.active() ? game_.remainder() : 0.0
            };
            const auto viewportStart = timestamp();
            if (game_.active()) {
                runtime_.renderGamePreview(context);
            } else {
                renderer_->beginWorldSceneColorPass(size.width(), size.height());
                if (previewRuntime_) {
                    if (assetReady) {
                        previewRuntime_->renderAssetPreview(context);
                    }
                } else {
                    runtime_.render(context);
                }
                renderer_->endWorldSceneColorPass();
                if (!previewRuntime_) {
                    if (collisionPreview_ && collisionPreview_->isChecked() && selectedIds_.size() <= 2) {
                        for (const auto& id : selectedIds_) {
                            CollisionPreview preview;
                            if (!project_.inspectCollision(&runtime_, id.constData(), &preview)) continue;
                            const auto lines = qt::collisionLines(preview, size, static_cast<float>(pixelRatio_));
                            if (!lines.empty()) renderer_->drawDebugLines(lines.data(), lines.size(), size.width(), size.height());
                        }
                    }
                    if (const auto gizmo = transformGizmo(gizmoObject())) {
                        gizmo->draw(*renderer_, drag_ ? std::optional{drag_->gesture.handle} : hoveredHandle_);
                    }
                }
            }
            const auto viewportEnd = timestamp();
            if (!captureSequence_.isEmpty() && framesRendered_ >= captureFrame_) {
                captureOutput_ = QDir(captureSequence_).filePath(QStringLiteral("frame-%1.png")
                    .arg(framesRendered_, 6, 10, QLatin1Char('0')));
            }
            const bool captureDue = !captureOutput_.isEmpty() && (!scriptedCapture_ ||
                !captureSequence_.isEmpty() || framesRendered_ == captureFrame_);
            auto* capture = captureDue ? dynamic_cast<engine::render::IFrameCapture*>(renderer_.get()) : nullptr;
            if (capture && !captureQueued_) {
                captureQueued_ = capture->requestFrameCapture();
            }
            renderer_->endFrame();
            if (pendingSceneOpen_) {
                pendingSceneOpen_->timings.firstPresentMs = elapsedMilliseconds(pendingSceneOpen_->requestedAt);
            }
            if (!presented_) {
                auto& startup = project_.startup;
                startup.firstPresentMs = elapsedMilliseconds(project_.startupBegan);
                startup.firstViewport = size;
                startup.firstScene = sceneId_;
                startup.firstView = viewName();
#ifdef _WIN32
                if (project_.renderer == "d3d12") {
                    startup.d3d12Shaders = engine::render::d3d12ShaderPreparationCounts().since(startupShaderBaseline_);
                }
#endif
            }
            if (sampleTimings) {
                const auto presentedAt = PerformanceClock::now();
                observePerformance({.frameMs = milliseconds(frameStart, presentedAt),
                                    .viewportMs = milliseconds(viewportStart, viewportEnd),
                                    .simulationMs = simulationMs}, presentedAt, trackPerformance, activeCamera);
            } else {
                previousPerformancePresent_.reset();
            }
            if (captureDue) {
                if (!captureQueued_) {
                    finishViewportCapture(QStringLiteral("The active renderer could not start a viewport capture."));
                } else if (auto frame = capture->takeFrameCapture()) {
                    writeViewportCapture(std::move(*frame), activeCamera);
                } else if (scriptedCapture_) {
                    finishViewportCapture(QStringLiteral("The renderer did not return an image for the requested frame."));
                }
            }
            if (pendingSceneOpen_) {
                const auto& timings = pendingSceneOpen_->timings;
                if (metrics_) {
                    metrics_->addSceneOpen(timings);
                }
                if (performance_) {
                    performance_->setSceneOpenTimings(timings);
                }
                pendingSceneOpen_.reset();
            }
            if (performance_ && !performance_->automationError().isEmpty()) {
                throw std::runtime_error(performance_->automationError().toStdString());
            }
            if (game_.active()) {
                game_.presented();
            }
            if (!presented_) {
                presented_ = true;
                if (performance_) {
                    performance_->setStartupTimings(project_.startup);
                }
                if (workspace_) {
                    workspace_->recordProjectOpened();
                }
                if (firstPresent_) {
                    firstPresent_();
                }
            }
            if (std::exchange(scenePreferenceDirty_, false) && workspace_) {
                workspace_->recordScenePresented(QString::fromStdString(sceneId_));
            }
            if (frameLimit_ > 0 || nextSceneOpen_ < sceneOpens_.size() || !recordingComplete()) {
                ++framesRendered_;
            }
            if (nextSceneOpen_ < sceneOpens_.size()) {
                const auto [frame, index] = sceneOpens_[nextSceneOpen_];
                if (frame == framesRendered_) {
                    if (!openScene_(index)) {
                        throw std::runtime_error(statusBar_->currentMessage().toStdString());
                    }
                    showScene();
                    std::cout << "[Qt Scene] " << (index ? "opened=" : "reloaded=") << sceneId_
                              << " after-frame=" << frame << '\n' << std::flush;
                    ++nextSceneOpen_;
                }
            }
            const bool recorded = performance_ && performance_->shouldExitAfterRecording();
            if (!holdFrameLimit_ && (recorded || (frameLimit_ > 0 && framesRendered_ >= frameLimit_))) {
                timer_.stop();
                const auto previewInfo = previewRuntime_ ? previewRuntime_->assetPreviewInfo()
                                                        : EditorProjectAssetPreviewInfo{};
                if (!requestedAsset_.empty() && previewRuntime_ && !previewInfo.ready) {
                    throw std::runtime_error("The requested asset preview did not become ready: " + requestedAsset_);
                }
                if (metrics_) {
                    std::string previewParts;
                    if (includeAssetParts_) {
                        if (!previewAsset_ || !previewInfo.ready || !project_.supportsAssetParts())
                            throw std::runtime_error("The current asset does not expose its parts through the project plugin.");
                        previewParts = project_.describeAssetParts(*previewAsset_);
                        if (previewParts.empty()) throw std::runtime_error("The project did not return asset parts.");
                    }
                    metrics_->write(*renderer_, {
                        .viewport = size, .hidden = !hiddenViewport_.isEmpty(),
                        .camera = activeCamera, .view = viewName(), .startup = project_.startup,
                        .selection = selectedIds_,
                        .project = project_.descriptor, .runtime = runtime_, .sceneId = sceneId_,
                        .gamePreview = game_.active() ? scenario_->currentData().toString() : QString{},
                        .gameTicks = game_.active() ? std::optional{game_.fixedTicks()} : std::nullopt,
                        .viewportCaptureFrame = scriptedCapture_ && captureSequence_.isEmpty() && viewportCaptureComplete()
                            ? std::optional{captureFrame_} : std::nullopt,
                        .fixedDelta = fixedDelta_, .assets = qt::assetBrowserAssets(*assets_),
                        .assetCatalog = qt::assetBrowserStartupTimings(*assets_),
                        .placeActorClasses = placeActorPanel_ ? std::optional{placeActorPanel_->classCount()} : std::nullopt,
                        .requestedAsset = requestedAsset_, .previewAsset = previewAsset_ ? &*previewAsset_ : nullptr,
                        .previewCamera = assetReady ? &activeCamera : nullptr,
                        .previewInfo = previewInfo, .previewAnimationName = previewAnimationName(previewInfo),
                        .previewSound = assetPreviewPanel_ ? assetPreviewPanel_->soundInfo() : EditorAssetPreviewSoundInfo{},
                        .previewParts = previewParts,
                        .sceneTransformScript = sceneTransformScript_ ? &*sceneTransformScript_ : nullptr
                    });
                    metricsWritten_ = true;
                }
                if (frameLimitComplete_) {
                    frameLimitComplete_();
                } else {
                    QCoreApplication::quit();
                }
            }
        } catch (const std::exception& error) {
            timer_.stop();
            renderError_ = error.what();
            std::cerr << "[Qt Scene] " << error.what() << '\n';
            if (showOpenError_ && !presented_ && workspace_) {
                workspace_->reportOpenError(QString::fromUtf8(error.what()));
            }
            QCoreApplication::exit(1);
        }
    }

    Project& project_;
    IEditorProjectRuntime& runtime_;
#ifdef _WIN32
    const engine::render::D3D12ShaderPreparationCounts startupShaderBaseline_ =
        engine::render::d3d12ShaderPreparationCounts();
#endif
    EditorSceneTransforms sceneTransforms_;
    std::optional<EditorSceneTransformScript> sceneTransformScript_;
    qt::GamePreview game_;
    QPointer<QLabel> status_;
    QPointer<QStatusBar> statusBar_;
    QPointer<qt::ProjectWindow> workspace_;
    std::unique_ptr<qt::SceneSourceMonitor> sourceMonitor_;
    QPointer<QAction> undo_;
    QPointer<QAction> redo_;
    QPointer<QAction> duplicate_;
    QPointer<QAction> repeat_;
    QPointer<QAction> remove_;
    QPointer<QAction> translateSelection_;
    QPointer<QAction> fixtureLights_;
    QPointer<QAction> attachments_;
    QPointer<QAction> checkPlacement_;
    QPointer<QAction> snapToSurface_;
    QPointer<QAction> arrangeSelection_;
    QPointer<QAction> reviewPlan_;
    QPointer<QAction> reviewPlacement_;
    QPointer<QAction> browseSource_;
    QPointer<QMenu> sceneCameraMenu_;
    QPointer<QAction> cutaway_;
    QPointer<QAction> collisionPreview_;
    QPointer<QAction> sceneGuides_;
    QPointer<QMenu> selectionSetsMenu_;
    QPointer<QAction> saveSelectionSet_;
    QPointer<QDockWidget> assets_;
    QPointer<QDockWidget> commands_;
    QPointer<qt::SceneHierarchy> hierarchy_;
    QPointer<SceneObjectInspector> inspector_;
    QByteArray inspectorActor_, inspectorTarget_;
    bool editingPrefabDefaults_ = false;
    QPointer<QStackedWidget> inspectorStack_;
    QPointer<qt::AssetPreview> assetPreviewPanel_;
    QPointer<qt::PerformancePanel> performance_;
    std::optional<PerformanceClock::time_point> previousPerformancePresent_;
    QPointer<QLabel> heading_;
    QPointer<QPushButton> back_;
    QPointer<QPushButton> resetPreview_;
    QPointer<QPushButton> previewParts_;
    QPointer<QWidget> transformControls_;
    QPointer<QWidget> selectionControls_;
    std::array<QPointer<QToolButton>, kTransformTools.size()> toolButtons_{};
    QPointer<qt::PlaceActors> placeActorPanel_;
    QPointer<qt::LandscapePanel> landscapePanel_;
    QPointer<qt::EditorModes> editorModes_;
    QPointer<QToolBar> workspaceToolbar_;
    QPointer<qt::FoliagePanel> foliagePanel_;
    QPointer<qt::ModelingPanel> modelingPanel_;
    QPointer<qt::MeshPaintPanel> meshPaintPanel_;
    std::optional<ViewportBrush> brushStroke_;
    bool landscapeVisible_ = false, foliageVisible_ = false, modelingVisible_ = false, meshPaintVisible_ = false;
    QPointer<QToolButton> snap_;
    QPointer<QToolButton> frameSelection_;
    QPointer<QComboBox> projectionChoice_;
    QPointer<QDoubleSpinBox> cameraSpeed_;
    QPointer<QComboBox> scenario_;
    QPointer<QPushButton> gameToggle_;
    QPointer<QPushButton> gameStep_;
    QPointer<QAction> gameReviewAction_;
    std::optional<qt::GameReplayReview> pendingReplayReview_;
    QPointer<QPushButton> gameStop_;
    QPointer<QAction> gamePlayAction_;
    QPointer<QAction> gameStopAction_;
    QPointer<QAction> gameOnlyMenuAction_;
    QPointer<ViewportFrame> viewportFrame_;
    const int frameLimit_;
    const QSize hiddenViewport_;
    const QSize gameAspect_;
    const std::optional<float> fixedDelta_;
    const std::string requestedAsset_;
    const float previewOrbitRate_;
    const std::optional<float> previewFinalZoom_;
    const bool includeAssetParts_;
    std::optional<qt::AutomationMetrics> metrics_;
    bool metricsWritten_ = false;
    QString captureOutput_;
    QString captureSequence_;
    int sequenceFramesSaved_ = 0;
    int captureFrame_ = 0;
    bool captureQueued_ = false;
    bool scriptedCapture_ = false;
    const bool showOpenError_;
    std::function<bool(std::optional<int>)> openScene_;
    std::function<bool()> standaloneBusy_;
    std::function<void(const QString&)> rendererChanged_;
    std::function<void()> firstPresent_;
    std::function<void()> frameLimitComplete_;
    std::vector<std::pair<int, std::optional<int>>> sceneOpens_;
    std::size_t nextSceneOpen_ = 0;
    QTimer timer_;
    QElapsedTimer previewClock_;
    QElapsedTimer flightClock_;
    qt::SceneCamera camera_;
    qt::SceneCamera previewCamera_;
    qt::SceneCamera actorCamera_;
    QByteArray viewedCamera_;
    qt::AssetPreviewFraming previewFraming_;
    bool previewCameraNeedsReset_ = true;
#ifdef __linux__
    std::unique_ptr<SdlForeignWindow> sdlWindow_;
    WId hiddenNativeId_ = 0;
    QSize hiddenNativeSize_;
#endif
    std::unique_ptr<IRenderBackend> renderer_;
    QSize pixelSize_;
    std::string sceneId_;
    std::string renderError_;
    QList<QByteArray> selectedIds_;
    mutable std::size_t selectedIndex_ = 0;
    std::optional<PlacementDrag> drag_;
    std::optional<CameraDrag> cameraDrag_;
    std::optional<qt::TransformHandle> hoveredHandle_;
    qt::TransformTool transformTool_ = qt::TransformTool::Move;
    qreal pixelRatio_ = 0.0;
    int framesRendered_ = 0;
    bool focused_ = false;
    bool closed_ = false;
    IEditorProjectRuntime* previewRuntime_ = nullptr;
    std::optional<WorkspaceAsset> previewAsset_;
    struct PendingSceneOpen {
        EditorClock::time_point requestedAt;
        qt::SceneOpenTimings timings;
    };
    std::optional<PendingSceneOpen> pendingSceneOpen_;
    bool presented_ = false;
    bool scenePreferenceDirty_ = true;
    bool rendererInitialized_ = false;
    bool sceneNeedsPrewarm_ = true;
    bool holdFrameLimit_ = false;
    bool startOnFirstFrame_;
    bool frameStartupSelection_;
};

struct ProjectView {
    SceneViewport& viewport;
    QMenu& edit;
    QMenu& view;
    qt::ProjectPlayControls play;
};

ProjectView configureWindow(qt::ProjectWindow& window, Project& project, const LaunchOptions& launch, bool showOpenError) {
    window.setWindowTitle(QStringLiteral("Phlosion Editor — %1")
        .arg(QString::fromStdString(project.descriptor.displayName)));
    const auto available = window.screen()->availableGeometry().adjusted(16, 44, -16, -16);
    const auto size = QSize(1240, 750).boundedTo(available.size());
    window.resize(size);
    window.move(available.center() - QPoint(size.width() / 2, size.height() / 2));
    window.setDockNestingEnabled(true);
    window.setCorner(Qt::BottomLeftCorner, Qt::BottomDockWidgetArea);
    window.setCorner(Qt::BottomRightCorner, Qt::BottomDockWidgetArea);

    auto* hierarchy = new QDockWidget(QStringLiteral("Outliner"), &window);
    hierarchy->setObjectName(QStringLiteral("HierarchyDock"));
    auto* hierarchyPanel = new QWidget(hierarchy);
    auto* hierarchyLayout = new QVBoxLayout(hierarchyPanel);
    hierarchyLayout->setContentsMargins(0, 0, 0, 0);
    auto* scenePicker = new QComboBox(hierarchyPanel);
    scenePicker->setAccessibleName(QStringLiteral("Open scene"));
    scenePicker->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    scenePicker->setMinimumContentsLength(12);
    const auto& descriptor = project.descriptor;
    const auto startup = std::ranges::find(descriptor.scenes, descriptor.startupSceneId, &ProjectScene::sceneId);
    const auto startupIndex = static_cast<int>(startup - descriptor.scenes.begin());
    for (const auto& scene : descriptor.scenes) {
        scenePicker->addItem(QString::fromStdString(scene.displayName));
        scenePicker->setItemData(scenePicker->count() - 1,
            QStringLiteral("%1 · %2").arg(QString::fromStdString(scene.category), QString::fromStdString(scene.status)),
            Qt::ToolTipRole);
    }
    scenePicker->setCurrentIndex(startupIndex);
    scenePicker->setVisible(descriptor.scenes.size() > 1);
    hierarchyLayout->addWidget(scenePicker);
    auto& runtime = project.runtime();
    auto* sceneHierarchy = new qt::SceneHierarchy(runtime, hierarchyPanel);
    sceneHierarchy->setParentLookup([&project](const char* id) { return project.sceneParent(id); });
    sceneHierarchy->setScene(QString::fromStdString(startup->displayName));
    hierarchyLayout->addWidget(sceneHierarchy, 1);
    hierarchy->setWidget(hierarchyPanel);
    window.addDockWidget(Qt::RightDockWidgetArea, hierarchy);
    auto* inspectorDock = new QDockWidget(QStringLiteral("Inspector"), &window);
    inspectorDock->setObjectName(QStringLiteral("InspectorDock"));
    auto* inspectorScroll = new QScrollArea(inspectorDock);
    inspectorScroll->setWidgetResizable(true);
    inspectorScroll->setFrameShape(QFrame::NoFrame);
    inspectorScroll->setFocusPolicy(Qt::StrongFocus);
    inspectorScroll->setAccessibleName(QStringLiteral("Inspector"));
    auto* inspectorStack = new QStackedWidget(inspectorScroll);
    auto* inspector = new SceneObjectInspector(inspectorStack);
    auto* assetPreview = new qt::AssetPreview(inspectorStack);
    inspectorStack->addWidget(inspector);
    inspectorStack->addWidget(assetPreview);
    inspectorScroll->setWidget(inspectorStack);
    inspectorDock->setWidget(inspectorScroll);
    window.splitDockWidget(hierarchy, inspectorDock, Qt::Vertical);

    auto* edit = window.menuBar()->addMenu(QStringLiteral("&Edit"));
    auto* view = window.menuBar()->addMenu(QStringLiteral("&View"));
    auto* panels = view->addMenu(QStringLiteral("&Panels"));
    panels->addAction(hierarchy->toggleViewAction());
    panels->addAction(inspectorDock->toggleViewAction());
    auto* dockLayout = view->addMenu(QStringLiteral("&Dock Layout"));
    const auto moveOutliner = [&](Qt::DockWidgetArea area, const QString& label) {
        auto* action = dockLayout->addAction(label);
        QObject::connect(action, &QAction::triggered, hierarchy, [&window, hierarchy, area] {
            if (hierarchy->isFloating() || window.dockWidgetArea(hierarchy) != area) {
                hierarchy->setFloating(false);
                window.addDockWidget(area, hierarchy);
            }
            hierarchy->show();
            hierarchy->raise();
        });
    };
    moveOutliner(Qt::RightDockWidgetArea, QStringLiteral("Outliner on the &Right"));
    moveOutliner(Qt::LeftDockWidgetArea, QStringLiteral("Outliner on the &Left"));
    auto* cameraMenu = view->addMenu(QStringLiteral("Scene &Camera"));
    auto* undo = edit->addAction(QStringLiteral("&Undo Scene Edit"));
    auto* redo = edit->addAction(QStringLiteral("&Redo Scene Edit"));
    undo->setShortcuts(QKeySequence::Undo);
    redo->setShortcuts(QKeySequence::Redo);
    edit->addSeparator();
    auto* duplicate = edit->addAction(QStringLiteral("&Duplicate Object"));
    auto* repeat = edit->addAction(QStringLiteral("Repeat Selection…"));
    repeat->setStatusTip(QStringLiteral("Create copies at regular offsets and save them as one edit."));
    auto* remove = edit->addAction(QStringLiteral("De&lete Object"));
    auto* translateSelection = edit->addAction(QStringLiteral("&Translate Selected Objects…"));
    auto* arrangeSelection = edit->addAction(QStringLiteral("&Arrange Selected Objects…"));
    auto* snap = edit->addAction(QStringLiteral("Snap to Surface\tEnd"));
    snap->setStatusTip(QStringLiteral("Lower each selected object to the surface below it. Press End in the Scene viewport."));
    auto* fixtureLights = edit->addAction(QStringLiteral("Fixture Lights…"));
    auto* attachments = edit->addAction(QStringLiteral("Edit Attachments…"));
    attachments->setStatusTip(QStringLiteral("Change which parent the selected objects follow. Keep their world transforms."));
    auto* checkPlacement = edit->addAction(QStringLiteral("Check Placement…"));
    checkPlacement->setStatusTip(QStringLiteral("Check supports and clearance. Preview a snap before saving."));
    auto* reviewPlan = edit->addAction(QStringLiteral("Review Transform &Plan…"));
    auto* reviewPlacement = edit->addAction(QStringLiteral("Review Asset &Placement…"));
    auto* browseSource = edit->addAction(QStringLiteral("&Browse Source Asset"));
    browseSource->setShortcut(QKeySequence(QStringLiteral("Ctrl+B")));
    auto* status = new QLabel(QStringLiteral("Starting Scene viewport…"));
    auto* statusBar = window.statusBar();
    statusBar->addPermanentWidget(status);
    statusBar->showMessage(QStringLiteral("Select an object in Scene or the Outliner."));
    auto* central = new QWidget;
    window.setCentralWidget(central);
    auto* layout = new QVBoxLayout(central);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    auto* headingRow = new QHBoxLayout;
    headingRow->setContentsMargins(8, 3, 8, 3);
    auto* heading = new QLabel(QStringLiteral("Scene"), central);
    heading->setMinimumHeight(22);
    heading->setTextFormat(Qt::PlainText);
    headingRow->addWidget(heading, 1);
    auto* back = new QPushButton(QStringLiteral("Back to Scene"), central);
    auto* resetPreview = new QPushButton(QStringLiteral("Reset View"), central);
    auto* previewParts = new QPushButton(QStringLiteral("Inspect Parts"), central);
    previewParts->setToolTip(QStringLiteral("Inspect the previewed asset's parts in the Content Browser."));
    resetPreview->setToolTip(QStringLiteral("Frame the asset again (Home)"));
    headingRow->addWidget(resetPreview);
    headingRow->addWidget(previewParts);
    headingRow->addWidget(back);
    layout->addLayout(headingRow);
    auto surface = std::make_unique<SceneViewport>(project, *status, window, *undo, *redo, launch, showOpenError);
    auto* sceneWindow = surface.get();
    sceneWindow->addSceneGuideAction(*view, launch.hideSceneGuides);
    if (launch.frameLimit == 0 && launch.hiddenViewport.isEmpty()) {
        auto* reloadChangedScene = new QPushButton(QStringLiteral("Reload Changed Scene"), statusBar);
        reloadChangedScene->setToolTip(QStringLiteral("The authored scene file changed on disk. Reload it to see the saved changes."));
        statusBar->addPermanentWidget(reloadChangedScene);
        reloadChangedScene->hide();
        QObject::connect(reloadChangedScene, &QPushButton::clicked, &window.reloadSceneAction(), &QAction::trigger);
        sceneWindow->bindSceneSource(*reloadChangedScene);
    }
    auto* performanceDock = new QDockWidget(QStringLiteral("Performance"), &window);
    performanceDock->setObjectName(QStringLiteral("PerformanceDock"));
    auto* performancePanel = new qt::PerformancePanel(QString::fromStdString(descriptor.projectId),
        QFileInfo(project.path.parent_path()).filePath(), launch.performanceRequest, performanceDock);
    performanceDock->setWidget(performancePanel);
    window.addDockWidget(Qt::RightDockWidgetArea, performanceDock);
    performanceDock->setVisible(launch.showPerformance);
    panels->addAction(performanceDock->toggleViewAction());
    view->addAction(&performancePanel->comparisonAction());
    sceneWindow->bindPerformance(*performancePanel, *performanceDock);
    const bool viewportPlacement = project.dropSceneAsset != nullptr;
    auto* viewport = new ViewportFrame(std::move(surface), !launch.hiddenViewport.isEmpty(), viewportPlacement, *central);
    window.setBeforeClose([viewport = QPointer<SceneViewport>(sceneWindow)] {
        if (viewport) {
            viewport->saveSceneCamera();
            viewport->closeProject();
        }
    });
    QObject::connect(qApp, &QCoreApplication::aboutToQuit, sceneWindow, &SceneViewport::closeProject);
    sceneWindow->bindHierarchy(*sceneHierarchy);
    sceneWindow->bindInspector(*inspector);
    sceneWindow->bindAssetPreview(*inspectorStack, *assetPreview);
    sceneWindow->bindObjectActions(*duplicate, *repeat, *remove, *translateSelection, *arrangeSelection, *snap, *checkPlacement,
                                   *attachments, *fixtureLights, *reviewPlan, *reviewPlacement, *browseSource);
    sceneWindow->addSelectionSetActions(*edit->addMenu(QStringLiteral("Selection &Sets")));
    sceneWindow->addCameraActions(*cameraMenu);
    sceneWindow->bindPreviewControls(*heading, *back, *resetPreview, *previewParts);
    auto* workspaceTools = new QToolBar(QStringLiteral("Workspace"), &window);
    workspaceTools->setObjectName(QStringLiteral("EditorWorkspaceToolbar"));
    workspaceTools->setAllowedAreas(Qt::TopToolBarArea);
    workspaceTools->setMovable(false);
    workspaceTools->setFloatable(false);
    workspaceTools->setIconSize(QSize(16, 16));
    window.addToolBar(Qt::TopToolBarArea, workspaceTools);

    QDockWidget* placeActorsDock = nullptr;
    if (project.placeActorCatalog) {
        auto* dock = new QDockWidget(QStringLiteral("Place Actors"), &window);
        placeActorsDock = dock;
        dock->setObjectName(QStringLiteral("PlaceActorsDock"));
        auto* panel = new qt::PlaceActors(window.placeActorHistory(), viewportPlacement, dock);
        panel->onHistoryChanged = [&window](const qt::PlaceActorHistory& history) { window.savePlaceActorHistory(history); };
        dock->setWidget(panel);
        window.addDockWidget(Qt::LeftDockWidgetArea, dock);
        window.resizeDocks({dock}, {320}, Qt::Horizontal);
        panels->addAction(dock->toggleViewAction());
        sceneWindow->bindPlaceActors(*panel);
    }
    QDockWidget* landscapeDock = nullptr;
    QDockWidget* foliageDock = nullptr;
    QDockWidget* modelingDock = nullptr;
    QDockWidget* meshPaintDock = nullptr;
    if (project.landscapeTools && project.landscapeTools->describe && project.landscapeTools->create &&
        project.landscapeTools->remove && project.landscapeTools->stroke) {
        auto* dock = new QDockWidget(QStringLiteral("Landscape"), &window);
        dock->setObjectName(QStringLiteral("LandscapeDock"));
        auto* panel = new qt::LandscapePanel(dock);
        dock->setWidget(panel);
        window.addDockWidget(Qt::LeftDockWidgetArea, dock);
        dock->hide();
        landscapeDock = dock;
        sceneWindow->bindLandscape(*panel, *dock);
    }
    if (project.foliageTools && project.foliageTools->describe && project.foliageTools->stroke) {
        auto* dock = new QDockWidget(QStringLiteral("Foliage"), &window);
        dock->setObjectName(QStringLiteral("FoliageDock"));
        auto* panel = new qt::FoliagePanel(dock);
        dock->setWidget(panel);
        window.addDockWidget(Qt::LeftDockWidgetArea, dock);
        dock->hide();
        foliageDock = dock;
        sceneWindow->bindFoliage(*panel, *dock);
    }
    if (project.modelingTools && project.modelingTools->available && project.modelingTools->stroke) {
        auto* dock = new QDockWidget(QStringLiteral("Modeling"), &window);
        dock->setObjectName(QStringLiteral("ModelingDock"));
        auto* panel = new qt::ModelingPanel(dock);
        dock->setWidget(panel);
        window.addDockWidget(Qt::LeftDockWidgetArea, dock);
        dock->hide();
        modelingDock = dock;
        sceneWindow->bindModeling(*panel, *dock);
    }
    if (project.meshPaintTools && project.meshPaintTools->available && project.meshPaintTools->stroke) {
        auto* dock = new QDockWidget(QStringLiteral("Mesh Paint"), &window);
        dock->setObjectName(QStringLiteral("MeshPaintDock"));
        auto* panel = new qt::MeshPaintPanel(dock);
        dock->setWidget(panel);
        window.addDockWidget(Qt::LeftDockWidgetArea, dock);
        dock->hide();
        meshPaintDock = dock;
        sceneWindow->bindMeshPaint(*panel, *dock);
    }
    if (landscapeDock || foliageDock || modelingDock || meshPaintDock) {
        auto* modesMenu = view->addMenu(QStringLiteral("Editor &Mode"));
        auto* modes = new qt::EditorModes(window, *workspaceTools, *modesMenu,
            placeActorsDock, landscapeDock, foliageDock, modelingDock, meshPaintDock);
        sceneWindow->bindEditorModes(*modes);
    }
    sceneWindow->addTransformControls(*headingRow, *central);
    sceneWindow->addGameControls(*workspaceTools, *viewport, launch.gamePreview);
    if (!launch.sceneSelection.isEmpty()) {
        sceneWindow->selectStartupObjects(launch.sceneSelection);
    }
    layout->addWidget(viewport, 1);
    std::function<std::string(const WorkspaceAsset&)> describeParts;
    if (project.supportsAssetParts()) {
        describeParts = [&project](const WorkspaceAsset& asset) { return project.describeAssetParts(asset); };
    }
    auto* assets = qt::addAssetBrowser(window, runtime, descriptor, project.path.parent_path(),
        [sceneWindow](const WorkspaceAsset& asset) { sceneWindow->previewAsset(asset); },
        [sceneWindow](const WorkspaceAsset& asset) { sceneWindow->placeAsset(asset); }, viewportPlacement,
        [sceneWindow](std::string_view id) { sceneWindow->selectAssetInstances(id); }, std::move(describeParts),
        [&project](const char* id, const char* key) { return project.assetPartImage(id, key); },
        project.describeAssetBrowser, project.assetBrowserSources,
        launch.interactive() && !launch.assetPreview ? qt::AssetCatalogStartup::Background : qt::AssetCatalogStartup::Synchronous,
        [&project](const char* path, std::string* error) {
            return !project.refreshStaticImport || project.refreshStaticImport(&project.runtime(), path, error);
        });
    sceneWindow->bindAssetBrowser(*assets);
    performancePanel->setAssetBrowser(*assets);
    if (const auto& request = launch.assetPreview) {
        const auto catalog = qt::assetBrowserAssets(*assets);
        auto match = std::ranges::find(catalog, request->asset, &WorkspaceAsset::id);
        if (match == catalog.end()) {
            match = std::ranges::find(catalog, request->asset, &WorkspaceAsset::path);
        }
        if (match == catalog.end() || !match->previewable3d) {
            throw std::runtime_error("No previewable asset with ID or path " + request->asset + ".");
        }
        sceneWindow->previewAsset(*match, &*request);
    }
    panels->addAction(assets->toggleViewAction());
    window.addContentDrawer(*view, *assets);
    window.resizeDocks({assets}, {302}, Qt::Vertical);
    auto* focus = view->addMenu(QStringLiteral("&Focus"));
    window.addFocusAction(*focus, QStringLiteral("&Viewport"), QKeySequence(QStringLiteral("Ctrl+Shift+F6")),
        *viewport);
    window.addFocusAction(*focus, QStringLiteral("&Outliner"), QKeySequence(QStringLiteral("Ctrl+Shift+F7")),
        sceneHierarchy->tree(), hierarchy);
    window.addFocusAction(*focus, QStringLiteral("&Inspector"), QKeySequence(QStringLiteral("Ctrl+Shift+F8")),
        *inspectorScroll, inspectorDock);
    window.addFocusAction(*focus, QStringLiteral("&Content Browser"), QKeySequence(QStringLiteral("Ctrl+Shift+F9")),
        *assets->widget(), assets);
    window.addCommandPaletteAction(*view);
    sceneWindow->addReplayReviewAction(*view);
    auto* capture = view->addAction(QStringLiteral("Save &Viewport Image…"));
    QObject::connect(capture, &QAction::triggered, sceneWindow, &SceneViewport::saveViewportImage);
    auto* compareImages = view->addAction(QStringLiteral("Compare Viewport &Images…"));
    QObject::connect(compareImages, &QAction::triggered, &window, [&window, folder = QFileInfo(project.path).absolutePath()] {
        qt::showViewportImageComparison(window, folder);
    });
    auto* commands = qt::addProjectCommands(window, runtime,
        [sceneWindow](const QByteArray& id, std::span<const EditorProjectCommandValue> values) {
            sceneWindow->runProjectCommand(id, values);
        }, view->addMenu(QStringLiteral("Project &Commands")));
    sceneWindow->bindProjectCommands(*commands);
    panels->addAction(commands->toggleViewAction());
    window.tabifyDockWidget(inspectorDock, commands);
    inspectorDock->raise();
    window.resizeDocks({hierarchy}, {306}, Qt::Horizontal);
    window.resizeDocks({hierarchy, inspectorDock}, {330, 200}, Qt::Vertical);
    auto play = qt::addProjectPlayControls(window, *view, project.cookAndPlay, project.reviewExport,
        descriptor.playConfigurations,
        project.path, QString::fromStdString(project.renderer), project.defaultSceneId,
        [sceneWindow] { sceneWindow->pauseForStandalone(); });
    sceneWindow->addGameActions(play.profilesMenu);
    if (play.selectScene) {
        play.selectScene(descriptor.startupSceneId);
    }
    sceneWindow->setStandaloneBusy(std::move(play.busy));
    sceneWindow->setRendererChanged(std::move(play.setRenderer));
    sceneWindow->bindScenePicker(*scenePicker, window.reloadSceneAction(),
        [&, scenePicker, sceneWindow, sceneHierarchy, assets, commands, activeIndex = startupIndex,
            setCookScene = std::move(play.selectScene)](std::optional<int> selection) mutable {
            if (selection == activeIndex) {
                return true;
            }
            const bool reopen = !selection;
            const int index = selection.value_or(activeIndex);
            const auto& scene = project.descriptor.scenes[static_cast<std::size_t>(index)];
            if (!sceneWindow->switchScene(scene)) {
                scenePicker->setCurrentIndex(activeIndex);
                return false;
            }
            activeIndex = index;
            scenePicker->setCurrentIndex(index);
            if (!reopen) {
                sceneHierarchy->setScene(QString::fromStdString(scene.displayName));
            }
            qt::reloadAssetBrowser(*assets);
            qt::reloadProjectCommands(*commands);
            if (setCookScene) {
                setCookScene(scene.sceneId);
            }
            return true;
        }, launch.sceneOpens);
    if (launch.placementPlan) sceneWindow->applyStartupPlacement(*launch.placementPlan);
    return {*sceneWindow, *edit, *view, std::move(play)};
}

struct GameplayControls {
    QAction* rebuild;
    QLabel* status;
    QPlainTextEdit* output;

    void update(const EditorGameplayReload& reload, bool standaloneBuilding = false) const {
        rebuild->setEnabled(!reload.building() && !reload.ready() && !standaloneBuilding);
        status->setText(QString::fromStdString(reload.status()));
        const auto log = QString::fromStdString(reload.log());
        if (output->toPlainText() != log) {
            output->setPlainText(log);
        }
    }
};

GameplayControls addGameplayControls(qt::ProjectWindow& window, EditorGameplayReload& reload) {
    auto* menu = window.menuBar()->addMenu(QStringLiteral("&Gameplay"));
    auto* rebuild = menu->addAction(QStringLiteral("&Rebuild Gameplay"));
    QObject::connect(rebuild, &QAction::triggered, &window, [&] { reload.requestBuild(); });
    auto* automatic = menu->addAction(QStringLiteral("&Auto Reload"));
    automatic->setCheckable(true);
    automatic->setChecked(reload.automatic());
    QObject::connect(automatic, &QAction::toggled, &window, [&](bool enabled) { reload.setAutomatic(enabled); });

    auto* dock = new QDockWidget(QStringLiteral("Gameplay Build"), &window);
    dock->setObjectName(QStringLiteral("GameplayBuildDock"));
    auto* panel = new QWidget(dock);
    auto* layout = new QVBoxLayout(panel);
    auto* status = new QLabel(panel);
    status->setTextFormat(Qt::PlainText);
    status->setWordWrap(true);
    layout->addWidget(status);
    auto* output = new QPlainTextEdit(panel);
    output->setReadOnly(true);
    output->setAccessibleName(QStringLiteral("Gameplay compiler output"));
    layout->addWidget(output);
    dock->setWidget(panel);
    window.addDockWidget(Qt::BottomDockWidgetArea, dock);
    menu->addAction(dock->toggleViewAction());
    QObject::connect(rebuild, &QAction::triggered, dock, &QWidget::show);
    dock->hide();
    return {rebuild, status, output};
}

QActionGroup& addRendererPreferences(QMenu& edit, const Project& project, const std::string& preference,
                                     std::string& request) {
    auto* rendering = edit.addMenu(QStringLiteral("&Preferences"))->addMenu(QStringLiteral("&Rendering"));
    auto* choices = new QActionGroup(rendering);
    const auto add = [&](const std::string& id) {
        auto* action = rendering->addAction(rendererName(id));
        action->setData(QString::fromStdString(id));
        action->setCheckable(true);
        choices->addAction(action);
        action->setChecked(id == preference);
    };
    add("auto");
    for (const auto& id : project.enrolledRenderers) {
        add(id);
    }
    QObject::connect(choices, &QActionGroup::triggered, rendering, [&](const QAction* action) {
        request = action->data().toString().toStdString();
    });
    return *choices;
}

struct PreviousWorkspace {
    ProjectModuleCopies modules;
    std::string renderer;
    // Empty for gameplay reloads. A renderer preference is saved after presentation.
    std::string newRendererPreference;
};

int runProject(QApplication& application, const QString& descriptorPath, const qt::ProjectBrowserPaths& paths,
               std::string_view renderer, std::string_view startupScene, LaunchOptions launch, bool showOpenError) {
    const bool interactive = launch.interactive();
    const bool verifyRebuild = launch.rebuildGameplay && !interactive;
    const auto path = QFileInfo(descriptorPath).filesystemFilePath();
    const engine::render::shader_cache::ProjectPackageScope shaderPackage(path.parent_path());
    EditorGameplayReload reload;
    if (interactive || launch.rebuildGameplay) {
        reload.configure(path, PHLOSION_EDITOR_BUILD_CONFIGURATION, interactive);
    }
    if (launch.rebuildGameplay && !reload.available()) {
        throw std::runtime_error(reload.status().empty() ? "The project does not configure gameplay reload." : reload.status());
    }
    const bool readPreference = interactive && renderer.empty();
    auto requestedRenderer = renderer.empty() ? std::string("auto") : std::string(renderer);
    if (readPreference) {
        requestedRenderer = qt::savedRendererPreference(descriptorPath, paths.stateDirectory).toStdString();
    }
    const auto rememberedScene = interactive && startupScene.empty() && launch.gamePreview.isEmpty()
        ? qt::savedStartupScene(descriptorPath, paths.stateDirectory).toStdString()
        : std::string{};
    const auto projectStarted = EditorClock::now();
    std::unique_ptr<Project> project;
    QString sceneRecovery;
    try {
        project = std::make_unique<Project>(path, requestedRenderer, startupScene, reload.available(),
            ProjectModuleCopies{}, readPreference, rememberedScene, projectStarted);
    } catch (const SavedSceneRejected& failure) {
        try {
            project = std::make_unique<Project>(path, requestedRenderer, startupScene, reload.available(),
                ProjectModuleCopies{}, readPreference, std::string_view{}, projectStarted);
        } catch (const std::exception& startupFailure) {
            throw std::runtime_error("Could not reopen " + rememberedScene + ". " + failure.what() +
                "\nCould not open the startup scene. " + startupFailure.what());
        }
        std::cerr << "[Qt Scene] Could not reopen " << rememberedScene << ". " << failure.what() << '\n';
        std::cout << "[Qt Scene] saved-scene-recovery requested=" << rememberedScene
            << " opened=" << project->descriptor.startupSceneId << '\n' << std::flush;
        sceneRecovery = QStringLiteral("Opened the startup scene after the saved scene failed to load.");
    }
    if (launch.sceneTransformScript) {
        launch.sceneTransformScript->checkContext(project->descriptor.projectId, project->descriptor.startupSceneId);
    }
    if (!launch.inputReplay.empty() && !project->sdlGameInput()) {
        throw std::runtime_error("--input-replay requires a project with the SDL Game input extension.");
    }
    if (!launch.standalonePlayId.isEmpty() &&
        std::ranges::find(project->descriptor.playConfigurations, launch.standalonePlayId.toStdString(),
                          &PlayConfiguration::id) == project->descriptor.playConfigurations.end()) {
        throw std::runtime_error("Unknown play configuration: " + launch.standalonePlayId.toStdString());
    }
    if (!launch.cookedCaptureOutput.isEmpty() && (!project->cookAndPlay || !project->cookAndPlay->supportsCapture)) {
        throw std::runtime_error("The project does not configure Cook & Play capture.");
    }
    if (!launch.cookedExportDirectory.isEmpty() && !project->cookAndPlay) {
        throw std::runtime_error("The project does not configure a scene cooker.");
    }
    if ((!launch.cookedCaptureOutput.isEmpty() || !launch.cookedExportDirectory.isEmpty()) &&
        launch.sceneOpens.empty() &&
        !project->cookAndPlay->canCookScene(project->descriptor.startupSceneId, project->defaultSceneId)) {
        throw std::runtime_error("The active scene cannot start Cook & Play.");
    }
    std::optional<WorkspaceSnapshot> workspace;
    std::optional<PreviousWorkspace> previous;
    std::string rendererPreference = project->rendererPreference;
    std::string requestedSwitch;
    std::string rendererRecovery;
    bool migratePreference = readPreference && requestedRenderer != rendererPreference;
    bool rebuildFailed = false;
    constexpr int replaceWorkspace = 23;
    for (;;) {
        std::unique_ptr<Project> replacement;
        int exitCode = 1;
        std::string activationError;
        try {
            const auto workspaceStarted = EditorClock::now();
            qt::ProjectWindow window(descriptorPath, QString::fromStdString(project->descriptor.displayName), paths, interactive);
            auto [viewport, edit, view, play] = configureWindow(window, *project, launch, showOpenError && !previous);
            QActionGroup* rendererMenu = interactive ? &addRendererPreferences(edit, *project,
                previous && !previous->newRendererPreference.empty() ? previous->newRendererPreference : rendererPreference,
                requestedSwitch) : nullptr;
            std::optional<GameplayControls> controls;
            if (reload.available()) {
                controls = addGameplayControls(window, reload);
                controls->update(reload);
            } else if (!reload.status().empty()) {
                window.statusBar()->showMessage(QString::fromStdString(reload.status()), 8000);
            }
            auto& resetDockLayout = window.addResetDockLayoutAction(view);
            QObject::connect(&resetDockLayout, &QAction::triggered, &viewport, &SceneViewport::restoreEditorTools);
            if (workspace) {
                viewport.restoreSnapshot(*workspace);
            } else {
                window.restoreWorkspace();
            }
            viewport.restoreEditorTools();
            if (launch.showPerformance) {
                window.findChild<QDockWidget*>(QStringLiteral("PerformanceDock"))->show();
            }
            if (!launch.cookedCaptureOutput.isEmpty()) {
                viewport.setFrameLimitComplete([&] {
                    play.captureCooked({launch.cookedCaptureOutput, launch.hiddenViewport,
                        launch.cookedCaptureDeadline, launch.cookedCaptureManifest},
                        [](bool success) { QCoreApplication::exit(success ? 0 : 1); });
                });
            } else if (!launch.cookedExportDirectory.isEmpty()) {
                viewport.setFrameLimitComplete([&] {
                    play.exportCooked(launch.cookedExportDirectory, [](bool success) { QCoreApplication::exit(success ? 0 : 1); });
                });
            }
            viewport.holdFrameLimit((verifyRebuild && launch.rebuildGameplay) || !launch.standalonePlayId.isEmpty());
            const auto saveRenderer = [&](const std::string& preference) {
                rendererPreference = preference;
                if (!window.saveRendererPreference(QString::fromStdString(preference))) {
                    window.statusBar()->showMessage(QStringLiteral("The renderer is active. The preference could not be saved."), 10000);
                    return;
                }
                window.statusBar()->showMessage(QStringLiteral("Active renderer: %1").arg(rendererName(project->renderer)), 8000);
            };
            viewport.setFirstPresent([&] {
                if (previous) {
                    if (previous->newRendererPreference.empty()) {
                        reload.reloaded(true, {});
                        window.statusBar()->showMessage(QString::fromStdString(reload.status()), 8000);
                        std::cout << "[Qt Gameplay] restored scene=" << workspace->sceneId << '\n' << std::flush;
                    } else {
                        saveRenderer(previous->newRendererPreference);
                        std::cout << "[Qt Renderer] switched to " << project->renderer
                            << " scene=" << workspace->sceneId << '\n' << std::flush;
                    }
                    previous.reset();
                } else if (!rendererRecovery.empty()) {
                    window.statusBar()->showMessage(QString::fromStdString(rendererRecovery), 12000);
                    rendererRecovery.clear();
                } else if (!sceneRecovery.isEmpty()) {
                    window.statusBar()->showMessage(sceneRecovery, 12000);
                    sceneRecovery.clear();
                } else if (rebuildFailed) {
                    std::cout << "[Qt Gameplay] restored previous module scene=" << workspace->sceneId << '\n' << std::flush;
                    rebuildFailed = verifyRebuild;
                    if (verifyRebuild && !launch.standalonePlayId.isEmpty()) {
                        QCoreApplication::exit(1);
                    }
                } else if (migratePreference) {
                    migratePreference = false;
                    saveRenderer(rendererPreference);
                }
            });

            const auto replace = [&](WorkspaceSnapshot state, std::string newPreference) {
                workspace = std::move(state);
                previous = PreviousWorkspace{project->moduleCopies(), project->renderer, std::move(newPreference)};
                launch.rebuildGameplay = false;
                launch.playGamePreview = false;
                launch.gamePreview.clear();
                launch.assetPreview.reset();
                launch.sceneCameraPosition.reset();
                launch.sceneCameraTarget.reset();
                launch.sceneSelection.clear();
                launch.frameSceneSelection = false;
                QCoreApplication::exit(replaceWorkspace);
            };

            bool startupBuildIssued = false;
            auto lastStatus = QString::fromStdString(reload.status());
            QTimer buildTimer;
            if (rendererMenu || controls || !launch.standalonePlayId.isEmpty()) {
                QObject::connect(&buildTimer, &QTimer::timeout, &window, [&] {
                    if (previous) {
                        return;
                    }
                    if (!requestedSwitch.empty() && !reload.building() && !reload.ready() &&
                        !launch.rebuildGameplay && viewport.canReload()) {
                        const auto next = std::exchange(requestedSwitch, {});
                        const auto& first = next == "auto" ? project->enrolledRenderers.front() : next;
                        if (first == project->renderer) {
                            saveRenderer(next);
                        } else {
                            try {
                                auto state = viewport.snapshot();
                                replacement = std::make_unique<Project>(path, next, state.sceneId,
                                    reload.available(), project->moduleCopies());
                                replace(std::move(state), next);
                            } catch (const std::exception& error) {
                                for (auto* action : rendererMenu->actions()) {
                                    action->setChecked(action->data().toString().toStdString() == rendererPreference);
                                }
                                window.statusBar()->showMessage(QStringLiteral("Renderer switch failed. %1")
                                    .arg(QString::fromUtf8(error.what())), 12000);
                            }
                        }
                        return;
                    }
                    if (play.setGameplayBuilding) {
                        play.setGameplayBuilding(reload.building() || reload.ready() || launch.rebuildGameplay);
                    }
                    if (viewport.presented() && !launch.standalonePlayId.isEmpty() &&
                        !reload.building() && !reload.ready() && !launch.rebuildGameplay) {
                        const auto id = std::exchange(launch.standalonePlayId, {});
                        if (!play.launch) {
                            std::cerr << "[Qt Play] Unknown play configuration: " << id.toStdString() << '\n';
                            QCoreApplication::exit(1);
                            return;
                        }
                        play.launch(id, [&](bool success) {
                            viewport.holdFrameLimit(false);
                            if (launch.exitAfterPlayLaunch || (!success && !interactive)) {
                                QCoreApplication::exit(success ? 0 : 1);
                            }
                        });
                        return;
                    }
                    if (!controls) {
                        return;
                    }
                    const bool standaloneBuilding = play.building && play.building();
                    if (standaloneBuilding) {
                        controls->update(reload, true);
                        return;
                    }
                    if (launch.rebuildGameplay && !startupBuildIssued && viewport.presented()) {
                        reload.requestBuild();
                        startupBuildIssued = true;
                    }
                    reload.tick();
                    if (reload.building()) {
                        viewport.cancelPerformanceRecording(QStringLiteral("Recording cancelled because gameplay is building."));
                    }
                    controls->update(reload);
                    if (play.setGameplayBuilding) {
                        play.setGameplayBuilding(reload.building() || reload.ready() || launch.rebuildGameplay);
                    }
                    const auto status = QString::fromStdString(reload.status());
                    if (status != lastStatus) {
                        lastStatus = status;
                        window.statusBar()->showMessage(status, 8000);
                    }
                    if (startupBuildIssued && !reload.building() && !reload.ready()) {
                        startupBuildIssued = false;
                        launch.rebuildGameplay = false;
                        if (verifyRebuild) {
                            QCoreApplication::exit(1);
                            return;
                        }
                    }
                    if (reload.ready() && viewport.canReload()) {
                        try {
                            auto state = viewport.snapshot();
                            replacement = std::make_unique<Project>(path, project->renderer, state.sceneId, true);
                            reload.tick();
                            if (!reload.ready()) {
                                replacement.reset();
                                return;
                            }
                            replace(std::move(state), {});
                        } catch (const std::exception& error) {
                            reload.reloaded(false, std::string(error.what()) + " Current version kept.");
                            window.statusBar()->showMessage(QString::fromStdString(reload.status()), 10000);
                        }
                    }
                });
                buildTimer.start(120);
            }
            project->startup.workspaceSetupMs = elapsedMilliseconds(workspaceStarted);
            if (launch.hiddenViewport.isEmpty()) {
                window.setAttribute(Qt::WA_ShowWithoutActivating, !interactive || (workspace && !workspace->activeWindow));
                window.show();
            } else {
                viewport.startHidden();
            }
            exitCode = application.exec();
            if (exitCode == 0 && !viewport.metricsComplete()) {
                throw std::runtime_error("The editor exited before completing its metrics capture.");
            }
            if (exitCode == 0 && !viewport.viewportCaptureComplete()) {
                throw std::runtime_error("The editor exited before saving its viewport image.");
            }
            if ((exitCode == 0 || exitCode == replaceWorkspace) && !viewport.recordingComplete()) {
                throw std::runtime_error("The editor exited before completing its performance recording.");
            }
            if (exitCode == 0 && window.returnsToProjectBrowser()) {
                return kReturnToProjectBrowser;
            }
            activationError = viewport.renderError();
        } catch (const std::exception& error) {
            if (!previous || replacement) {
                throw;
            }
            activationError = error.what();
        }
        if (exitCode == replaceWorkspace && replacement) {
            launch.performanceRequest.reset();
            project = std::move(replacement);
        } else if (exitCode != 0 && previous) {
            auto lastGood = std::move(*previous);
            previous.reset();
            project = std::make_unique<Project>(path, lastGood.renderer, workspace->sceneId,
                                                 reload.available(), std::move(lastGood.modules));
            if (lastGood.newRendererPreference.empty()) {
                reload.reloaded(false, activationError + " Previous version restored.");
                rebuildFailed = true;
            } else {
                rendererRecovery = "Renderer switch failed. Previous renderer restored. " + activationError;
                std::cerr << "[Qt Renderer] " << rendererRecovery << '\n';
            }
        } else {
            return verifyRebuild && rebuildFailed ? 1 : exitCode;
        }
    }
}

} // namespace

int main(int argc, char** argv) {
    const QCommandLineOption verifyCookOption(QStringLiteral("verify-cook"),
        QStringLiteral("Verify an exported cooked folder without opening the editor"), QStringLiteral("directory"));
    const QCommandLineOption compareImagesOption(QStringLiteral("compare-viewport-images"),
        QStringLiteral("Compare this reference PNG with a candidate PNG without opening the editor"), QStringLiteral("reference.png"));
    const QCommandLineOption requireIdenticalOption(QStringLiteral("require-identical"),
        QStringLiteral("Return a failure code when compared viewport images differ"));
    const std::string_view first = argc > 1 ? argv[1] : "";
    if (first == "--verify-cook" || first.starts_with("--verify-cook=")) {
        QCoreApplication application(argc, argv);
        QCommandLineParser parser;
        parser.addHelpOption();
        parser.addOption(verifyCookOption);
        parser.process(application);
        const auto directory = parser.value(verifyCookOption);
        if (directory.isEmpty() || !parser.positionalArguments().empty()) {
            std::cerr << "Use --verify-cook=<directory> with an exported cooked folder.\n";
            return 1;
        }
        const auto check = qt::verifyCookManifest(directory);
        std::cout << "[Phlosion Cook Verify] " << check.report.toStdString() << '\n';
        return check.matches ? 0 : 1;
    }
    if (first == "--compare-viewport-images" || first.starts_with("--compare-viewport-images=")) {
        QCoreApplication application(argc, argv);
        QCommandLineParser parser;
        parser.addHelpOption();
        parser.addOptions({compareImagesOption, requireIdenticalOption});
        parser.addPositionalArgument(QStringLiteral("candidate.png"), QStringLiteral("Candidate viewport PNG"));
        parser.process(application);
        const auto references = parser.values(compareImagesOption);
        const auto candidates = parser.positionalArguments();
        if (references.size() != 1 || references.front().isEmpty() || candidates.size() != 1 || candidates.front().isEmpty()) {
            std::cerr << "Use --compare-viewport-images=<reference.png> <candidate.png> [--require-identical].\n";
            return 2;
        }
        try {
            const auto reference = qt::readViewportPng(references.front());
            const auto candidate = qt::readViewportPng(candidates.front());
            const auto difference = qt::compareViewportImagePixels(reference, candidate);
            const bool identical = difference.changedPixels == 0;
            std::cout << nlohmann::json{
                {"schema", "phlosion-viewport-image-comparison-v1"}, {"identical", identical},
                {"width", reference.width()}, {"height", reference.height()},
                {"changed_pixels", difference.changedPixels}, {"mean_channel_error", difference.meanChannelError},
                {"maximum_channel_error", difference.maximumChannelError}
            }.dump() << '\n';
            return parser.isSet(requireIdenticalOption) && !identical ? 1 : 0;
        } catch (const std::exception& error) {
            std::cerr << error.what() << '\n';
            return 2;
        }
    }
    const auto started = std::chrono::steady_clock::now();
    QApplication application(argc, argv);
    QCoreApplication::setOrganizationName(QStringLiteral("Phlosion"));
    QCoreApplication::setApplicationName(QStringLiteral("Phlosion Qt Editor"));
    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("Phlosion Qt Widgets editor prototype"));
    parser.addHelpOption();
    const QCommandLineOption projectOption(QStringLiteral("project"), QStringLiteral("Project descriptor"), QStringLiteral("path"));
    const QCommandLineOption rendererOption(QStringLiteral("renderer"), QStringLiteral("Use the project renderer order, D3D12, or Vulkan"), QStringLiteral("name"), QStringLiteral("auto"));
    const QCommandLineOption sceneOption(QStringLiteral("scene"), QStringLiteral("Open this project scene at startup"), QStringLiteral("id"));
    const QCommandLineOption cameraPositionOption(QStringLiteral("scene-camera-position"), QStringLiteral("Set the starting Scene camera position"), QStringLiteral("x,y,z"));
    const QCommandLineOption cameraTargetOption(QStringLiteral("scene-camera-target"), QStringLiteral("Set the starting Scene camera target"), QStringLiteral("x,y,z"));
    const QCommandLineOption cameraFileOption(QStringLiteral("scene-camera-file"),
        QStringLiteral("Load the starting Scene camera position and target from JSON"), QStringLiteral("path"));
    const QCommandLineOption selectObjectOption(QStringLiteral("select-object"), QStringLiteral("Select a Scene object by stable ID. Repeat for a group."), QStringLiteral("id"));
    const QCommandLineOption frameSelectionOption(QStringLiteral("frame-selection"), QStringLiteral("Start with the requested Scene selection framed"));
    const QCommandLineOption planViewOption(QStringLiteral("scene-plan-view"), QStringLiteral("Start in the project's optional overhead Plan view"));
    const QCommandLineOption hideGuidesOption(QStringLiteral("hide-scene-guides"), QStringLiteral("Hide project placement guides in the Scene viewport"));
    const QCommandLineOption sceneTransformScriptOption(QStringLiteral("scene-transform-script"),
        QStringLiteral("Run scene transform commands during a hidden launch"), QStringLiteral("path"));
    const QCommandLineOption placementPlanOption(QStringLiteral("apply-asset-placement"),
        QStringLiteral("Apply a guarded asset placement plan before rendering a hidden Scene"), QStringLiteral("path"));
    const QCommandLineOption previewOption(QStringLiteral("game-preview"), QStringLiteral("Select this Game preview at startup"), QStringLiteral("id"));
    const QCommandLineOption playOption(QStringLiteral("play-game-preview"), QStringLiteral("Start the selected Game preview immediately"));
    const QCommandLineOption aspectOption(QStringLiteral("game-aspect"), QStringLiteral("Fit Game to 16:9 or 21:9"), QStringLiteral("ratio"));
    const QCommandLineOption deltaOption(QStringLiteral("fixed-delta"), QStringLiteral("Advance a preview by a fixed time per frame"), QStringLiteral("seconds"));
    const QCommandLineOption replayOption(QStringLiteral("input-replay"), QStringLiteral("Replay scripted SDL Game input in a bounded launch"), QStringLiteral("path"));
    const QCommandLineOption realTimeReplayOption(QStringLiteral("real-time-replay"), QStringLiteral("Run the input replay with the Game preview's wall clock"));
    const QCommandLineOption assetOption(QStringLiteral("asset-preview"), QStringLiteral("Open an asset preview by exact catalog ID or path"), QStringLiteral("asset"));
    const QCommandLineOption animationOption(QStringLiteral("asset-preview-animation"), QStringLiteral("Select an exact animation name, zero-based index or bind pose"), QStringLiteral("clip"));
    const QCommandLineOption timeOption(QStringLiteral("asset-preview-time"), QStringLiteral("Seek to a time and pause the asset preview"), QStringLiteral("seconds"));
    const QCommandLineOption assetPartsOption(QStringLiteral("asset-preview-parts"),
        QStringLiteral("Include the selected asset's parts in a hidden metrics report"));
    const QCommandLineOption soundOption(QStringLiteral("asset-preview-sound"), QStringLiteral("Enable sound in the requested asset preview"));
    const QCommandLineOption qualityOption(QStringLiteral("asset-preview-quality"), QStringLiteral("Set model preview quality (low, medium, high, ultra)"), QStringLiteral("quality"));
    const QCommandLineOption materialOption(QStringLiteral("asset-preview-material-view"), QStringLiteral("Choose a model preview material view"), QStringLiteral("view"));
    const QCommandLineOption lightingOption(QStringLiteral("asset-preview-lighting"), QStringLiteral("Set model preview lighting (source, studio, albedo, grazing, za)"), QStringLiteral("lighting"));
    const QCommandLineOption frontOption(QStringLiteral("asset-preview-front"), QStringLiteral("Frame the asset from the front"));
    const QCommandLineOption backOption(QStringLiteral("asset-preview-back"), QStringLiteral("Frame the asset from the back"));
    const QCommandLineOption yawOption(QStringLiteral("asset-preview-yaw"), QStringLiteral("Set the preview camera yaw"), QStringLiteral("degrees"));
    const QCommandLineOption orbitRateOption(QStringLiteral("asset-preview-orbit-rate"),
        QStringLiteral("Turn the hidden asset preview camera at a fixed speed"), QStringLiteral("degrees-per-second"));
    const QCommandLineOption elevationOption(QStringLiteral("asset-preview-elevation"), QStringLiteral("Set the preview camera elevation"), QStringLiteral("degrees"));
    const QCommandLineOption zoomOption(QStringLiteral("asset-preview-zoom"), QStringLiteral("Move the preview camera closer"), QStringLiteral("amount"));
    const QCommandLineOption finalZoomOption(QStringLiteral("asset-preview-final-zoom"),
        QStringLiteral("Dolly to this zoom by the last frame of a hidden asset capture"), QStringLiteral("amount"));
    const QCommandLineOption offsetOption(QStringLiteral("asset-preview-target-offset-y"), QStringLiteral("Offset the preview target by asset radii"), QStringLiteral("radii"));
    const QCommandLineOption fieldOfViewOption(QStringLiteral("asset-preview-fov"),
        QStringLiteral("Set the asset preview camera's vertical field of view"), QStringLiteral("degrees"));
    const QCommandLineOption metricsOption(QStringLiteral("metrics-output"), QStringLiteral("Write JSON timings when a bounded run completes"), QStringLiteral("path"));
    const QCommandLineOption viewportCaptureOption(QStringLiteral("capture-viewport"),
        QStringLiteral("Save the presented viewport as a PNG in a bounded hidden run"), QStringLiteral("path"));
    const QCommandLineOption viewportSequenceOption(QStringLiteral("capture-viewport-sequence"),
        QStringLiteral("Save consecutive viewport frames to a new directory in a bounded hidden run"), QStringLiteral("directory"));
    const QCommandLineOption viewportCaptureFrameOption(QStringLiteral("capture-viewport-frame"),
        QStringLiteral("Save from this zero-based presented frame (default 0)"), QStringLiteral("index"));
    const QCommandLineOption metricsWarmupOption(QStringLiteral("metrics-warmup-samples"), QStringLiteral("Exclude this many initial frames from steady timing summaries"), QStringLiteral("count"), QStringLiteral("10"));
    const QCommandLineOption statsOption(QStringLiteral("stats"), QStringLiteral("Show the Performance dock"));
    const QCommandLineOption recordAtOption(QStringLiteral("record-performance-at"), QStringLiteral("Start recording after this zero-based presented frame"), QStringLiteral("frame"));
    const QCommandLineOption durationOption(QStringLiteral("record-performance-seconds"), QStringLiteral("Record this many real-time seconds"), QStringLiteral("seconds"), QStringLiteral("30"));
    const QCommandLineOption warmupOption(QStringLiteral("record-performance-warmup-seconds"), QStringLiteral("Skip this much time before recording performance"), QStringLiteral("seconds"), QStringLiteral("2"));
    const QCommandLineOption performanceOutputOption(QStringLiteral("performance-output"), QStringLiteral("Write the completed performance recording to this file"), QStringLiteral("path"));
    const QCommandLineOption exitAfterRecordingOption(QStringLiteral("exit-after-performance-recording"),
        QStringLiteral("Exit as soon as a scripted performance recording is saved"));
    const QCommandLineOption framesOption(QStringLiteral("frames"), QStringLiteral("Exit after presenting this many frames"), QStringLiteral("count"));
    const QCommandLineOption hiddenOption(QStringLiteral("hidden"), QStringLiteral("Run without showing the editor window"));
    const QCommandLineOption sizeOption(QStringLiteral("viewport-size"), QStringLiteral("Size of a hidden viewport in physical pixels"), QStringLiteral("widthxheight"), QStringLiteral("1280x720"));
    const QCommandLineOption switchOption(QStringLiteral("open-scene-at"), QStringLiteral("Open a scene after this many frames. Repeat in ascending order."), QStringLiteral("frame:id"));
    const QCommandLineOption reloadSceneOption(QStringLiteral("reload-scene-at"),
        QStringLiteral("Reload the active scene after this many frames. Repeat in ascending order."), QStringLiteral("frame"));
    const QCommandLineOption stateOption(QStringLiteral("state-directory"), QStringLiteral("Directory for editor workspace state"), QStringLiteral("path"));
    const QCommandLineOption projectsOption(QStringLiteral("projects-directory"), QStringLiteral("Directory to discover projects in the project browser"), QStringLiteral("path"));
    const QCommandLineOption rebuildOption(QStringLiteral("rebuild-gameplay"), QStringLiteral("Build and reload the project gameplay module after opening"));
    const QCommandLineOption launchPlayOption(QStringLiteral("launch-play"), QStringLiteral("Launch a standalone play configuration"), QStringLiteral("id"));
    const QCommandLineOption exitAfterPlayOption(QStringLiteral("exit-after-play-launch"), QStringLiteral("Exit after starting the configured standalone game"));
    const QCommandLineOption cookedCaptureOption(QStringLiteral("cook-and-capture"),
        QStringLiteral("After the editor frames, cook the active scene and capture standalone .png and .json files"),
        QStringLiteral("output-prefix"));
    const QCommandLineOption cookedCaptureTimeoutOption(QStringLiteral("cook-capture-timeout-ms"),
        QStringLiteral("Stop an unfinished cook and capture at this deadline from editor startup"), QStringLiteral("ms"));
    const QCommandLineOption cookedCaptureManifestOption(QStringLiteral("cook-manifest"),
        QStringLiteral("Write the cooked file inventory as <output-prefix>.cook.json"));
    const QCommandLineOption cookedExportOption(QStringLiteral("cook-scene-to"),
        QStringLiteral("Cook the saved scene into a new directory"), QStringLiteral("directory"));
    QCommandLineOption showOpenErrorOption(QStringLiteral("show-open-error"));
    showOpenErrorOption.setFlags(QCommandLineOption::HiddenFromHelp);
    parser.addOptions({projectOption, rendererOption, sceneOption, cameraPositionOption, cameraTargetOption, cameraFileOption,
                       selectObjectOption, frameSelectionOption, planViewOption, hideGuidesOption, sceneTransformScriptOption, placementPlanOption, previewOption, playOption,
                       aspectOption, deltaOption, replayOption, realTimeReplayOption, metricsOption, metricsWarmupOption,
                       viewportCaptureOption, viewportSequenceOption, viewportCaptureFrameOption,
                       statsOption, recordAtOption, durationOption, warmupOption, performanceOutputOption, exitAfterRecordingOption,
                       assetOption, animationOption, timeOption, soundOption, qualityOption, materialOption, lightingOption,
                       frontOption, backOption, yawOption, orbitRateOption, elevationOption, zoomOption, finalZoomOption, offsetOption, fieldOfViewOption, assetPartsOption,
                       framesOption, hiddenOption, sizeOption, switchOption, reloadSceneOption, stateOption, projectsOption, rebuildOption,
                       launchPlayOption, exitAfterPlayOption, cookedCaptureOption, cookedCaptureTimeoutOption,
                       cookedCaptureManifestOption, cookedExportOption, verifyCookOption,
                       compareImagesOption, requireIdenticalOption, showOpenErrorOption});
    parser.process(application);

    auto descriptorPath = parser.value(projectOption);
    const bool showOpenError = parser.isSet(showOpenErrorOption) && !parser.isSet(hiddenOption);
    try {
        if (parser.isSet(verifyCookOption)) {
            throw std::runtime_error("Run --verify-cook by itself with the path to an exported cooked folder.");
        }
        if (parser.isSet(compareImagesOption) || parser.isSet(requireIdenticalOption)) {
            throw std::runtime_error("Start with --compare-viewport-images=<reference.png> <candidate.png> to compare captures.");
        }
        LaunchOptions launch;
        if (parser.isSet(cameraPositionOption)) {
            launch.sceneCameraPosition = parseCameraPoint(parser, cameraPositionOption);
        }
        if (parser.isSet(cameraTargetOption)) {
            launch.sceneCameraTarget = parseCameraPoint(parser, cameraTargetOption);
        }
        if (parser.isSet(cameraFileOption)) {
            if (launch.sceneCameraPosition || launch.sceneCameraTarget || parser.isSet(playOption) ||
                parser.isSet(assetOption) || parser.isSet(cookedCaptureOption) || parser.isSet(cookedExportOption)) {
                throw std::runtime_error("--scene-camera-file sets the starting Scene view by itself.");
            }
            QFile file(parser.value(cameraFileOption));
            if (!file.open(QIODevice::ReadOnly)) {
                throw std::runtime_error("Could not read the Scene camera file. " + file.errorString().toStdString());
            }
            const auto bytes = file.read(qt::maxSceneCameraJsonBytes + 1);
            const auto pose = qt::readSceneCameraJson(std::string_view(bytes.constData(), static_cast<std::size_t>(bytes.size())));
            if (!pose || file.error() != QFileDevice::NoError) {
                throw std::runtime_error("The Scene camera requires valid JSON with distinct position and target coordinates.");
            }
            launch.sceneCameraPosition = pose->position;
            launch.sceneCameraTarget = pose->target;
        }
        for (const auto& value : parser.values(selectObjectOption)) {
            const auto id = value.toUtf8();
            if (value.trimmed().isEmpty() || launch.sceneSelection.contains(id)) {
                throw std::runtime_error("--select-object requires distinct, non-empty Scene object IDs.");
            }
            launch.sceneSelection.append(id);
        }
        launch.frameSceneSelection = parser.isSet(frameSelectionOption);
        launch.scenePlanView = parser.isSet(planViewOption);
        launch.hideSceneGuides = parser.isSet(hideGuidesOption);
        if (launch.frameSceneSelection && (launch.sceneSelection.isEmpty() || launch.sceneCameraPosition ||
                                           launch.sceneCameraTarget)) {
            throw std::runtime_error("Use --frame-selection with --select-object to choose the starting Scene camera.");
        }
        if (!launch.sceneSelection.isEmpty() && (parser.isSet(playOption) || parser.isSet(assetOption))) {
            throw std::runtime_error("--select-object requires the Scene viewport at startup.");
        }
        const auto renderer = parser.isSet(rendererOption) ? parser.value(rendererOption).toStdString() : std::string{};
        if (parser.isSet(rendererOption) && renderer.empty()) {
            throw std::runtime_error("Choose --renderer=auto, --renderer=d3d12, or --renderer=vulkan.");
        }
        launch.rebuildGameplay = parser.isSet(rebuildOption);
        launch.standalonePlayId = parser.value(launchPlayOption);
        launch.exitAfterPlayLaunch = parser.isSet(exitAfterPlayOption);
        if ((parser.isSet(launchPlayOption) || launch.exitAfterPlayLaunch) && launch.standalonePlayId.isEmpty()) {
            throw std::runtime_error("Standalone play requires --launch-play=<id>.");
        }
        if (parser.isSet(framesOption)) {
            bool parsed = false;
            launch.frameLimit = parser.value(framesOption).toInt(&parsed);
            if (!parsed || launch.frameLimit <= 0) {
                throw std::runtime_error("--frames must be a positive integer.");
            }
        }
        if (parser.isSet(hiddenOption)) {
            if (launch.frameLimit == 0) {
                throw std::runtime_error("--hidden requires a bounded run with --frames.");
            }
            const auto dimensions = parser.value(sizeOption).split(QLatin1Char('x'));
            bool widthValid = false;
            bool heightValid = false;
            const int width = dimensions.value(0).toInt(&widthValid);
            const int height = dimensions.value(1).toInt(&heightValid);
            if (dimensions.size() != 2 || !widthValid || !heightValid ||
                width < 64 || width > 4096 || height < 64 || height > 4096) {
                throw std::runtime_error("--viewport-size must be WIDTHxHEIGHT with both dimensions between 64 and 4096.");
            }
            launch.hiddenViewport = QSize(width, height);
        } else if (parser.isSet(sizeOption)) {
            throw std::runtime_error("--viewport-size requires --hidden.");
        }
        if (parser.isSet(cookedCaptureOption)) {
            const auto prefix = parser.value(cookedCaptureOption);
            if (prefix.isEmpty() || launch.hiddenViewport.isEmpty() || launch.rebuildGameplay ||
                !launch.standalonePlayId.isEmpty()) {
                throw std::runtime_error("--cook-and-capture requires an output prefix and a bounded hidden run of the editor.");
            }
            launch.cookedCaptureOutput = QFileInfo(prefix).absoluteFilePath();
        }
        if (parser.isSet(cookedCaptureTimeoutOption)) {
            bool valid = false;
            const int timeout = parser.value(cookedCaptureTimeoutOption).toInt(&valid);
            if (!valid || timeout <= 0 || launch.cookedCaptureOutput.isEmpty()) {
                throw std::runtime_error("--cook-capture-timeout-ms requires --cook-and-capture and a positive millisecond budget.");
            }
            launch.cookedCaptureDeadline = started + std::chrono::milliseconds(timeout);
        }
        launch.cookedCaptureManifest = parser.isSet(cookedCaptureManifestOption);
        if (launch.cookedCaptureManifest && launch.cookedCaptureOutput.isEmpty()) {
            throw std::runtime_error("--cook-manifest requires --cook-and-capture.");
        }
        if (parser.isSet(cookedExportOption)) {
            const auto destination = parser.value(cookedExportOption);
            if (destination.isEmpty() || launch.hiddenViewport.isEmpty() || launch.rebuildGameplay ||
                !launch.standalonePlayId.isEmpty() || !launch.cookedCaptureOutput.isEmpty()) {
                throw std::runtime_error("--cook-scene-to requires a new folder and a bounded hidden cook-only run.");
            }
            launch.cookedExportDirectory = QFileInfo(destination).absoluteFilePath();
        }
        if (parser.isSet(metricsOption)) {
            launch.metricsOutput = parser.value(metricsOption);
            if (launch.metricsOutput.isEmpty() || launch.frameLimit == 0 || launch.rebuildGameplay ||
                !launch.standalonePlayId.isEmpty()) {
                throw std::runtime_error("--metrics-output requires a path and --frames in a single editor run.");
            }
        }
        if (parser.isSet(metricsWarmupOption)) {
            bool parsed = false;
            launch.metricsWarmupSamples = parser.value(metricsWarmupOption).toInt(&parsed);
            if (launch.metricsOutput.isEmpty() || !parsed || launch.metricsWarmupSamples < 0) {
                throw std::runtime_error("--metrics-warmup-samples requires --metrics-output and a non-negative integer.");
            }
        }
        if (parser.isSet(viewportCaptureOption)) {
            launch.viewportCapture = parser.value(viewportCaptureOption);
            if (!launch.viewportCapture.endsWith(QStringLiteral(".png"), Qt::CaseInsensitive) || launch.hiddenViewport.isEmpty() ||
                parser.isSet(rebuildOption) || parser.isSet(launchPlayOption) || parser.isSet(cookedCaptureOption) ||
                parser.isSet(cookedExportOption)) {
                throw std::runtime_error("--capture-viewport requires a PNG path and a bounded hidden viewport launch.");
            }
            for (const auto& option : {metricsOption, performanceOutputOption}) {
                if (parser.isSet(option) && QFileInfo(parser.value(option)).absoluteFilePath().compare(
                        QFileInfo(launch.viewportCapture).absoluteFilePath(), Qt::CaseInsensitive) == 0) {
                    throw std::runtime_error("Use separate paths for the viewport image and performance output.");
                }
            }
        }
        if (parser.isSet(viewportSequenceOption)) {
            const auto path = parser.value(viewportSequenceOption);
            if (path.isEmpty() || launch.hiddenViewport.isEmpty() || parser.isSet(viewportCaptureOption) ||
                parser.isSet(rebuildOption) || parser.isSet(launchPlayOption) || parser.isSet(cookedCaptureOption) ||
                parser.isSet(cookedExportOption) || parser.isSet(exitAfterRecordingOption)) {
                throw std::runtime_error("--capture-viewport-sequence requires a new directory and a bounded hidden viewport launch.");
            }
            launch.viewportCaptureSequence = QFileInfo(path).absoluteFilePath();
        }
        if (parser.isSet(viewportCaptureFrameOption)) {
            bool parsed = false;
            launch.viewportCaptureFrame = parser.value(viewportCaptureFrameOption).toInt(&parsed);
            if ((launch.viewportCapture.isEmpty() && launch.viewportCaptureSequence.isEmpty()) || !parsed ||
                launch.viewportCaptureFrame < 0 || launch.viewportCaptureFrame >= launch.frameLimit) {
                throw std::runtime_error("--capture-viewport-frame requires a viewport capture and an index within --frames.");
            }
        }
        launch.showPerformance = parser.isSet(statsOption);
        if (parser.isSet(recordAtOption)) {
            auto& recording = launch.performanceRequest.emplace();
            bool parsed = false;
            recording.startFrame = parser.value(recordAtOption).toInt(&parsed);
            if (!parsed || recording.startFrame < 0 ||
                (launch.frameLimit > 0 && recording.startFrame >= launch.frameLimit) ||
                launch.rebuildGameplay || !launch.standalonePlayId.isEmpty()) {
                throw std::runtime_error("--record-performance-at requires a non-negative frame within a single editor run.");
            }
            recording.duration = parser.value(durationOption).toDouble(&parsed);
            if (!parsed || !std::isfinite(recording.duration) || recording.duration < 0.1 || recording.duration > 300) {
                throw std::runtime_error("--record-performance-seconds must be between 0.1 and 300.");
            }
            recording.warmup = parser.value(warmupOption).toDouble(&parsed);
            if (!parsed || !std::isfinite(recording.warmup) || recording.warmup < 0 || recording.warmup > 30) {
                throw std::runtime_error("--record-performance-warmup-seconds must be between 0 and 30.");
            }
            recording.output = parser.value(performanceOutputOption);
            recording.exitAfterSave = parser.isSet(exitAfterRecordingOption);
            if (recording.exitAfterSave && (parser.isSet(switchOption) || parser.isSet(sceneTransformScriptOption) ||
                parser.isSet(cookedCaptureOption) || parser.isSet(cookedExportOption))) {
                throw std::runtime_error("Run --exit-after-performance-recording separately from scene scripts or cooking.");
            }
            if (parser.isSet(performanceOutputOption) && recording.output.isEmpty()) {
                throw std::runtime_error("--performance-output requires a file path.");
            }
            if (!recording.output.isEmpty() && !launch.metricsOutput.isEmpty() &&
                QFileInfo(recording.output).absoluteFilePath().compare(
                    QFileInfo(launch.metricsOutput).absoluteFilePath(), Qt::CaseInsensitive) == 0) {
                throw std::runtime_error("Use separate paths for performance recording and metrics output.");
            }
        } else if (parser.isSet(durationOption) || parser.isSet(warmupOption) || parser.isSet(performanceOutputOption) ||
                   parser.isSet(exitAfterRecordingOption)) {
            throw std::runtime_error("Performance recording options require --record-performance-at.");
        }
        int previousFrame = 0;
        for (const auto& request : parser.values(switchOption)) {
            const auto separator = request.indexOf(u':');
            bool parsed = false;
            const auto frame = request.left(separator).toInt(&parsed);
            if (!parsed || separator < 1 || separator + 1 == request.size() || frame <= previousFrame ||
                (launch.frameLimit > 0 && frame >= launch.frameLimit)) {
                throw std::runtime_error("--open-scene-at requires FRAME:SCENE_ID with increasing positive frames before --frames.");
            }
            launch.sceneOpens.push_back({frame, request.mid(separator + 1).toStdString()});
            previousFrame = frame;
        }
        previousFrame = 0;
        for (const auto& request : parser.values(reloadSceneOption)) {
            bool parsed = false;
            const auto frame = request.toInt(&parsed);
            if (!parsed || frame <= previousFrame || (launch.frameLimit > 0 && frame >= launch.frameLimit)) {
                throw std::runtime_error("--reload-scene-at requires increasing positive frames before --frames.");
            }
            launch.sceneOpens.push_back({frame, {}});
            previousFrame = frame;
        }
        std::ranges::sort(launch.sceneOpens, {}, &ScheduledSceneOpen::frame);
        if (std::ranges::adjacent_find(launch.sceneOpens, std::ranges::equal_to{}, &ScheduledSceneOpen::frame)
            != launch.sceneOpens.end()) {
            throw std::runtime_error("Scene open and reload schedules cannot share a frame.");
        }
        const auto startupScene = parser.value(sceneOption);
        if (parser.isSet(sceneOption) && startupScene.isEmpty()) {
            throw std::runtime_error("--scene requires a scene ID.");
        }
        launch.gamePreview = parser.value(previewOption);
        if (parser.isSet(previewOption) && launch.gamePreview.isEmpty()) {
            throw std::runtime_error("--game-preview requires a preview ID.");
        }
        launch.playGamePreview = parser.isSet(playOption);
        if (parser.isSet(aspectOption)) {
            const auto aspect = parser.value(aspectOption);
            if (aspect == QStringLiteral("16:9")) {
                launch.gameAspect = QSize(16, 9);
            } else if (aspect == QStringLiteral("21:9")) {
                launch.gameAspect = QSize(21, 9);
            } else {
                throw std::runtime_error("--game-aspect must be 16:9 or 21:9.");
            }
        }
        if (parser.isSet(deltaOption)) {
            bool parsed = false;
            const auto seconds = parser.value(deltaOption).toFloat(&parsed);
            if (!parsed || !std::isfinite(seconds) || seconds <= 0.0f) {
                throw std::runtime_error("--fixed-delta must be a positive finite number of seconds.");
            }
            launch.fixedDelta = std::clamp(seconds, 0.0001f, 1.0f);
        }
        const bool realTimeReplay = parser.isSet(realTimeReplayOption);
        if (realTimeReplay && (!parser.isSet(replayOption) || parser.isSet(deltaOption))) {
            throw std::runtime_error("--real-time-replay requires --input-replay and cannot be combined with --fixed-delta.");
        }
        if (parser.isSet(replayOption)) {
            launch.inputReplay = QFileInfo(parser.value(replayOption)).filesystemFilePath();
            if (launch.inputReplay.empty() || launch.frameLimit < 1 || launch.frameLimit > 10'000) {
                throw std::runtime_error("--input-replay requires a script path and --frames between 1 and 10000.");
            }
            if (!launch.sceneOpens.empty() || launch.rebuildGameplay || !launch.standalonePlayId.isEmpty()) {
                throw std::runtime_error("--input-replay runs one Game preview for the entire launch.");
            }
            launch.playGamePreview = true;
            if (!realTimeReplay) {
                launch.fixedDelta = launch.fixedDelta.value_or(1.0f / 60.0f);
            }
        }
        if (parser.isSet(sceneTransformScriptOption)) {
            const auto script = QFileInfo(parser.value(sceneTransformScriptOption)).filesystemFilePath();
            if (script.empty() || launch.hiddenViewport.isEmpty()) {
                throw std::runtime_error("--scene-transform-script requires a script path and a hidden launch with --frames.");
            }
            if (launch.playGamePreview || parser.isSet(assetOption) || !launch.sceneOpens.empty() || launch.rebuildGameplay ||
                !launch.standalonePlayId.isEmpty()) {
                throw std::runtime_error("--scene-transform-script runs one Scene for the entire launch.");
            }
            launch.sceneTransformScript = EditorSceneTransformScript::read(script, launch.frameLimit);
        }
        if (parser.isSet(placementPlanOption)) {
            const auto plan = QFileInfo(parser.value(placementPlanOption)).filesystemFilePath();
            if (plan.empty() || launch.hiddenViewport.isEmpty() || launch.frameLimit < 1) {
                throw std::runtime_error("--apply-asset-placement requires a plan path and a hidden launch with --frames.");
            }
            if (launch.playGamePreview || parser.isSet(assetOption) || !launch.sceneOpens.empty() || launch.rebuildGameplay ||
                !launch.standalonePlayId.isEmpty() || !launch.cookedCaptureOutput.isEmpty() || !launch.cookedExportDirectory.isEmpty()) {
                throw std::runtime_error("--apply-asset-placement runs one Scene for the entire launch.");
            }
            launch.placementPlan = GuardedAssetPlacementPlan::read(plan);
        }
        if (parser.isSet(assetOption)) {
            auto& asset = launch.assetPreview.emplace();
            asset.asset = parser.value(assetOption).toStdString();
            if (asset.asset.empty() || launch.playGamePreview || !launch.standalonePlayId.isEmpty()) {
                throw std::runtime_error("--asset-preview requires an asset ID or path and opens its own viewport.");
            }
            if (parser.isSet(animationOption)) {
                const auto value = parser.value(animationOption);
                bool parsed = false;
                const int clip = value.toInt(&parsed);
                if (value.compare(QStringLiteral("bind"), Qt::CaseInsensitive) == 0) {
                    asset.animation = -1;
                } else if (parsed && clip >= -1) {
                    asset.animation = clip;
                } else if (!parsed && !value.trimmed().isEmpty()) {
                    asset.animationName = value.toStdString();
                } else {
                    throw std::runtime_error("--asset-preview-animation requires a clip name, index or bind.");
                }
            }
            if (parser.isSet(timeOption)) {
                bool parsed = false;
                const auto seconds = parser.value(timeOption).toFloat(&parsed);
                if (!parsed || !std::isfinite(seconds) || seconds < 0.0f) {
                    throw std::runtime_error("--asset-preview-time requires finite, non-negative seconds.");
                }
                asset.time = seconds;
            }
            asset.sound = parser.isSet(soundOption);
            asset.includeParts = parser.isSet(assetPartsOption);
            if (asset.includeParts && (launch.hiddenViewport.isEmpty() || launch.metricsOutput.isEmpty())) {
                throw std::runtime_error("--asset-preview-parts requires a hidden run with --metrics-output.");
            }
            const auto choice = [&](const QCommandLineOption& option, const QStringList& values) -> std::optional<int> {
                if (!parser.isSet(option)) {
                    return std::nullopt;
                }
                const auto value = parser.value(option).toLower();
                const auto index = values.indexOf(value);
                bool parsed = false;
                const auto numeric = value.toInt(&parsed);
                if (index >= 0) {
                    return static_cast<int>(index);
                }
                if (parsed && numeric >= 0 && numeric < values.size()) {
                    return numeric;
                }
                throw std::runtime_error("Invalid --" + option.names().front().toStdString() + " value.");
            };
            asset.quality = choice(qualityOption, {"low", "medium", "high", "ultra"});
            asset.material = choice(materialOption, {"composite", "raw", "albedo", "normal", "roughness", "metallic", "ao", "emissive"});
            asset.lighting = choice(lightingOption, {"source", "studio", "albedo", "grazing", "za"});
            if (parser.isSet(frontOption) && parser.isSet(backOption)) {
                throw std::runtime_error("Choose either --asset-preview-front or --asset-preview-back.");
            }
            const auto number = [&](const QCommandLineOption& option) {
                bool parsed = false;
                const auto value = parser.value(option).toFloat(&parsed);
                if (!parsed || !std::isfinite(value)) {
                    throw std::runtime_error("--" + option.names().front().toStdString() + " requires a finite number.");
                }
                return value;
            };
            asset.framing.back = parser.isSet(backOption);
            if (parser.isSet(yawOption)) {
                asset.framing.yawDegrees = std::remainder(number(yawOption), 360.0f);
            }
            if (parser.isSet(orbitRateOption)) {
                if (launch.hiddenViewport.isEmpty() || !launch.fixedDelta) {
                    throw std::runtime_error("--asset-preview-orbit-rate requires a bounded hidden launch with --fixed-delta.");
                }
                asset.orbitDegreesPerSecond = number(orbitRateOption);
            }
            if (parser.isSet(elevationOption)) {
                asset.framing.elevationDegrees = std::clamp(number(elevationOption), -85.0f, 85.0f);
            }
            if (parser.isSet(zoomOption)) {
                asset.framing.zoom = std::clamp(number(zoomOption), 0.0f, 20.0f);
            }
            if (parser.isSet(finalZoomOption)) {
                if (launch.hiddenViewport.isEmpty() || !launch.fixedDelta || launch.frameLimit < 2) {
                    throw std::runtime_error("--asset-preview-final-zoom requires at least two hidden frames with --fixed-delta.");
                }
                asset.finalZoom = std::clamp(number(finalZoomOption), 0.0f, 20.0f);
            }
            if (parser.isSet(offsetOption)) {
                asset.framing.targetOffsetY = std::clamp(number(offsetOption), -2.0f, 2.0f);
            }
            if (parser.isSet(fieldOfViewOption)) {
                const float degrees = number(fieldOfViewOption);
                if (degrees <= 0.0f || degrees >= 179.0f) {
                    throw std::runtime_error("--asset-preview-fov must be greater than 0 and less than 179 degrees.");
                }
                asset.framing.verticalFovDegrees = degrees;
            }
        } else if (parser.isSet(animationOption) || parser.isSet(timeOption) || parser.isSet(soundOption) || parser.isSet(qualityOption) ||
                   parser.isSet(materialOption) || parser.isSet(lightingOption) ||
                   parser.isSet(frontOption) || parser.isSet(backOption) || parser.isSet(yawOption) ||
                   parser.isSet(elevationOption) || parser.isSet(zoomOption) || parser.isSet(offsetOption) ||
                   parser.isSet(fieldOfViewOption) || parser.isSet(orbitRateOption) || parser.isSet(finalZoomOption) ||
                   parser.isSet(assetPartsOption)) {
            throw std::runtime_error("Asset preview settings require --asset-preview.");
        }
        if (parser.isSet(projectOption) && descriptorPath.isEmpty()) {
            throw std::runtime_error("--project requires a project descriptor path.");
        }
        const auto stateDirectory = parser.isSet(stateOption)
            ? QDir(parser.value(stateOption)).absolutePath() : QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
        if (stateDirectory.isEmpty() || (parser.isSet(stateOption) && parser.value(stateOption).isEmpty())) {
            throw std::runtime_error("The editor needs a workspace state directory.");
        }
        const auto projectsDirectory = parser.value(projectsOption);
        if (parser.isSet(projectsOption) && projectsDirectory.isEmpty()) {
            throw std::runtime_error("--projects-directory requires a path.");
        }
        const QDir applicationDirectory(QCoreApplication::applicationDirPath());
        const auto sampleName = QStringLiteral("PublicAssetFixture.phlosion.project.json");
        const auto bundledSample = applicationDirectory.absoluteFilePath(sampleName);
        const qt::ProjectBrowserPaths browserPaths{
            stateDirectory,
            projectsDirectory.isEmpty() ? QString{} : QDir(projectsDirectory).absolutePath(),
            QFileInfo(bundledSample).isFile() ? bundledSample : applicationDirectory.absoluteFilePath(QStringLiteral("../") + sampleName)
        };
        application.setStyle(QStringLiteral("Fusion"));
        auto palette = application.palette();
        palette.setColor(QPalette::Window, QColor(QStringLiteral("#22252b")));
        palette.setColor(QPalette::Base, QColor(QStringLiteral("#181b21")));
        palette.setColor(QPalette::WindowText, QColor(QStringLiteral("#ece9e1")));
        palette.setColor(QPalette::Text, QColor(QStringLiteral("#ece9e1")));
        palette.setColor(QPalette::Highlight, QColor(QStringLiteral("#a9693f")));
        palette.setColor(QPalette::HighlightedText, Qt::white);
        application.setPalette(palette);

        const bool interactive = launch.interactive();
        const bool chooseAtStartup = interactive && !parser.isSet(projectOption);
        const bool useProjectSetup = !parser.isSet(rendererOption) && !parser.isSet(sceneOption) &&
            !parser.isSet(previewOption) && !launch.playGamePreview && launch.gameAspect.isEmpty() &&
            !launch.assetPreview && !launch.fixedDelta && !launch.sceneCameraPosition && !launch.sceneCameraTarget &&
            launch.sceneSelection.isEmpty() &&
            !launch.showPerformance && !launch.performanceRequest &&
            launch.sceneOpens.empty() && !launch.rebuildGameplay &&
            launch.standalonePlayId.isEmpty();
        if (!interactive && !parser.isSet(projectOption)) {
            descriptorPath = browserPaths.sampleDescriptor;
        }
        bool returningToBrowser = false;
        for (;;) {
            const bool choosingProject = chooseAtStartup || returningToBrowser;
            if (choosingProject) {
                descriptorPath = qt::chooseProject(nullptr, browserPaths);
                if (descriptorPath.isEmpty()) {
                    return 0;
                }
                if (useProjectSetup || returningToBrowser) {
                    const auto setup = qt::launchProjectSetup(nullptr, descriptorPath, browserPaths);
                    if (setup == qt::ProjectSetupResult::Launched) {
                        return 0;
                    }
                    if (setup == qt::ProjectSetupResult::Failed) {
                        continue;
                    }
                }
            }
            descriptorPath = QDir::cleanPath(QFileInfo(descriptorPath).absoluteFilePath());
            try {
                const auto outcome = returningToBrowser
                    ? runProject(application, descriptorPath, browserPaths, {}, {}, {}, true)
                    : runProject(application, descriptorPath, browserPaths, renderer,
                                 startupScene.toStdString(), launch, showOpenError || choosingProject);
                if (outcome != kReturnToProjectBrowser) {
                    return outcome;
                }
                returningToBrowser = true;
            } catch (const std::exception& error) {
                std::cerr << "[Phlosion Qt Editor] " << error.what() << '\n';
                if (showOpenError || choosingProject) {
                    qt::showProjectOpenError(nullptr, descriptorPath, QString::fromUtf8(error.what()));
                }
                if (!choosingProject) {
                    return 1;
                }
            }
        }
    } catch (const std::exception& error) {
        std::cerr << "[Phlosion Qt Editor] " << error.what() << '\n';
        if (showOpenError) {
            qt::showProjectOpenError(nullptr, descriptorPath, QString::fromUtf8(error.what()));
        }
        return 1;
    }
}
