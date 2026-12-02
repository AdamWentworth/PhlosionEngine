#include "QtCookAndPlay.h"

#include "engine/editor/ProjectDescriptor.h"

#include <nlohmann/json.hpp>

#include <QAction>
#include <QDockWidget>
#include <QFileInfo>
#include <QMainWindow>
#include <QMenu>
#include <QPlainTextEdit>
#include <QProcess>
#include <QStatusBar>
#include <QTemporaryDir>
#include <QTextCursor>
#include <QTimer>
#include <QToolBar>

#include <memory>
#include <stdexcept>

namespace engine::editor::qt {
namespace {

class CookAndPlay final : public QObject {
public:
    CookAndPlay(QMainWindow& window, QMenu& view, const CookAndPlayPrograms& programs,
                const std::filesystem::path& descriptor, bool useVulkan, std::string_view startupScene)
        : QObject(&window), programs_(programs), descriptor_(QString::fromStdWString(descriptor.wstring())),
          api_(useVulkan ? QStringLiteral("vulkan") : QStringLiteral("d3d12")),
          startupScene_(startupScene), currentScene_(startupScene), status_(window.statusBar()) {
        auto* toolbar = window.addToolBar(QStringLiteral("Play"));
        toolbar->setObjectName(QStringLiteral("CookAndPlayToolbar"));
        toolbar->setMovable(false);
        play_ = toolbar->addAction(QStringLiteral("Cook && Play"));
        toolbar->widgetForAction(play_)->setFocusPolicy(Qt::StrongFocus);
        stop_ = toolbar->addAction(QStringLiteral("Stop"));
        stop_->setEnabled(false);

        outputDock_ = new QDockWidget(QStringLiteral("Play Output"), &window);
        outputDock_->setObjectName(QStringLiteral("PlayOutputDock"));
        output_ = new QPlainTextEdit(outputDock_);
        output_->setReadOnly(true);
        output_->setMaximumBlockCount(300);
        outputDock_->setWidget(output_);
        window.addDockWidget(Qt::BottomDockWidgetArea, outputDock_);
        outputDock_->hide();
        view.addAction(outputDock_->toggleViewAction());

        process_.setProcessChannelMode(QProcess::MergedChannels);
        stopTimer_.setSingleShot(true);
        connect(&stopTimer_, &QTimer::timeout, &process_, &QProcess::kill);
        connect(play_, &QAction::triggered, this, &CookAndPlay::start);
        connect(stop_, &QAction::triggered, this, &CookAndPlay::stop);
        connect(&process_, &QProcess::readyReadStandardOutput, this, &CookAndPlay::readOutput);
        connect(&process_, &QProcess::started, this, [this] {
            if (phase_ == Phase::Stopping) {
                process_.terminate();
            } else if (phase_ == Phase::Playing) {
                status_->showMessage(QStringLiteral("Standalone play is running."));
            }
        });
        connect(&process_, &QProcess::finished, this, &CookAndPlay::finished);
        connect(&process_, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
            if (error == QProcess::FailedToStart) {
                if (phase_ == Phase::Stopping) {
                    complete(QStringLiteral("Play stopped."));
                } else {
                    fail(process_.errorString());
                }
            }
        });
    }

    ~CookAndPlay() override {
        disconnect(&process_, nullptr, this, nullptr);
        if (process_.state() != QProcess::NotRunning) {
            process_.kill();
            process_.waitForFinished(1500);
        }
    }

    void selectScene(std::string_view scene) {
        currentScene_ = scene;
        play_->setEnabled(phase_ == Phase::Idle && canCookCurrentScene());
        play_->setToolTip(canCookCurrentScene() ? QStringLiteral("Cook and play the saved scene")
                                                : QStringLiteral("These play tools support the startup scene only."));
    }

    bool busy() const { return phase_ != Phase::Idle; }

private:
    enum class Phase { Idle, Cooking, Playing, Stopping };

    bool canCookCurrentScene() const {
        return programs_.supportsSceneSelection || currentScene_ == startupScene_;
    }

    void start() {
        if (phase_ != Phase::Idle || !canCookCurrentScene()) {
            return;
        }
        output_->clear();
        for (const auto& program : {programs_.cooker, programs_.runtime}) {
            if (!QFileInfo(program).isFile()) {
                fail(QStringLiteral("Missing play tool %1").arg(program));
                return;
            }
        }
        stage_ = std::make_unique<QTemporaryDir>();
        if (!stage_->isValid()) {
            fail(stage_->errorString());
            return;
        }
        phase_ = Phase::Cooking;
        play_->setEnabled(false);
        stop_->setEnabled(true);
        status_->showMessage(QStringLiteral("Cooking saved scene…"));
        output_->appendPlainText(QStringLiteral("Cooking %1\n").arg(descriptor_));
        process_.setWorkingDirectory(QFileInfo(descriptor_).absolutePath());
        QStringList arguments{descriptor_, stage_->path()};
        sceneArgument_.clear();
        if (programs_.supportsSceneSelection) {
            sceneArgument_ = QStringLiteral("--scene=") + QString::fromStdString(currentScene_);
            arguments.append(sceneArgument_);
        }
        process_.start(programs_.cooker, arguments);
    }

    void stop() {
        if (phase_ == Phase::Idle || phase_ == Phase::Stopping) {
            return;
        }
        phase_ = Phase::Stopping;
        stop_->setEnabled(false);
        status_->showMessage(QStringLiteral("Stopping…"));
        stopTimer_.start(1500);
        process_.terminate();
    }

    void finished(int code, QProcess::ExitStatus exitStatus) {
        readOutput();
        if (phase_ == Phase::Stopping) {
            complete(QStringLiteral("Play stopped."));
        } else if (code != 0 || exitStatus != QProcess::NormalExit) {
            fail(phase_ == Phase::Cooking ? QStringLiteral("Scene cook failed.")
                                         : QStringLiteral("The standalone runtime exited with an error."));
        } else if (phase_ == Phase::Cooking) {
            phase_ = Phase::Playing;
            status_->showMessage(QStringLiteral("Starting standalone playback…"));
            output_->appendPlainText(QStringLiteral("Launching standalone playback on %1\n").arg(api_));
            process_.setWorkingDirectory(stage_->path());
            QStringList arguments{
                QStringLiteral("--cooked-root=") + stage_->path(),
                QStringLiteral("--api=") + api_,
                QStringLiteral("--play")
            };
            if (!sceneArgument_.isEmpty()) {
                arguments.append(sceneArgument_);
            }
            process_.start(programs_.runtime, arguments);
        } else {
            complete(QStringLiteral("Play session ended."));
        }
    }

    void readOutput() {
        const auto bytes = process_.readAllStandardOutput();
        if (!bytes.isEmpty()) {
            output_->moveCursor(QTextCursor::End);
            output_->insertPlainText(QString::fromLocal8Bit(bytes));
            output_->ensureCursorVisible();
        }
    }

    void fail(const QString& message) {
        output_->appendPlainText(message);
        outputDock_->show();
        complete(message);
    }

    void complete(const QString& message) {
        stopTimer_.stop();
        stage_.reset();
        phase_ = Phase::Idle;
        stop_->setEnabled(false);
        play_->setEnabled(canCookCurrentScene());
        status_->showMessage(message, 6000);
    }

    CookAndPlayPrograms programs_;
    QString descriptor_;
    QString api_;
    std::string startupScene_;
    std::string currentScene_;
    QString sceneArgument_;
    QStatusBar* status_;
    QAction* play_ = nullptr;
    QAction* stop_ = nullptr;
    QDockWidget* outputDock_ = nullptr;
    QPlainTextEdit* output_ = nullptr;
    Phase phase_ = Phase::Idle;
    std::unique_ptr<QTemporaryDir> stage_;
    QProcess process_;
    QTimer stopTimer_;
};

} // namespace

std::optional<CookAndPlayPrograms> readCookAndPlayPrograms(
    const std::string& projectJson, const std::filesystem::path& descriptor) {
    const auto document = nlohmann::json::parse(projectJson);
    const auto tools = document.find("cook_and_play");
    if (tools == document.end()) {
        return std::nullopt;
    }
    const auto resolve = [&](const char* field) {
        PlayConfiguration target;
        target.executable = tools->at(field).get<std::string>();
        std::filesystem::path resolved;
        std::string error;
        if (!resolvePlayExecutablePath(descriptor, target, PHLOSION_EDITOR_BUILD_CONFIGURATION, resolved, &error)) {
            throw std::runtime_error("Invalid cook_and_play." + std::string(field) + ". " + error);
        }
        return QString::fromStdWString(resolved.wstring());
    };
    return CookAndPlayPrograms{resolve("cooker"), resolve("runtime"), tools->value("supports_scene_selection", false)};
}

CookAndPlayControls addCookAndPlayControls(
    QMainWindow& window, QMenu& view, const CookAndPlayPrograms& programs,
    const std::filesystem::path& descriptor, bool useVulkan, std::string_view startupScene) {
    auto* controls = new CookAndPlay(window, view, programs, descriptor, useVulkan, startupScene);
    return {
        [controls](std::string_view scene) { controls->selectScene(scene); },
        [controls] { return controls->busy(); }
    };
}

} // namespace engine::editor::qt
