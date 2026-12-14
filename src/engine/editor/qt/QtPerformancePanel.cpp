#include "QtPerformancePanel.h"
#include "QtGamePreview.h"
#include "QtAssetBrowser.h"

#include <QDockWidget>
#include "QtAutomationMetrics.h"
#include "QtPerformanceComparison.h"

#include "engine/editor/EditorBuildProfile.h"
#include "engine/editor/EditorProjectPlugin.h"
#include "engine/render/Camera3D.h"

#include <QAction>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLabel>
#include <QPainter>
#include <QPushButton>
#include <QSaveFile>
#include <QSizePolicy>
#include <QToolButton>
#include <QUuid>
#include <QVBoxLayout>

#include <algorithm>
#include <iostream>
#include <utility>

namespace engine::editor::qt {
namespace {

QString milliseconds(double value) { return QString::number(value, 'f', 2) + QStringLiteral(" ms"); }

QString startupDuration(double value) {
    return value < 1000.0 ? milliseconds(value) : QString::number(value / 1000.0, 'f', 2) + QStringLiteral(" s");
}

QJsonObject shaderPreparationCounts(const render::D3D12ShaderPreparationCounts& counts) {
    return {{QStringLiteral("prepared_hits"), static_cast<qint64>(counts.preparedHits)},
            {QStringLiteral("writable_hits"), static_cast<qint64>(counts.writableHits)},
            {QStringLiteral("source_compile_attempts"), static_cast<qint64>(counts.sourceCompileAttempts)}};
}

QString shaderPreparationSummary(const render::D3D12ShaderPreparationCounts& counts) {
    return QStringLiteral("\nD3D12 shaders: %1 prepared, %2 cached, %3 source compile attempts")
        .arg(counts.preparedHits).arg(counts.writableHits).arg(counts.sourceCompileAttempts);
}

QJsonObject timingSummary(const PerformanceMetric& metric) {
    return {{QStringLiteral("samples"), static_cast<qint64>(metric.samples)},
            {QStringLiteral("mean_ms"), metric.meanMs}, {QStringLiteral("p50_ms"), metric.p50Ms},
            {QStringLiteral("p95_ms"), metric.p95Ms}, {QStringLiteral("p99_ms"), metric.p99Ms},
            {QStringLiteral("max_ms"), metric.maxMs}};
}

} // namespace

class PerformancePanel::FrameChart final : public QWidget {
public:
    explicit FrameChart(QWidget* parent) : QWidget(parent) {
        setAccessibleName(QStringLiteral("Recent frame times"));
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        setFixedHeight(84);
    }

    void setIntervals(std::vector<double> values) {
        values_ = std::move(values);
        update();
    }

private:
    void paintEvent(QPaintEvent*) override {
        QPainter painter(this);
        painter.fillRect(rect(), palette().base());
        const int x = fontMetrics().horizontalAdvance(QStringLiteral("60 fps")) + 14;
        const double step = double(width() - x - 5) / EditorPerformanceWindow::historyLength;
        if (step <= 0) return;
        const auto y = [&](double ms) { return height() - 4 - (height() - 8) * std::min(ms / 50., 1.); };
        const auto ink = palette().color(QPalette::Text);
        for (const int fps : {60, 30}) {
            const auto line = qRound(y(1000. / fps));
            painter.setPen(ink);
            painter.drawText(QRect(0, line - 12, x - 7, 24), Qt::AlignRight | Qt::AlignVCenter,
                             QStringLiteral("%1 fps").arg(fps));
            painter.setPen(QPen(palette().mid(), 1, Qt::DashLine));
            painter.drawLine(x, line, width() - 5, line);
        }
        const bool dark = palette().color(QPalette::Base).lightness() < 128;
        const auto trace = dark ? QColor(84, 205, 201) : QColor(0, 110, 112);
        const auto slow = dark ? QColor(255, 177, 94) : QColor(170, 68, 0);
        painter.setRenderHint(QPainter::Antialiasing);
        QPointF previous;
        for (std::size_t i = 0; i < values_.size(); ++i) {
            const double ms = values_[i];
            const QPointF point(width() - 5 - static_cast<double>(values_.size() - i - 1) * step, y(ms));
            painter.setPen(QPen(trace, 1.6));
            if (i) painter.drawLine(previous, point);
            if (ms > 1000. / 30. || values_.size() == 1) {
                painter.setPen(Qt::NoPen);
                painter.setBrush(ms > 1000. / 30. ? slow : trace);
                painter.drawEllipse(point, 2.5, 2.5);
            }
            previous = point;
        }
    }

    std::vector<double> values_;
};

PerformancePanel::PerformancePanel(QString projectId, QString projectDirectory,
                                   std::optional<PerformanceRequest> request, QWidget* parent)
    : QWidget(parent), projectId_(std::move(projectId)), projectDirectory_(std::move(projectDirectory)),
      request_(std::move(request)) {
    auto* layout = new QVBoxLayout(this);
    statistics_ = new QLabel(this);
    statistics_->setTextFormat(Qt::PlainText);
    statistics_->setWordWrap(true);
    statistics_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    layout->addWidget(statistics_);
    chart_ = new FrameChart(this);
    layout->addWidget(chart_);
    auto* row = new QHBoxLayout;
    pacing_ = new QLabel(this);
    pacing_->setTextFormat(Qt::PlainText);
    pacing_->setWordWrap(true);
    pacing_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    auto* reset = new QToolButton(this);
    reset->setText(QStringLiteral("Reset"));
    reset->setAccessibleName(QStringLiteral("Reset live statistics"));
    reset->setToolTip(QStringLiteral("Clear the graph and live averages. Recording continues."));
    connect(reset, &QToolButton::clicked, this, &PerformancePanel::resetLive);
    row->addWidget(pacing_, 1);
    row->addWidget(reset);
    layout->addLayout(row);
    startup_ = new QLabel(this);
    startup_->setAccessibleName(QStringLiteral("Project startup timings"));
    startup_->setTextFormat(Qt::PlainText);
    startup_->setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard);
    startup_->setWordWrap(true);
    startup_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    startup_->hide();
    layout->addWidget(startup_);
    sceneOpen_ = new QLabel(this);
    sceneOpen_->setAccessibleName(QStringLiteral("Last scene open timings"));
    sceneOpen_->setTextFormat(Qt::PlainText);
    sceneOpen_->setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard);
    sceneOpen_->setWordWrap(true);
    sceneOpen_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    sceneOpen_->hide();
    layout->addWidget(sceneOpen_);
    gamePreparation_ = new QLabel(this);
    gamePreparation_->setAccessibleName(QStringLiteral("Last Game preparation timings"));
    gamePreparation_->setTextFormat(Qt::PlainText);
    gamePreparation_->setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard);
    gamePreparation_->setWordWrap(true);
    gamePreparation_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    gamePreparation_->hide();
    layout->addWidget(gamePreparation_);
    record_ = new QPushButton(QStringLiteral("Record 30 Seconds"), this);
    record_->setMinimumWidth(record_->sizeHint().width());
    record_->setEnabled(!request_);
    layout->addWidget(record_);
    recordingStatus_ = new QLabel(this);
    recordingStatus_->setTextFormat(Qt::PlainText);
    recordingStatus_->setWordWrap(true);
    layout->addWidget(recordingStatus_);
    compare_ = new QAction(QStringLiteral("Compare Performance Recordings…"), this);
    auto* compareButton = new QToolButton(this);
    compareButton->setToolButtonStyle(Qt::ToolButtonTextOnly);
    compareButton->setDefaultAction(compare_);
    layout->addWidget(compareButton, 0, Qt::AlignLeft);
    layout->addStretch();
    resetLive();
    connect(record_, &QPushButton::clicked, this, [this] {
        if (recording_.active() || startRequested_) {
            cancelRecording(QStringLiteral("Recording cancelled."));
        } else {
            startRequested_ = true;
            recordingStatus_->setText(QStringLiteral("Waiting for the next presented frame."));
            refreshRecordingControls();
        }
    });
    connect(compare_, &QAction::triggered, this, [this] {
        const QDir project(projectDirectory_);
        comparePerformanceRecordings(*this, project.exists(QStringLiteral(".phlosion/performance"))
            ? project.filePath(QStringLiteral(".phlosion/performance")) : project.absolutePath(), lastRecording_);
    });
}

void PerformancePanel::setAssetBrowser(QDockWidget& browser) {
    assetBrowser_ = &browser;
}

void PerformancePanel::setStartupTimings(const StartupTimings& timings) {
    const auto view = QString::fromUtf8(timings.firstView.data(), static_cast<qsizetype>(timings.firstView.size()));
    startupReport_ = {
        {QStringLiteral("project_open_ms"), timings.projectOpenMs},
        {QStringLiteral("project_runtime_open_ms"), timings.projectRuntimeOpenMs},
        {QStringLiteral("asset_runtime_open_ms"), timings.assetRuntimeOpenMs ? QJsonValue(*timings.assetRuntimeOpenMs) : QJsonValue()},
        {QStringLiteral("workspace_setup_ms"), timings.workspaceSetupMs},
        {QStringLiteral("renderer_init_ms"), timings.rendererInitMs},
        {QStringLiteral("scene_prewarm_ms"), timings.scenePrewarmMs},
        {QStringLiteral("game_preview_start_ms"), timings.gamePreviewStartMs ? QJsonValue(*timings.gamePreviewStartMs) : QJsonValue()},
        {QStringLiteral("first_present"), QJsonObject{
            {QStringLiteral("elapsed_ms"), timings.firstPresentMs}, {QStringLiteral("view"), view},
            {QStringLiteral("scene"), QString::fromStdString(timings.firstScene)},
            {QStringLiteral("width"), timings.firstViewport.width()}, {QStringLiteral("height"), timings.firstViewport.height()}
        }}
    };
    startup_->setText(QStringLiteral("First %1 frame %2").arg(view, startupDuration(timings.firstPresentMs)));
    auto stages = QStringLiteral("Project open %1\nWorkspace %2\nRenderer initialization %3\nScene prewarm %4")
        .arg(startupDuration(timings.projectOpenMs), startupDuration(timings.workspaceSetupMs),
             startupDuration(timings.rendererInitMs), startupDuration(timings.scenePrewarmMs));
    if (timings.d3d12Shaders) {
        startupReport_.insert(QStringLiteral("d3d12_shaders"), shaderPreparationCounts(*timings.d3d12Shaders));
        stages += shaderPreparationSummary(*timings.d3d12Shaders);
    }
    startup_->setToolTip(stages);
    startup_->setAccessibleDescription(stages);
    startup_->show();
}

void PerformancePanel::setSceneOpenTimings(const SceneOpenTimings& timings) {
    sceneOpenReport_ = {
        {QStringLiteral("scene"), QString::fromStdString(timings.scene)}, {QStringLiteral("reload"), timings.reload},
        {QStringLiteral("open_ms"), timings.openMs}, {QStringLiteral("prewarm_ms"), timings.prewarmMs},
        {QStringLiteral("first_present_ms"), timings.firstPresentMs}
    };
    const auto operation = timings.reload ? QStringLiteral("Reloaded %1 in %2") : QStringLiteral("Opened %1 in %2");
    sceneOpen_->setText(operation.arg(timings.title, startupDuration(timings.firstPresentMs)));
    const auto stages = QStringLiteral("Scene load %1\nScene prewarm %2")
        .arg(startupDuration(timings.openMs), startupDuration(timings.prewarmMs));
    sceneOpen_->setToolTip(stages);
    sceneOpen_->setAccessibleDescription(stages);
    sceneOpen_->show();
}

void PerformancePanel::setGamePreparation(QString scene, QString scenario, const GamePreparationTimings& timings) {
    const auto total = timings.initializeMs.value_or(0.0) + timings.selectMs;
    gamePreparationReport_ = {
        {QStringLiteral("scene"), scene}, {QStringLiteral("scenario"), scenario},
        {QStringLiteral("prepare_ms"), total}, {QStringLiteral("select_ms"), timings.selectMs},
        {QStringLiteral("initialize_ms"), timings.initializeMs ? QJsonValue(*timings.initializeMs) : QJsonValue()}
    };
    gamePreparation_->setText(QStringLiteral("Game prepared in %1").arg(startupDuration(total)));
    const auto initialization = timings.initializeMs
        ? QStringLiteral("Initialize %1").arg(startupDuration(*timings.initializeMs))
        : QStringLiteral("Reused the prepared Game preview");
    auto detail = QStringLiteral("%1 / %2\n%3\nSelect scenario %4")
        .arg(scene, scenario, initialization, startupDuration(timings.selectMs));
    if (timings.d3d12Shaders) {
        gamePreparationReport_.insert(QStringLiteral("d3d12_shaders"), shaderPreparationCounts(*timings.d3d12Shaders));
        detail += shaderPreparationSummary(*timings.d3d12Shaders);
    }
    gamePreparation_->setToolTip(detail);
    gamePreparation_->setAccessibleDescription(detail);
    gamePreparation_->show();
}

bool PerformancePanel::wantsFrame() const {
    return isVisible() || startRequested_ || recording_.active() || (request_ && !saved_ && automationError_.isEmpty());
}

bool PerformancePanel::wantsRecordingContext(int frame) const {
    return startRequested_ || recording_.active() ||
        (request_ && !saved_ && automationError_.isEmpty() && frame >= request_->startFrame);
}

void PerformancePanel::showEvent(QShowEvent* event) {
    resetLive();
    QWidget::showEvent(event);
}

void PerformancePanel::resetLive() {
    chart_->setIntervals({});
    chart_->setToolTip({});
    chart_->setAccessibleDescription({});
    pacing_->setText(QStringLiteral("Waiting for frames…"));
    pacing_->setToolTip({});
    live_ = {};
    statistics_->setText(QStringLiteral("Collecting frame timings…"));
}

void PerformancePanel::cancelRecording(QString reason) {
    if (!recording_.active() && !startRequested_) {
        return;
    }
    recording_.cancel();
    startRequested_ = false;
    recordingContext_.reset();
    startingSetup_ = {};
    if (request_) {
        automationError_ = reason;
    }
    recordingStatus_->setText(reason);
    refreshRecordingControls();
}

void PerformancePanel::observe(const EditorPerformanceSample& sample, const PerformanceContext* context,
                               const Camera3D& camera, const IEditorProjectRuntime& runtime) {
    if (isVisible() && live_.add(sample)) {
        auto frames = live_.recentIntervals();
        const auto tail = summarizePerformance(frames);
        const auto detail = QStringLiteral("Last %1 frame intervals, newest on the right.\n"
            "95% took at most %2. Worst frame %3.\n"
            "Dots mark frames over 33.33 ms. The graph stops at 50 ms.")
            .arg(tail.samples).arg(milliseconds(tail.p95Ms), milliseconds(tail.maxMs));
        chart_->setIntervals(std::move(frames));
        chart_->setAccessibleDescription(detail);
        chart_->setToolTip(detail);
        pacing_->setText(QStringLiteral("p95  %1\nWorst  %2").arg(milliseconds(tail.p95Ms), milliseconds(tail.maxMs)));
        pacing_->setToolTip(detail);
        const auto& live = live_.latest();
        statistics_->setText(QStringLiteral("%1 FPS · %2 per frame\n"
                                            "Viewport CPU %3\nGame update CPU %4\nGPU %5\n"
                                            "Present wait %6\n%7 draws · %8 triangles")
            .arg(QString::number(live.fps, 'f', 1), milliseconds(live.frameMs),
                 milliseconds(live.viewportMs), milliseconds(live.simulationMs),
                 live.gpuValid ? milliseconds(live.gpuMs) : QStringLiteral("n/a"),
                 milliseconds(live.presentMs))
            .arg(live.drawCalls).arg(live.triangles));
    }
    if (!context) {
        return;
    }
    if (!recording_.active()) {
        begin(*context, camera, runtime);
        return;
    }
    if (*context != *recordingContext_) {
        cancelRecording(QStringLiteral("Recording cancelled because the viewport context changed."));
        return;
    }
    if (recording_.add(sample)) {
        finish();
    } else {
        refreshRecordingControls();
    }
}

void PerformancePanel::begin(const PerformanceContext& context, const Camera3D& camera,
                             const IEditorProjectRuntime& runtime) {
    recordingContext_ = context;
    startRequested_ = false;
    const auto position = camera.getPosition();
    const auto target = camera.getTarget();
    QJsonArray layout;
    for (std::size_t index = 0; index < runtime.layoutObjectCount(); ++index) {
        const auto object = runtime.layoutObject(index);
        if (object.stableId) {
            layout.append(QJsonObject{
                {QStringLiteral("id"), QString::fromUtf8(object.stableId)},
                {QStringLiteral("translation"), QJsonArray{object.translation[0], object.translation[1], object.translation[2]}},
                {QStringLiteral("rotation"), QJsonArray{object.rotationDegrees[0], object.rotationDegrees[1], object.rotationDegrees[2]}},
                {QStringLiteral("scale"), QJsonArray{object.scale[0], object.scale[1], object.scale[2]}},
                {QStringLiteral("viewport_visible"), object.viewportVisible}
            });
        }
    }
    startingSetup_ = {
        {QStringLiteral("camera_position"), QJsonArray{position.x, position.y, position.z}},
        {QStringLiteral("camera_target"), QJsonArray{target.x, target.y, target.z}},
        {QStringLiteral("layout_objects"), layout}
    };
    recording_.start(request_ ? request_->duration : 30, request_ ? request_->warmup : 2);
    refreshRecordingControls();
}

void PerformancePanel::finish() {
    const auto& context = *recordingContext_;
    constexpr auto profile = buildProfileName(PHLOSION_EDITOR_BUILD_CONFIGURATION);
    const QJsonObject metadata{
        {QStringLiteral("host"), QStringLiteral("qt")}, {QStringLiteral("project"), projectId_},
        {QStringLiteral("scene"), context.scene}, {QStringLiteral("scenario"), context.preview},
        {QStringLiteral("view"), context.view}, {QStringLiteral("playing"), context.playing},
        {QStringLiteral("backend"), context.backend}, {QStringLiteral("gpu_name"), context.gpu},
        {QStringLiteral("build_configuration"), QStringLiteral(PHLOSION_EDITOR_BUILD_CONFIGURATION)},
        {QStringLiteral("profile"), QString::fromUtf8(profile.data(), static_cast<qsizetype>(profile.size()))},
        {QStringLiteral("viewport_width"), context.drawable.width()}, {QStringLiteral("viewport_height"), context.drawable.height()},
        {QStringLiteral("fixed_delta_seconds"), context.fixedDelta ? QJsonValue(*context.fixedDelta) : QJsonValue(QJsonValue::Null)},
        {QStringLiteral("animation_index"), context.animation}, {QStringLiteral("graphics_quality"), context.quality},
        {QStringLiteral("lighting_profile"), context.lighting}, {QStringLiteral("material_debug_view"), context.material}
    };
    std::vector<double> frames, viewport, simulation, gpu, present;
    QJsonArray records;
    for (const auto& sample : recording_.samples()) {
        frames.push_back(sample.frameMs);
        viewport.push_back(sample.viewportMs);
        simulation.push_back(sample.simulationMs);
        present.push_back(sample.presentMs);
        if (sample.gpuValid) {
            gpu.push_back(sample.gpuMs);
        }
        records.append(QJsonObject{
            {QStringLiteral("frame_ms"), sample.frameMs}, {QStringLiteral("viewport_cpu_ms"), sample.viewportMs},
            {QStringLiteral("simulation_cpu_ms"), sample.simulationMs}, {QStringLiteral("present_wait_ms"), sample.presentMs},
            {QStringLiteral("gpu_ms"), sample.gpuValid ? QJsonValue(sample.gpuMs) : QJsonValue(QJsonValue::Null)},
            {QStringLiteral("draws"), static_cast<qint64>(sample.drawCalls)}, {QStringLiteral("triangles"), static_cast<qint64>(sample.triangles)}
        });
    }
    const auto frame = summarizePerformance(std::move(frames));
    const auto gpuSummary = summarizePerformance(std::move(gpu));
    QJsonObject report{
        {QStringLiteral("schema"), QStringLiteral("phlosion-performance-recording-v1")},
        {QStringLiteral("context"), metadata}, {QStringLiteral("starting_setup"), startingSetup_},
        {QStringLiteral("warmup_seconds"), request_ ? request_->warmup : 2},
        {QStringLiteral("recorded_seconds"), frame.meanMs * static_cast<double>(frame.samples) / 1000.0},
        {QStringLiteral("frame"), timingSummary(frame)}, {QStringLiteral("gpu"), timingSummary(gpuSummary)},
        {QStringLiteral("viewport_cpu"), timingSummary(summarizePerformance(std::move(viewport)))},
        {QStringLiteral("simulation_cpu"), timingSummary(summarizePerformance(std::move(simulation)))},
        {QStringLiteral("present_wait"), timingSummary(summarizePerformance(std::move(present)))},
        {QStringLiteral("frames"), records}
    };
    if (!startupReport_.isEmpty()) {
        const auto catalog = assetBrowser_ ? assetBrowserStartupTimings(*assetBrowser_) : std::nullopt;
        auto startup = startupReport_;
        if (catalog) {
            startup.insert(QStringLiteral("content_catalog"), QJsonObject{
                {QStringLiteral("discovery_ms"), catalog->discoveryMs}, {QStringLiteral("publish_ms"), catalog->publishMs},
                {QStringLiteral("cooked_assets"), static_cast<qint64>(catalog->cookedCount)},
                {QStringLiteral("total_assets"), static_cast<qint64>(catalog->totalCount)},
                {QStringLiteral("background"), catalog->background}
            });
        }
        report.insert(QStringLiteral("startup"), startup);
    }
    if (!sceneOpenReport_.isEmpty()) report.insert(QStringLiteral("last_scene_open"), sceneOpenReport_);
    if (!gamePreparationReport_.isEmpty()) report.insert(QStringLiteral("last_game_preparation"), gamePreparationReport_);
    auto path = request_ ? request_->output : QString{};
    if (path.isEmpty()) {
        path = QDir(projectDirectory_).filePath(QStringLiteral(".phlosion/performance/recording-%1-%2.json")
            .arg(QDateTime::currentMSecsSinceEpoch()).arg(QUuid::createUuid().toString(QUuid::Id128).left(8)));
    }
    QSaveFile file(path);
    const auto bytes = QJsonDocument(report).toJson();
    saved_ = QDir().mkpath(QFileInfo(path).absolutePath()) && file.open(QIODevice::WriteOnly) &&
        file.write(bytes) == bytes.size() && file.commit();
    if (saved_) {
        lastRecording_ = path;
        recordingStatus_->setText(QStringLiteral("Saved %1 frames\nFrame mean %2 · p95 %3 · worst %4\n%5")
            .arg(frame.samples).arg(milliseconds(frame.meanMs), milliseconds(frame.p95Ms), milliseconds(frame.maxMs),
                                   QDir::toNativeSeparators(path)));
        std::clog << "[PerformanceRecording] saved=" << path.toStdString() << " samples=" << frame.samples << '\n';
    } else {
        const auto error = QStringLiteral("Could not write performance report to %1.").arg(QDir::toNativeSeparators(path));
        recordingStatus_->setText(error);
        if (request_) {
            automationError_ = error;
        }
    }
    recording_.cancel();
    recordingContext_.reset();
    startingSetup_ = {};
    refreshRecordingControls();
}

void PerformancePanel::refreshRecordingControls() {
    record_->setText(recording_.active() || startRequested_ ? QStringLiteral("Cancel Recording")
                                                           : QStringLiteral("Record 30 Seconds"));
    compare_->setEnabled(!startRequested_ && !recording_.active());
    if (recording_.active()) {
        recordingStatus_->setText((recording_.warmingUp() ? QStringLiteral("Warming up · %1 s remaining")
                                                          : QStringLiteral("Recording · %1 s remaining"))
            .arg(recording_.remainingSeconds(), 0, 'f', 1));
    }
}

} // namespace engine::editor::qt
