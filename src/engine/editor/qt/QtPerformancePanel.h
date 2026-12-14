#pragma once

#include "engine/editor/EditorPerformanceRecording.h"

#include <QJsonObject>
#include <QPointer>
#include <QSize>
#include <QWidget>

#include <optional>

class Camera3D;
class QAction;
class QDockWidget;
class QLabel;
class QPushButton;

namespace engine::editor {
class IEditorProjectRuntime;

namespace qt {

struct StartupTimings;
struct SceneOpenTimings;

struct PerformanceRequest {
    int startFrame = 0;
    double duration = 30;
    double warmup = 2;
    QString output;
    bool exitAfterSave = false;
};

struct PerformanceContext {
    QString scene;
    QString preview;
    QString view;
    QString backend;
    QString gpu;
    QSize drawable;
    bool playing = false;
    std::optional<float> fixedDelta;
    int animation = -1;
    int quality = 0;
    int lighting = 0;
    int material = 0;

    bool operator==(const PerformanceContext&) const = default;
};

struct GamePreparationTimings;

class PerformancePanel final : public QWidget {
public:
    PerformancePanel(QString projectId, QString projectDirectory,
                     std::optional<PerformanceRequest> request, QWidget* parent = nullptr);

    bool wantsFrame() const;
    bool wantsRecordingContext(int frame) const;
    void setAssetBrowser(QDockWidget& browser);
    void setStartupTimings(const StartupTimings& timings);
    void setSceneOpenTimings(const SceneOpenTimings& timings);
    void setGamePreparation(QString scene, QString scenario, const GamePreparationTimings& timings);
    void observe(const EditorPerformanceSample& sample, const PerformanceContext* context,
                 const Camera3D& camera, const IEditorProjectRuntime& runtime);
    void cancelRecording(QString reason);
    void resetLive();
    QAction& comparisonAction() const { return *compare_; }
    const QString& automationError() const { return automationError_; }
    bool automationComplete() const { return !request_ || saved_; }
    bool shouldExitAfterRecording() const { return request_ && request_->exitAfterSave && saved_; }

private:
    void showEvent(QShowEvent* event) override;
    void begin(const PerformanceContext& context, const Camera3D& camera, const IEditorProjectRuntime& runtime);
    void finish();
    void refreshRecordingControls();

    QString projectId_;
    QString projectDirectory_;
    std::optional<PerformanceRequest> request_;
    std::optional<PerformanceContext> recordingContext_;
    QJsonObject startingSetup_;
    QJsonObject startupReport_;
    QJsonObject sceneOpenReport_;
    QJsonObject gamePreparationReport_;
    QPointer<QDockWidget> assetBrowser_;
    EditorPerformanceWindow live_;
    EditorPerformanceRecording recording_;
    QString automationError_;
    QString lastRecording_;
    class FrameChart;
    FrameChart* chart_ = nullptr;
    QLabel* pacing_ = nullptr;
    QLabel* statistics_ = nullptr;
    QLabel* startup_ = nullptr;
    QLabel* sceneOpen_ = nullptr;
    QLabel* gamePreparation_ = nullptr;
    QLabel* recordingStatus_ = nullptr;
    QPushButton* record_ = nullptr;
    QAction* compare_ = nullptr;
    bool startRequested_ = false;
    bool saved_ = false;
};

} // namespace qt
} // namespace engine::editor
