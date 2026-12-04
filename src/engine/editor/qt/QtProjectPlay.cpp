#include "QtProjectPlay.h"
#include "QtCookManifest.h"
#include "QtProjectWindow.h"

#include "engine/editor/EditorGameplayReload.h"
#include "engine/editor/ProjectDescriptor.h"

#include <nlohmann/json.hpp>

#include <QAction>
#include <QCoreApplication>
#include <QDesktopServices>
#include <QDir>
#include <QDockWidget>
#include <QElapsedTimer>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMainWindow>
#include <QMenu>
#include <QMenuBar>
#include <QPlainTextEdit>
#include <QProcess>
#include <QProcessEnvironment>
#include <QStatusBar>
#include <QTemporaryDir>
#include <QTextCursor>
#include <QThread>
#include <QTimer>
#include <QToolBar>
#include <QUrl>

#include <algorithm>
#include <iostream>
#include <map>
#include <memory>
#include <stdexcept>
#include <utility>
#include <vector>

namespace engine::editor::qt {
namespace {

class ProjectPlay final : public QObject {
public:
    QMenu* profilesMenu() const { return profilesMenu_; }

    ProjectPlay(ProjectWindow& window, QMenu& view, const std::optional<CookAndPlayPrograms>& cook,
                const std::optional<ReviewExportProgram>& review,
                std::span<const PlayConfiguration> configurations, const std::filesystem::path& descriptor,
                const QString& renderer, std::string_view startupScene, std::function<void()> standaloneStarted)
        : QObject(&window), window_(window), cook_(cook), review_(review), projectRoot_(descriptor.parent_path()),
          descriptor_(QFileInfo(descriptor).filePath()), api_(renderer),
          startupScene_(startupScene), currentScene_(startupScene), status_(window.statusBar()),
          standaloneStarted_(std::move(standaloneStarted)) {
        if (cook_ || std::ranges::any_of(configurations, [](const PlayConfiguration& configuration) {
                return !configuration.buildTarget.empty();
            })) {
            auto* toolbar = window.addToolBar(QStringLiteral("Play"));
            toolbar->setObjectName(QStringLiteral("CookAndPlayToolbar"));
            toolbar->setMovable(false);
            if (cook_) {
                play_ = toolbar->addAction(QStringLiteral("Cook && Play"));
                toolbar->widgetForAction(play_)->setFocusPolicy(Qt::StrongFocus);
                connect(play_, &QAction::triggered, this, [this] { startCook(); });
                exportCook_ = toolbar->addAction(QStringLiteral("Cook to Folder…"));
                connect(exportCook_, &QAction::triggered, this, &ProjectPlay::chooseCookFolder);
                verifyCook_ = toolbar->addAction(QStringLiteral("Verify Cooked Folder…"));
                connect(verifyCook_, &QAction::triggered, this, [this, &window] {
                    const auto folder = QFileDialog::getExistingDirectory(&window, QStringLiteral("Verify Cooked Folder"),
                        QFileInfo(descriptor_).absolutePath());
                    if (!folder.isEmpty()) {
                        verifyCooked(folder, {});
                    }
                });
            }
            stop_ = toolbar->addAction(QStringLiteral("Stop"));
            connect(stop_, &QAction::triggered, this, &ProjectPlay::stop);
        }
        if (!configurations.empty() || review_) {
            addProfiles(window, configurations, descriptor);
        }
        if (review_) {
            lastReviewFolder_ = window_.lastReviewFolder();
            if (!configurations.empty()) {
                profilesMenu_->addSeparator();
            }
            connect(profilesMenu_, &QMenu::aboutToShow, this, &ProjectPlay::updateActions);
            exportReview_ = profilesMenu_->addAction(QStringLiteral("Export Review Build…"));
            connect(exportReview_, &QAction::triggered, this, &ProjectPlay::chooseReviewFolder);
            cancelReview_ = profilesMenu_->addAction(QStringLiteral("Cancel Review Export"));
            connect(cancelReview_, &QAction::triggered, this, &ProjectPlay::stop);
            openReview_ = profilesMenu_->addAction(QStringLiteral("Open Review Folder"));
            connect(openReview_, &QAction::triggered, this, [this] {
                if (!lastReviewAvailable() || !QDesktopServices::openUrl(QUrl::fromLocalFile(lastReviewFolder_))) {
                    updateActions();
                    status_->showMessage(QStringLiteral("Could not open %1.").arg(lastReviewFolder_), 8000);
                }
            });
        }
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
        captureTimer_.setSingleShot(true);
        captureTimer_.setTimerType(Qt::PreciseTimer);
        connect(&captureTimer_, &QTimer::timeout, this, [this] {
            phase_ = Phase::CaptureTimedOut;
            if (process_.state() == QProcess::NotRunning) {
                finishStopping();
            } else {
                process_.kill();
            }
        });
        connect(&process_, &QProcess::readyReadStandardOutput, this, &ProjectPlay::readOutput);
        connect(&process_, &QProcess::started, this, [this] {
            if (phase_ == Phase::CaptureTimedOut) {
                process_.kill();
            } else if (phase_ == Phase::Stopping) {
                process_.terminate();
            } else if (phase_ == Phase::Playing) {
                status_->showMessage(QStringLiteral("Standalone play is running."));
                if (!capture_) {
                    standaloneStarted_();
                }
            }
        });
        connect(&process_, &QProcess::finished, this, &ProjectPlay::finished);
        connect(&process_, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
            if (error == QProcess::FailedToStart) {
                if (stopping()) {
                    finishStopping();
                } else {
                    fail(process_.errorString());
                }
            }
        });
        buildTimer_.setInterval(250);
        connect(&buildTimer_, &QTimer::timeout, this, &ProjectPlay::pollBuild);
        updateActions();
    }

    ~ProjectPlay() override {
        if (inventoryWorker_) {
            disconnect(inventoryWorker_.get(), nullptr, this, nullptr);
            inventoryWorker_->requestInterruption();
            inventoryWorker_->wait();
        }
        disconnect(&process_, nullptr, this, nullptr);
        if (process_.state() != QProcess::NotRunning) {
            process_.kill();
            process_.waitForFinished(1500);
        }
    }

    void selectScene(std::string_view scene) {
        currentScene_ = scene;
        updateActions();
    }

    bool busy() const { return phase_ != Phase::Idle; }
    bool building() const { return phase_ == Phase::Building; }
    void setRenderer(const QString& renderer) { api_ = renderer; }

    void setGameplayBuilding(bool building) {
        if (gameplayBuilding_ != building) {
            gameplayBuilding_ = building;
            updateActions();
        }
    }

    void captureCooked(CookedPlayCapture capture, PlayLaunchResult result) {
        startCook(std::move(capture), std::move(result));
    }

    void exportCooked(const QString& outputDirectory, PlayLaunchResult result) {
        if (outputDirectory.isEmpty()) {
            if (result) result(false);
            return;
        }
        startCook({}, std::move(result), QFileInfo(outputDirectory).absoluteFilePath());
    }

    void verifyCooked(const QString& directory, PlayLaunchResult result) {
        if (busy() || directory.isEmpty()) {
            if (result) result(false);
            return;
        }
        result_ = std::move(result);
        const auto root = QFileInfo(directory).absoluteFilePath();
        output_->setPlainText(QStringLiteral("Verifying %1").arg(QDir::toNativeSeparators(root)));
        if (!result_) {
            outputDock_->show();
        }
        status_->showMessage(QStringLiteral("Checking cooked files…"));
        auto verification = std::make_shared<CookVerification>();
        runInventoryTask(Phase::Verifying, [root, verification] {
            *verification = verifyCookManifest(root);
        }, [this, verification] {
            if (verification->matches) {
                const auto message = QStringLiteral("Cooked files match the manifest.");
                output_->appendPlainText(message);
                complete(message, true);
                return;
            }
            const auto data = QJsonDocument::fromJson(verification->report.toUtf8()).object();
            const auto error = data.value(QStringLiteral("error")).toString();
            if (!error.isEmpty()) {
                fail(error);
                return;
            }
            const auto appendPaths = [&](const QString& key, const QString& label) {
                const auto paths = data.value(key).toArray();
                if (paths.isEmpty()) {
                    return;
                }
                output_->appendPlainText(QStringLiteral("%1 (%2)").arg(label).arg(paths.size()));
                constexpr qsizetype limit = 75;
                for (qsizetype index = 0; index < std::min(paths.size(), limit); ++index) {
                    output_->appendPlainText(QStringLiteral("  %1").arg(paths.at(index).toString()));
                }
                if (paths.size() > limit) {
                    output_->appendPlainText(QStringLiteral("  Run --verify-cook to list every path."));
                }
            };
            appendPaths(QStringLiteral("changed"), QStringLiteral("Changed files"));
            appendPaths(QStringLiteral("missing"), QStringLiteral("Missing files"));
            appendPaths(QStringLiteral("unexpected"), QStringLiteral("Unexpected files"));
            complete(QStringLiteral("Cooked files differ from the manifest."));
        });
    }

    void launch(const QString& id, PlayLaunchResult result) {
        const auto profile = std::ranges::find_if(profiles_, [&](const ResolvedProfile& entry) {
            return QString::fromStdString(entry.config->id) == id;
        });
        if (profile == profiles_.end()) {
            std::cerr << "[Qt Play] Unknown play configuration: " << id.toStdString() << '\n';
            result(false);
            return;
        }
        startProfile(*profile, std::move(result));
    }

private:
    enum class Phase { Idle, Building, Cooking, Exporting, ExportingReview, Verifying, Playing, Stopping, CaptureTimedOut };

    bool stopping() const { return phase_ == Phase::Stopping || phase_ == Phase::CaptureTimedOut; }

    void finishStopping() {
        if (phase_ == Phase::CaptureTimedOut) {
            fail(QStringLiteral("Cooked scene capture exceeded its deadline."));
        } else {
            const auto message = reviewDestination_.isEmpty()
                ? QStringLiteral("Play stopped.") : QStringLiteral("Review export canceled.");
            if (!reviewDestination_.isEmpty()) {
                output_->appendPlainText(message);
            }
            complete(message);
        }
    }

    struct ResolvedProfile {
        const PlayConfiguration* config;
        QString executable;
        QString workingDirectory;
        QAction* action;
    };

    void addProfiles(QMainWindow& window, std::span<const PlayConfiguration> configurations,
                     const std::filesystem::path& descriptor) {
        auto* menu = window.menuBar()->addMenu(QStringLiteral("&Play"));
        profilesMenu_ = menu;
        std::map<std::string, QMenu*> groups;
        for (const auto& config : configurations) {
            std::filesystem::path executable;
            std::filesystem::path workingDirectory;
            std::string error;
            if (!resolvePlayExecutablePath(descriptor, config, PHLOSION_EDITOR_BUILD_CONFIGURATION, executable, &error) ||
                !resolvePlayWorkingDirectory(descriptor, config, PHLOSION_EDITOR_BUILD_CONFIGURATION, workingDirectory, &error)) {
                throw std::runtime_error(error);
            }
            auto* group = menu;
            if (!config.group.empty()) {
                auto [item, inserted] = groups.try_emplace(config.group, nullptr);
                if (inserted) {
                    item->second = menu->addMenu(QString::fromStdString(config.group));
                }
                group = item->second;
            }
            auto* action = group->addAction(QString::fromStdString(config.displayName).replace('&', QStringLiteral("&&")));
            action->setToolTip(QString::fromStdString(config.description));
            const auto index = profiles_.size();
            profiles_.push_back({&config, QFileInfo(executable).filePath(),
                QFileInfo(workingDirectory).filePath(), action});
            connect(action, &QAction::triggered, this, [this, index] { startProfile(profiles_[index], {}); });
        }
    }

    void updateActions() {
        if (play_) {
            play_->setEnabled(!busy() && canCookCurrentScene());
            play_->setToolTip(canCookCurrentScene() ? QStringLiteral("Cook and play the saved scene")
                : QStringLiteral("These play tools support the startup scene only."));
        }
        if (exportCook_) {
            exportCook_->setEnabled(!busy() && canCookCurrentScene());
            exportCook_->setToolTip(canCookCurrentScene() ? QStringLiteral("Cook the saved scene to a new folder")
                : QStringLiteral("These cook tools support the startup scene only."));
        }
        if (verifyCook_) {
            verifyCook_->setEnabled(!busy());
        }
        if (exportReview_) {
            const bool supportedScene = currentScene_ == startupScene_;
            exportReview_->setEnabled(!busy() && !gameplayBuilding_ && supportedScene);
            exportReview_->setToolTip(supportedScene ? QStringLiteral("Export the saved scene to a new playable folder")
                : QStringLiteral("This project exports a review build of its startup scene."));
            cancelReview_->setEnabled(phase_ == Phase::ExportingReview);
            openReview_->setEnabled(lastReviewAvailable());
        }
        if (stop_) {
            stop_->setEnabled(busy() && !stopping());
        }
        for (const auto& profile : profiles_) {
            profile.action->setEnabled(!busy() && !gameplayBuilding_);
        }
    }

    bool canCookCurrentScene() const {
        return cook_ && cook_->canCookScene(currentScene_, startupScene_);
    }

    QString chooseNewFolder(const QString& title, const QString& parent, const QString& name, const QString& accept) {
        QFileDialog dialog(&window_, title, parent);
        dialog.setAcceptMode(QFileDialog::AcceptSave);
        dialog.setFileMode(QFileDialog::AnyFile);
        dialog.setOption(QFileDialog::DontConfirmOverwrite);
        dialog.setLabelText(QFileDialog::FileName, QStringLiteral("Folder name"));
        dialog.setLabelText(QFileDialog::Accept, accept);
        dialog.selectFile(name);
        return dialog.exec() == QDialog::Accepted ? dialog.selectedFiles().constFirst() : QString{};
    }

    void chooseCookFolder() {
        auto name = QString::fromStdString(currentScene_).section(QLatin1Char('/'), -1);
        exportCooked(chooseNewFolder(QStringLiteral("Cook Scene to Folder"), QFileInfo(descriptor_).absolutePath(),
            name + QStringLiteral("-cooked"), QStringLiteral("Cook")), {});
    }

    bool lastReviewAvailable() const {
        return !lastReviewFolder_.isEmpty() && QFileInfo(lastReviewFolder_).isDir() &&
            QFileInfo(QDir(lastReviewFolder_).filePath(review_->entrypoint)).isFile();
    }

    void chooseReviewFolder() {
        const auto parent = lastReviewAvailable() ? QFileInfo(lastReviewFolder_).absolutePath()
            : QFileInfo(descriptor_).absolutePath();
        const QDir directory(parent);
        auto suggested = review_->folderName;
        for (int suffix = 2; QFileInfo::exists(directory.filePath(suggested)); ++suffix) {
            suggested = QStringLiteral("%1 (%2)").arg(review_->folderName).arg(suffix);
        }
        const auto folder = chooseNewFolder(QStringLiteral("Export Review Build"), parent, suggested, QStringLiteral("Export"));
        if (!folder.isEmpty()) {
            startReviewExport(folder);
        }
    }

    void startReviewExport(const QString& folder) {
        if (busy() || gameplayBuilding_ || currentScene_ != startupScene_) {
            return;
        }
        output_->clear();
        const QFileInfo destination(folder);
        if (destination.exists() || destination.isSymbolicLink() || !QFileInfo(destination.absolutePath()).isDir()) {
            fail(QStringLiteral("Review export requires a new folder inside an existing directory."));
            return;
        }
        if (!QFileInfo(review_->executable).isFile()) {
            fail(QStringLiteral("Review exporter is missing. %1").arg(review_->executable));
            return;
        }
        stage_ = std::make_unique<QTemporaryDir>(destination.absolutePath() + QStringLiteral("/.phlosion-review-XXXXXX"));
        if (!stage_->isValid()) {
            fail(QStringLiteral("Could not create a temporary folder for the review export."));
            return;
        }
        reviewDestination_ = destination.absoluteFilePath();
        auto arguments = review_->arguments;
        arguments.append({QStringLiteral("--output"), stage_->filePath(QStringLiteral("review"))});
        phase_ = Phase::ExportingReview;
        updateActions();
        status_->showMessage(QStringLiteral("Exporting review build…"));
        output_->appendPlainText(QStringLiteral("Exporting the saved scene to %1").arg(reviewDestination_));
        outputDock_->show();
        process_.setWorkingDirectory(QFileInfo(descriptor_).absolutePath());
        process_.setProcessEnvironment(QProcessEnvironment::systemEnvironment());
        process_.start(review_->executable, arguments);
    }

    void publishReview() {
        const QFileInfo staged(stage_->filePath(QStringLiteral("review")));
        const QFileInfo entrypoint(QDir(staged.filePath()).filePath(review_->entrypoint));
        if (!staged.isDir() || staged.isSymbolicLink() || !entrypoint.isFile() || entrypoint.isSymbolicLink() || !entrypoint.size()) {
            fail(QStringLiteral("The review exporter did not produce %1.").arg(review_->entrypoint));
            return;
        }
        const QFileInfo destination(reviewDestination_);
        if (destination.exists() || destination.isSymbolicLink() || !QDir().rename(staged.filePath(), reviewDestination_)) {
            fail(QStringLiteral("Could not publish the review build to %1.").arg(reviewDestination_));
            return;
        }
        lastReviewFolder_ = reviewDestination_;
        window_.saveReviewFolder(lastReviewFolder_);
        const auto message = QStringLiteral("Review build ready in %1.").arg(lastReviewFolder_);
        output_->appendPlainText(message);
        std::cout << "[Qt Play] " << message.toStdString() << '\n' << std::flush;
        complete(message, true);
    }

    void startCook(std::optional<CookedPlayCapture> capture = {}, PlayLaunchResult result = {}, QString exportDirectory = {}) {
        if (phase_ != Phase::Idle || !canCookCurrentScene()) {
            if (result) {
                std::cerr << "[Qt Play] The active scene cannot start Cook & Play.\n";
                result(false);
            }
            return;
        }
        result_ = std::move(result);
        capture_ = std::move(capture);
        exportDirectory_ = std::move(exportDirectory);
        output_->clear();
        if (capture_ && (!cook_->supportsCapture ||
            !QFileInfo(QFileInfo(capture_->output).absolutePath()).isDir() ||
            QFileInfo::exists(capture_->output + QStringLiteral(".json")) ||
            QFileInfo::exists(capture_->output + QStringLiteral(".png")) ||
            (capture_->manifest && QFileInfo::exists(capture_->output + QStringLiteral(".cook.json"))))) {
            fail(QStringLiteral("Cooked capture requires supported play tools and a new output prefix in an existing directory."));
            return;
        }
        QStringList programs{cook_->cooker};
        if (exportDirectory_.isEmpty()) {
            programs.append(cook_->runtime);
        }
        for (const auto& program : programs) {
            if (!QFileInfo(program).isFile()) {
                fail(QStringLiteral("Missing play tool %1").arg(program));
                return;
            }
        }
        if (exportDirectory_.isEmpty()) {
            stage_ = std::make_unique<QTemporaryDir>();
        } else {
            const QFileInfo destination(exportDirectory_);
            if (destination.exists() || destination.isSymbolicLink() || !QFileInfo(destination.absolutePath()).isDir()) {
                fail(QStringLiteral("Cook export requires a new folder inside an existing directory."));
                return;
            }
            stage_ = std::make_unique<QTemporaryDir>(destination.absolutePath() + QStringLiteral("/.phlosion-cook-XXXXXX"));
        }
        if (!stage_->isValid()) {
            fail(stage_->errorString());
            return;
        }
        if (capture_) {
            const auto directory = QFileInfo(capture_->output).absolutePath();
            captureStage_ = std::make_unique<QTemporaryDir>(directory + QStringLiteral("/.phlosion-capture-XXXXXX"));
            if (!captureStage_->isValid()) {
                fail(QStringLiteral("Could not stage the standalone capture. %1").arg(captureStage_->errorString()));
                return;
            }
        }
        phase_ = Phase::Cooking;
        cookedScene_ = currentScene_;
        updateActions();
        status_->showMessage(QStringLiteral("Cooking saved scene…"));
        output_->appendPlainText(QStringLiteral("Cooking %1\n").arg(descriptor_));
        process_.setWorkingDirectory(QFileInfo(descriptor_).absolutePath());
        QStringList arguments{descriptor_, stage_->path()};
        sceneArgument_.clear();
        if (cook_->supportsSceneSelection) {
            sceneArgument_ = QStringLiteral("--scene=") + QString::fromStdString(cookedScene_);
            arguments.append(sceneArgument_);
        }
        process_.setProcessEnvironment(QProcessEnvironment::systemEnvironment());
        if (capture_ && capture_->deadline) {
            const auto remaining = std::chrono::ceil<std::chrono::milliseconds>(
                *capture_->deadline - std::chrono::steady_clock::now());
            if (remaining.count() <= 0) {
                phase_ = Phase::CaptureTimedOut;
                finishStopping();
                return;
            }
            captureTimer_.start(remaining);
        }
        cookTimer_.start();
        process_.start(cook_->cooker, arguments);
    }

    void startProfile(const ResolvedProfile& profile, PlayLaunchResult result) {
        if (busy() || gameplayBuilding_) {
            status_->showMessage(QStringLiteral("Wait for the current play or gameplay build."), 6000);
            if (result) {
                result(false);
            }
            return;
        }
        result_ = std::move(result);
        output_->clear();
        if (profile.config->buildTarget.empty()) {
            launchProfile(profile);
            return;
        }
        logPath_ = projectRoot_ / ".phlosion" /
            ("standalone-build-" + std::to_string(QCoreApplication::applicationPid()) + ".log");
        auto build = std::make_unique<GameplayBuildProcess>();
        std::string error;
        if (!build->startCMake(projectRoot_ / profile.config->buildDirectory,
                PHLOSION_EDITOR_BUILD_CONFIGURATION, profile.config->buildTarget, projectRoot_, logPath_, error)) {
            fail(QStringLiteral("Standalone build could not start. %1").arg(QString::fromStdString(error)));
            return;
        }
        build_ = std::move(build);
        buildingProfile_ = &profile;
        phase_ = Phase::Building;
        updateActions();
        status_->showMessage(QStringLiteral("Building standalone game…"));
        if (!result_) {
            outputDock_->show();
        }
        buildTimer_.start();
    }

    void pollBuild() {
        const auto code = build_->poll();
        const auto tail = QString::fromLocal8Bit(readEditorBuildLogTail(logPath_));
        if (output_->toPlainText() != tail) {
            output_->setPlainText(tail);
            output_->moveCursor(QTextCursor::End);
        }
        if (!code) {
            return;
        }
        buildTimer_.stop();
        build_.reset();
        if (*code != 0) {
            fail(QStringLiteral("Standalone build failed with exit code %1. Log: %2")
                .arg(*code).arg(QFileInfo(logPath_).filePath()));
        } else {
            launchProfile(*buildingProfile_);
        }
    }

    void launchProfile(const ResolvedProfile& profile) {
        if (!QFileInfo(profile.executable).isFile()) {
            fail(QStringLiteral("Standalone executable is missing. %1").arg(profile.executable));
            return;
        }
        if (!QFileInfo(profile.workingDirectory).isDir()) {
            fail(QStringLiteral("Standalone working directory is missing. %1").arg(profile.workingDirectory));
            return;
        }
        auto environment = QProcessEnvironment::systemEnvironment();
        for (const auto& variable : profile.config->environment) {
            environment.insert(QString::fromStdString(variable.name),
                variable.value == "{renderer}" ? api_ : QString::fromStdString(variable.value));
        }
        QStringList arguments;
        for (const auto& argument : profile.config->arguments) {
            arguments.append(QString::fromStdString(argument));
        }
        QProcess game;
        game.setProgram(profile.executable);
        game.setWorkingDirectory(profile.workingDirectory);
        game.setArguments(arguments);
        game.setProcessEnvironment(environment);
        if (!game.startDetached()) {
            fail(QStringLiteral("Standalone game could not start. %1").arg(game.errorString()));
            return;
        }
        const auto message = QStringLiteral("Launched standalone: %1").arg(QString::fromStdString(profile.config->displayName));
        std::cout << "[Qt Play] " << message.toStdString() << '\n' << std::flush;
        output_->appendPlainText(message);
        standaloneStarted_();
        complete(message, true);
    }

    void stop() {
        if (phase_ == Phase::Idle || stopping()) {
            return;
        }
        if (building()) {
            buildTimer_.stop();
            build_.reset();
            complete(QStringLiteral("Standalone build stopped."));
            return;
        }
        phase_ = Phase::Stopping;
        captureTimer_.stop();
        updateActions();
        status_->showMessage(QStringLiteral("Stopping…"));
        if (inventoryWorker_) {
            inventoryWorker_->requestInterruption();
            return;
        }
        stopTimer_.start(1500);
        process_.terminate();
    }

    void finished(int code, QProcess::ExitStatus exitStatus) {
        readOutput();
        if (stopping()) {
            finishStopping();
        } else if (capture_ && capture_->deadline && std::chrono::steady_clock::now() >= *capture_->deadline) {
            phase_ = Phase::CaptureTimedOut;
            finishStopping();
        } else if (code != 0 || exitStatus != QProcess::NormalExit) {
            if (phase_ == Phase::ExportingReview) {
                fail(QStringLiteral("Review export failed. See Play Output for details."));
            } else {
                fail(phase_ == Phase::Cooking ? QStringLiteral("Scene cook failed.")
                                             : QStringLiteral("The standalone runtime exited with an error."));
            }
        } else if (phase_ == Phase::ExportingReview) {
            publishReview();
        } else if (phase_ == Phase::Cooking) {
            if (!exportDirectory_.isEmpty()) {
                cookFinishedNs_ = cookTimer_.nsecsElapsed();
                prepareExportManifest();
                return;
            }
            if (capture_ && capture_->manifest) {
                const auto error = writeCookManifest(stage_->path(), cookedScene_,
                    captureStage_->filePath(QStringLiteral("frame.cook.json")), capture_->deadline);
                if (!error.isEmpty()) {
                    fail(error);
                    return;
                }
            }
            phase_ = Phase::Playing;
            status_->showMessage(QStringLiteral("Starting standalone playback…"));
            output_->appendPlainText(QStringLiteral("Launching standalone playback on %1\n").arg(api_));
            process_.setWorkingDirectory(stage_->path());
            QStringList arguments{
                QStringLiteral("--cooked-root=") + stage_->path(),
                QStringLiteral("--api=") + api_
            };
            if (capture_) {
                auto environment = process_.processEnvironment();
                environment.insert(QStringLiteral("PHLOSION_BACKEND_SCREENSHOT_PATH"), captureStage_->filePath(QStringLiteral("frame.png")));
                environment.insert(QStringLiteral("PHLOSION_BACKEND_SCREENSHOT_FRAME"), QStringLiteral("2"));
                environment.insert(QStringLiteral("PHLOSION_BACKEND_SCREENSHOT_DEFER"), QStringLiteral("0"));
                process_.setProcessEnvironment(environment);
                arguments.append({
                    QStringLiteral("--handshake=") + captureStage_->filePath(QStringLiteral("frame.json")),
                    QStringLiteral("--width=") + QString::number(capture_->viewport.width()),
                    QStringLiteral("--height=") + QString::number(capture_->viewport.height()),
                    QStringLiteral("--screenshot-frame=2")
                });
            } else {
                arguments.append(QStringLiteral("--play"));
            }
            if (!sceneArgument_.isEmpty()) {
                arguments.append(sceneArgument_);
            }
            process_.start(cook_->runtime, arguments);
        } else if (capture_) {
            if (const auto error = publishCapture(); !error.isEmpty()) {
                fail(error);
            } else {
                std::cout << "[Qt Play] Captured cooked scene at " << capture_->output.toStdString() << '\n';
                complete(QStringLiteral("Cooked scene captured."), true);
            }
        } else {
            complete(QStringLiteral("Play session ended."));
        }
    }

    void prepareExportManifest() {
        const auto manifest = stage_->filePath(QStringLiteral("phlosion-cook.json"));
        if (QFileInfo(manifest).exists() || QFileInfo(manifest).isSymbolicLink()) {
            fail(QStringLiteral("The cooker already created phlosion-cook.json. The export did not replace it."));
            return;
        }
        status_->showMessage(QStringLiteral("Preparing cook manifest…"));
        auto error = std::make_shared<QString>();
        inventoryStartedNs_ = cookTimer_.nsecsElapsed();
        runInventoryTask(Phase::Exporting, [root = stage_->path(), scene = cookedScene_, manifest, error] {
            try {
                *error = writeCookManifest(root, scene, manifest, std::nullopt);
            } catch (const std::exception& failure) {
                *error = QString::fromUtf8(failure.what());
            }
        }, [this, error] {
            if (!error->isEmpty()) {
                fail(*error);
            } else {
                publishExport();
            }
        });
    }

    void runInventoryTask(Phase phase, std::function<void()> work, std::function<void()> finished) {
        phase_ = phase;
        updateActions();
        inventoryWorker_.reset(QThread::create(std::move(work)));
        connect(inventoryWorker_.get(), &QThread::finished, this, [this, finished = std::move(finished)] {
            inventoryWorker_->wait();
            inventoryWorker_.reset();
            if (stopping()) {
                finishStopping();
            } else {
                finished();
            }
        }, Qt::QueuedConnection);
        inventoryWorker_->start();
    }

    void publishExport() {
        const auto publishStarted = cookTimer_.nsecsElapsed();
        const QFileInfo destination(exportDirectory_);
        if (destination.exists() || destination.isSymbolicLink() || !QDir().rename(stage_->path(), exportDirectory_)) {
            fail(QStringLiteral("Could not publish the cooked scene to %1.").arg(exportDirectory_));
            return;
        }
        stage_->setAutoRemove(false);
        const auto publishedAt = cookTimer_.nsecsElapsed();
        const auto toMilliseconds = [](qint64 nanoseconds) { return static_cast<double>(nanoseconds) / 1'000'000.0; };
        const auto cookMs = toMilliseconds(cookFinishedNs_);
        const auto inventoryMs = toMilliseconds(publishStarted - inventoryStartedNs_);
        const auto publishMs = toMilliseconds(publishedAt - publishStarted);
        const auto totalMs = toMilliseconds(publishedAt);
        const auto timings = QJsonDocument(QJsonObject{
            {QStringLiteral("scene"), QString::fromStdString(cookedScene_)},
            {QStringLiteral("cook_ms"), cookMs}, {QStringLiteral("inventory_ms"), inventoryMs},
            {QStringLiteral("publish_ms"), publishMs}, {QStringLiteral("total_ms"), totalMs}
        }).toJson(QJsonDocument::Compact);
        const auto message = QStringLiteral("Cooked scene exported to %1.").arg(exportDirectory_);
        output_->appendPlainText(message);
        output_->appendPlainText(QStringLiteral("Cook %1 ms, inventory %2 ms, publish %3 ms. Total %4 ms.")
            .arg(cookMs, 0, 'f', 1).arg(inventoryMs, 0, 'f', 1).arg(publishMs, 0, 'f', 1).arg(totalMs, 0, 'f', 1));
        std::cout << "[Qt Play] " << message.toStdString() << '\n';
        std::cout << "[Qt Play] Cook export timing " << timings.constData() << '\n';
        complete(message, true);
    }

    QString publishCapture() const {
        QStringList suffixes{QStringLiteral(".png")};
        if (capture_->manifest) {
            suffixes.append(QStringLiteral(".cook.json"));
        }
        suffixes.append(QStringLiteral(".json"));
        for (const auto& suffix : suffixes) {
            const QFileInfo file(captureStage_->filePath(QStringLiteral("frame") + suffix));
            if (!file.isFile() || file.size() == 0) {
                return QStringLiteral("The standalone capture is missing its %1 file.").arg(suffix);
            }
        }
        QStringList published;
        for (const auto& suffix : suffixes) {
            QFile source(captureStage_->filePath(QStringLiteral("frame") + suffix));
            const auto destination = capture_->output + suffix;
            if (!source.rename(destination)) {
                auto error = QStringLiteral("Could not publish the standalone %1 file. %2").arg(suffix, source.errorString());
                for (const auto& file : published) {
                    if (!QFile::remove(file)) {
                        error += QStringLiteral(" Could not remove the published file %1.").arg(file);
                    }
                }
                return error;
            }
            published.append(destination);
        }
        return {};
    }

    void readOutput() {
        const auto bytes = process_.readAllStandardOutput();
        if (!bytes.isEmpty()) {
            if (capture_) {
                std::cout.write(bytes.constData(), bytes.size());
            }
            output_->moveCursor(QTextCursor::End);
            output_->insertPlainText(QString::fromLocal8Bit(bytes));
            output_->ensureCursorVisible();
        }
    }

    void fail(const QString& message) {
        output_->appendPlainText(message);
        std::cerr << "[Qt Play] " << message.toStdString() << '\n';
        if (!result_) {
            outputDock_->show();
        }
        complete(message);
    }

    void complete(const QString& message, bool launched = false) {
        stopTimer_.stop();
        captureTimer_.stop();
        stage_.reset();
        captureStage_.reset();
        capture_.reset();
        exportDirectory_.clear();
        reviewDestination_.clear();
        cookedScene_.clear();
        phase_ = Phase::Idle;
        buildingProfile_ = nullptr;
        updateActions();
        status_->showMessage(message, 6000);
        if (auto result = std::exchange(result_, {})) {
            result(launched);
        }
    }

    ProjectWindow& window_;
    std::optional<CookAndPlayPrograms> cook_;
    std::optional<ReviewExportProgram> review_;
    std::filesystem::path projectRoot_;
    QString descriptor_;
    QString api_;
    std::string startupScene_;
    std::string currentScene_;
    std::string cookedScene_;
    QString sceneArgument_;
    QStatusBar* status_;
    std::function<void()> standaloneStarted_;
    std::vector<ResolvedProfile> profiles_;
    QMenu* profilesMenu_ = nullptr;
    QAction* play_ = nullptr;
    QAction* exportCook_ = nullptr;
    QAction* verifyCook_ = nullptr;
    QAction* exportReview_ = nullptr;
    QAction* cancelReview_ = nullptr;
    QAction* openReview_ = nullptr;
    QAction* stop_ = nullptr;
    QDockWidget* outputDock_ = nullptr;
    QPlainTextEdit* output_ = nullptr;
    Phase phase_ = Phase::Idle;
    bool gameplayBuilding_ = false;
    PlayLaunchResult result_;
    std::optional<CookedPlayCapture> capture_;
    QString exportDirectory_;
    QString reviewDestination_;
    QString lastReviewFolder_;
    const ResolvedProfile* buildingProfile_ = nullptr;
    std::unique_ptr<GameplayBuildProcess> build_;
    std::filesystem::path logPath_;
    QTimer buildTimer_;
    std::unique_ptr<QTemporaryDir> stage_;
    std::unique_ptr<QTemporaryDir> captureStage_;
    std::unique_ptr<QThread> inventoryWorker_;
    QProcess process_;
    QElapsedTimer cookTimer_;
    qint64 cookFinishedNs_ = 0;
    qint64 inventoryStartedNs_ = 0;
    QTimer stopTimer_;
    QTimer captureTimer_;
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
        return QFileInfo(resolved).filePath();
    };
    return CookAndPlayPrograms{resolve("cooker"), resolve("runtime"),
        tools->value("supports_scene_selection", false), tools->value("supports_capture", false)};
}

std::optional<ReviewExportProgram> readReviewExportProgram(const std::string& projectJson) {
    const auto document = nlohmann::json::parse(projectJson);
    const auto definition = document.find("review_export");
    if (definition == document.end()) {
        return std::nullopt;
    }
    const auto variable = definition->at("program_environment").get<std::string>();
    const auto folder = QString::fromStdString(definition->at("folder_name").get<std::string>());
    const auto entrypoint = QString::fromStdString(definition->at("entrypoint").get<std::string>());
    const auto linuxEntrypoint = QString::fromStdString(definition->value("linux_entrypoint", std::string{}));
    const auto validName = [](const QString& name) {
        return !name.isEmpty() && name == name.trimmed() && !name.endsWith(QLatin1Char('.')) &&
            std::ranges::none_of(name, [](QChar value) {
                return value.unicode() < 32 || QStringLiteral("/\\:<>\"|?*").contains(value);
            });
    };
    if (variable.empty() ||
        variable.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_") != std::string::npos ||
        !validName(folder) || !validName(entrypoint) || (!linuxEntrypoint.isEmpty() && !validName(linuxEntrypoint))) {
        throw std::runtime_error("Review export requires a program environment variable and portable folder and entrypoint names.");
    }
    QStringList arguments;
    for (const auto& argument : definition->at("arguments").get<std::vector<std::string>>()) {
        arguments.append(QString::fromStdString(argument));
    }
    const auto executable = qEnvironmentVariable(variable.c_str());
    if (executable.isEmpty()) {
        return std::nullopt;
    }
    if (!QFileInfo(executable).isAbsolute()) {
        throw std::runtime_error("The prepared review exporter must use an absolute program path.");
    }
#ifdef __linux__
    if (!linuxEntrypoint.isEmpty()) {
        return ReviewExportProgram{executable, std::move(arguments), folder, linuxEntrypoint};
    }
#endif
    return ReviewExportProgram{executable, std::move(arguments), folder, entrypoint};
}

ProjectPlayControls addProjectPlayControls(
    ProjectWindow& window, QMenu& view, const std::optional<CookAndPlayPrograms>& cook,
    const std::optional<ReviewExportProgram>& review,
    std::span<const PlayConfiguration> configurations, const std::filesystem::path& descriptor,
    const QString& renderer, std::string_view startupScene, std::function<void()> standaloneStarted) {
    if (!cook && !review && configurations.empty()) {
        return {};
    }
    auto* controls = new ProjectPlay(window, view, cook, review, configurations, descriptor, renderer, startupScene,
                                    std::move(standaloneStarted));
    return {
        [controls](std::string_view scene) { controls->selectScene(scene); },
        [controls] { return controls->busy(); },
        [controls] { return controls->building(); },
        [controls](bool building) { controls->setGameplayBuilding(building); },
        [controls](const QString& renderer) { controls->setRenderer(renderer); },
        [controls](const QString& id, PlayLaunchResult result) { controls->launch(id, std::move(result)); },
        [controls](CookedPlayCapture capture, PlayLaunchResult result) { controls->captureCooked(std::move(capture), std::move(result)); },
        [controls](const QString& output, PlayLaunchResult result) { controls->exportCooked(output, std::move(result)); },
        [controls](const QString& directory, PlayLaunchResult result) { controls->verifyCooked(directory, std::move(result)); },
        controls->profilesMenu()
    };
}

} // namespace engine::editor::qt
