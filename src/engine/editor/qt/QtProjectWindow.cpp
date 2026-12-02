#include "QtProjectWindow.h"

#include "engine/editor/ProjectDescriptor.h"

#include <QCloseEvent>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QEventLoop>
#include <QFileDialog>
#include <QFileInfo>
#include <QHeaderView>
#include <QKeySequence>
#include <QLabel>
#include <QMenuBar>
#include <QMessageBox>
#include <QProcess>
#include <QProcessEnvironment>
#include <QProgressDialog>
#include <QPushButton>
#include <QSet>
#include <QSettings>
#include <QTreeWidget>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <utility>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#endif

namespace engine::editor::qt {
namespace {

struct ProjectEntry {
    QString path;
    QString name;
    qint64 lastOpened = 0;
};

QString canonicalProjectPath(const QString& path) {
    const QFileInfo file(path);
    const auto canonical = file.canonicalFilePath();
    return canonical.isEmpty() ? file.absoluteFilePath() : canonical;
}

QString workspaceSettingsPath(const QString& directory) {
    return QDir(directory).filePath(QStringLiteral("workspace.ini"));
}

QString projectKey(const QString& path) {
#ifdef _WIN32
    const auto key = path.toCaseFolded();
#else
    const auto& key = path;
#endif
    const auto hash = QCryptographicHash::hash(key.toUtf8(), QCryptographicHash::Sha256);
    return QStringLiteral("projects/") + QString::fromLatin1(hash.toHex());
}

QString sceneCameraKey(const QString& scene) {
    const auto hash = QCryptographicHash::hash(scene.toUtf8(), QCryptographicHash::Sha256);
    return QStringLiteral("sceneCamera/") + QString::fromLatin1(hash.toHex());
}

std::vector<ProjectEntry> recentProjects(const QString& directory) {
    QSettings settings(workspaceSettingsPath(directory), QSettings::IniFormat);
    settings.beginGroup(QStringLiteral("projects"));
    std::vector<ProjectEntry> recent;
    for (const auto& project : settings.childGroups()) {
        settings.beginGroup(project);
        const auto path = settings.value(QStringLiteral("descriptor")).toString();
        if (QFileInfo(path).isFile()) {
            recent.push_back({canonicalProjectPath(path),
                settings.value(QStringLiteral("name"), QFileInfo(path).fileName()).toString(),
                settings.value(QStringLiteral("lastOpened")).toLongLong()});
        }
        settings.endGroup();
    }
    std::sort(recent.begin(), recent.end(), [](const ProjectEntry& left, const ProjectEntry& right) {
        return left.lastOpened != right.lastOpened ? left.lastOpened > right.lastOpened : left.path < right.path;
    });
    return recent;
}

std::vector<ProjectEntry> availableProjects(const ProjectBrowserPaths& paths, const QString& currentDescriptor) {
    QSet<QString> seen;
    if (!currentDescriptor.isEmpty()) {
        seen.insert(projectKey(canonicalProjectPath(currentDescriptor)));
    }
    std::vector<ProjectEntry> projects;
    for (auto& entry : recentProjects(paths.stateDirectory)) {
        const auto key = projectKey(entry.path);
        if (!seen.contains(key)) {
            seen.insert(key);
            projects.push_back(std::move(entry));
        }
    }
    const auto addDescriptor = [&](const QString& path) {
        if (!QFileInfo(path).isFile()) {
            return;
        }
        const auto canonical = canonicalProjectPath(path);
        const auto key = projectKey(canonical);
        ProjectDescriptor descriptor;
        if (!seen.contains(key) && loadProjectDescriptor(QFileInfo(canonical).filesystemFilePath(), descriptor)) {
            seen.insert(key);
            projects.push_back({canonical, QString::fromStdString(descriptor.displayName)});
        }
    };
    if (!paths.projectsDirectory.isEmpty()) {
        const QDir root(paths.projectsDirectory);
        const auto descriptorName = QStringLiteral("phlosion.project.json");
        addDescriptor(root.filePath(descriptorName));
        for (const auto& child : root.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name | QDir::IgnoreCase)) {
            addDescriptor(QDir(child.absoluteFilePath()).filePath(descriptorName));
        }
    }
    addDescriptor(paths.sampleDescriptor);
    return projects;
}

} // namespace

ProjectWindow::ProjectWindow(QString descriptor, QString projectName, ProjectBrowserPaths browserPaths, bool rememberWorkspace)
    : descriptor_(canonicalProjectPath(descriptor)), projectName_(std::move(projectName)),
      browserPaths_(std::move(browserPaths)), settingsPath_(workspaceSettingsPath(browserPaths_.stateDirectory)),
      projectKey_(projectKey(descriptor_)), rememberWorkspace_(rememberWorkspace) {
    auto* file = menuBar()->addMenu(QStringLiteral("&File"));
    auto* open = file->addAction(QStringLiteral("&Open Project…"));
    open->setShortcuts(QKeySequence::Open);
    connect(open, &QAction::triggered, this, &ProjectWindow::openProjectDialog);
    recentProjects_ = file->addMenu(QStringLiteral("Open &Recent"));
    recentProjects_->setToolTipsVisible(true);
    connect(recentProjects_, &QMenu::aboutToShow, this, &ProjectWindow::populateRecentProjects);
    reloadScene_ = file->addAction(QStringLiteral("&Reload Scene"));
    file->addSeparator();
    auto* closeProject = file->addAction(QStringLiteral("Close &Project"));
    closeProject->setObjectName(QStringLiteral("CloseProjectAction"));
    closeProject->setShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+W")));
    connect(closeProject, &QAction::triggered, this, [this] {
        returnToProjectBrowser_ = true;
        if (!close()) {
            returnToProjectBrowser_ = false;
        }
    });
    auto* close = file->addAction(QStringLiteral("&Close Window"));
    close->setShortcuts(QKeySequence::Close);
    connect(close, &QAction::triggered, this, &QWidget::close);
}

QAction& ProjectWindow::addResetDockLayoutAction(QMenu& view) {
    view.addSeparator();
    auto* reset = view.addAction(QStringLiteral("Reset &Dock Layout"));
    connect(reset, &QAction::triggered, this, [this, initialLayout = saveState(1)] {
        restoreState(initialLayout, 1);
    });
    return *reset;
}

void ProjectWindow::restoreWorkspace() {
    if (!rememberWorkspace_) {
        return;
    }
    QSettings settings(settingsPath_, QSettings::IniFormat);
    settings.beginGroup(projectKey_);
    const auto geometry = settings.value(QStringLiteral("geometry")).toByteArray();
    const auto layout = settings.value(QStringLiteral("layout")).toByteArray();
    if (!geometry.isEmpty()) {
        restoreGeometry(geometry);
    }
    if (!layout.isEmpty()) {
        restoreState(layout, 1);
    }
}

void ProjectWindow::recordProjectOpened() {
    if (!rememberWorkspace_) {
        return;
    }
    projectOpened_ = true;
    QSettings settings(settingsPath_, QSettings::IniFormat);
    settings.beginGroup(projectKey_);
    settings.setValue(QStringLiteral("descriptor"), descriptor_);
    settings.setValue(QStringLiteral("name"), projectName_);
    settings.setValue(QStringLiteral("lastOpened"), QDateTime::currentMSecsSinceEpoch());
    settings.sync();
}

std::optional<EditorSceneCameraPose> ProjectWindow::sceneCamera(const QString& scene) const {
    if (!rememberWorkspace_ || scene.isEmpty()) {
        return std::nullopt;
    }
    QSettings settings(settingsPath_, QSettings::IniFormat);
    settings.beginGroup(projectKey_);
    const auto coordinates = settings.value(sceneCameraKey(scene)).toList();
    if (coordinates.size() != 6) {
        return std::nullopt;
    }
    EditorSceneCameraPose pose;
    for (qsizetype axis = 0; axis < 3; ++axis) {
        bool positionValid = false;
        bool targetValid = false;
        pose.position[axis] = coordinates[axis].toFloat(&positionValid);
        pose.target[axis] = coordinates[axis + 3].toFloat(&targetValid);
        if (!positionValid || !targetValid || !std::isfinite(pose.position[axis]) || !std::isfinite(pose.target[axis])) {
            return std::nullopt;
        }
    }
    return pose;
}

void ProjectWindow::saveSceneCamera(const QString& scene, const EditorSceneCameraPose& pose) {
    if (!projectOpened_ || scene.isEmpty()) {
        return;
    }
    QSettings settings(settingsPath_, QSettings::IniFormat);
    settings.beginGroup(projectKey_);
    settings.setValue(sceneCameraKey(scene), QVariantList{
        pose.position[0], pose.position[1], pose.position[2], pose.target[0], pose.target[1], pose.target[2]
    });
    settings.sync();
}

void ProjectWindow::closeEvent(QCloseEvent* event) {
    QMainWindow::closeEvent(event);
    if (event->isAccepted() && beforeClose_) {
        beforeClose_();
    }
    if (event->isAccepted() && projectOpened_) {
        QSettings settings(settingsPath_, QSettings::IniFormat);
        settings.beginGroup(projectKey_);
        settings.setValue(QStringLiteral("geometry"), saveGeometry());
        settings.setValue(QStringLiteral("layout"), saveState(1));
        settings.sync();
    }
}

void ProjectWindow::setBeforeClose(std::function<void()> callback) {
    beforeClose_ = std::move(callback);
}

bool ProjectWindow::saveRendererPreference(const QString& renderer) {
    if (!rememberWorkspace_) {
        return false;
    }
    QSettings settings(settingsPath_, QSettings::IniFormat);
    settings.beginGroup(projectKey_);
    settings.setValue(QStringLiteral("renderer"), renderer);
    settings.sync();
    return settings.status() == QSettings::NoError;
}

QString savedRendererPreference(const QString& descriptor, const QString& stateDirectory) {
    QSettings settings(workspaceSettingsPath(stateDirectory), QSettings::IniFormat);
    settings.beginGroup(projectKey(canonicalProjectPath(descriptor)));
    return settings.value(QStringLiteral("renderer"), QStringLiteral("auto")).toString();
}

void ProjectWindow::openProjectDialog() {
    const auto path = chooseProject(this, browserPaths_, descriptor_);
    if (!path.isEmpty()) {
        launchProject(path);
    }
}

void ProjectWindow::reportOpenError(const QString& error) {
    showProjectOpenError(this, descriptor_, error);
}

void ProjectWindow::populateRecentProjects() {
    const auto recent = recentProjects(browserPaths_.stateDirectory);

    recentProjects_->clear();
    if (recent.empty()) {
        recentProjects_->addAction(QStringLiteral("No recent projects"))->setEnabled(false);
    }
    for (std::size_t index = 0; index < std::min<std::size_t>(recent.size(), 10); ++index) {
        const auto& project = recent[index];
        auto label = project.name;
        label.replace(QStringLiteral("&"), QStringLiteral("&&"));
        auto* action = recentProjects_->addAction(label);
        action->setToolTip(QDir::toNativeSeparators(project.path));
        connect(action, &QAction::triggered, this, [this, path = project.path] { launchProject(path); });
    }
}

void ProjectWindow::launchProject(const QString& path) {
    const auto descriptor = canonicalProjectPath(path);
    if (projectKey(descriptor) == projectKey_) {
        return;
    }
    if (launchProjectSetup(this, descriptor, browserPaths_) != ProjectSetupResult::Unavailable) {
        return;
    }
    QStringList arguments{QStringLiteral("--project=") + descriptor,
        QStringLiteral("--state-directory=") + browserPaths_.stateDirectory, QStringLiteral("--show-open-error")};
    if (!browserPaths_.projectsDirectory.isEmpty()) {
        arguments.append(QStringLiteral("--projects-directory=") + browserPaths_.projectsDirectory);
    }
    if (!QProcess::startDetached(QCoreApplication::applicationFilePath(), arguments)) {
        showProjectOpenError(this, descriptor, QStringLiteral("The editor process could not be started."));
    }
}

#ifdef _WIN32
ProjectSetupResult launchProjectSetup(QWidget* parent, const QString& descriptor, const ProjectBrowserPaths& paths) {
    const QFileInfo project(descriptor);
    if (!project.isFile() || project.fileName().compare(QStringLiteral("phlosion.project.json"), Qt::CaseInsensitive) != 0) {
        return ProjectSetupResult::Unavailable;
    }
    auto setup = project.dir().filePath(QStringLiteral("tools/Launch-QtEditor.ps1"));
    const bool usesQtSetup = QFileInfo(setup).isFile();
    if (!usesQtSetup) {
        setup = project.dir().filePath(QStringLiteral("tools/Launch-Editor.ps1"));
        if (!QFileInfo(setup).isFile()) {
            setup = project.dir().filePath(QStringLiteral("tools/launch_editor.ps1"));
            if (!QFileInfo(setup).isFile()) {
                return ProjectSetupResult::Unavailable;
            }
        }
    }

    QProgressDialog progress(QStringLiteral("Preparing %1…").arg(project.dir().dirName()), {}, 0, 0, parent);
    progress.setWindowTitle(QStringLiteral("Open Phlosion Project"));
    progress.setWindowModality(Qt::ApplicationModal);
    progress.setWindowFlag(Qt::WindowCloseButtonHint, false);
    progress.setCancelButton(nullptr);
    progress.setMinimumDuration(0);

    QProcess process;
    process.setWorkingDirectory(project.absolutePath());
    process.setProgram(QStringLiteral("powershell.exe"));
    QStringList arguments{QStringLiteral("-NoProfile"), QStringLiteral("-NonInteractive")};
    if (usesQtSetup) {
        arguments.append({
            QStringLiteral("-File"), setup,
            QStringLiteral("-EditorExecutable"), QCoreApplication::applicationFilePath(),
            QStringLiteral("-Configuration"), QStringLiteral(PHLOSION_EDITOR_BUILD_CONFIGURATION),
            QStringLiteral("-StateDirectory"), paths.stateDirectory
        });
        if (!paths.projectsDirectory.isEmpty()) {
            arguments.append({QStringLiteral("-ProjectsDirectory"), paths.projectsDirectory});
        }
    } else {
        auto environment = QProcessEnvironment::systemEnvironment();
        environment.insert(QStringLiteral("PHLOSION_LEGACY_PROJECT_LAUNCHER"), QDir::toNativeSeparators(setup));
        process.setProcessEnvironment(environment);
        arguments.append({QStringLiteral("-Command"), QStringLiteral(
            "$ErrorActionPreference = 'Stop'; "
            "$launcher = Get-Command -Name $env:PHLOSION_LEGACY_PROJECT_LAUNCHER; "
            "$env:PHLOSION_LEGACY_PROJECT_LAUNCHER = $null; "
            "$options = @{}; "
            "if ($launcher.Parameters -and $launcher.Parameters.ContainsKey('Detached')) { $options.Detached = $true }; "
            "& $launcher @options; "
            "if (!$?) { if ($LASTEXITCODE) { exit $LASTEXITCODE }; exit 1 }"
        )});
    }
    process.setArguments(arguments);
    process.setProcessChannelMode(QProcess::MergedChannels);
    process.setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments* args) {
        args->flags |= CREATE_NO_WINDOW;
    });

    QByteArray output;
    QEventLoop wait;
    const auto collect = [&] { output = (output + process.readAll()).right(8000); };
    QObject::connect(&process, &QProcess::readyRead, &wait, collect);
    QObject::connect(&process, &QProcess::finished, &wait, &QEventLoop::quit);
    QObject::connect(&process, &QProcess::errorOccurred, &wait, [&](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) {
            wait.quit();
        }
    });
    process.start();
    if (process.state() != QProcess::NotRunning) {
        progress.show();
        wait.exec();
    }
    progress.close();
    collect();
    if (process.error() == QProcess::FailedToStart) {
        showProjectOpenError(parent, descriptor, process.errorString());
    } else if (process.exitStatus() == QProcess::NormalExit && process.exitCode() == 0) {
        return ProjectSetupResult::Launched;
    } else {
        const auto diagnostic = QString::fromLocal8Bit(output.trimmed());
        showProjectOpenError(parent, descriptor, QStringLiteral("Project setup exited with code %1.")
            .arg(process.exitCode()), diagnostic);
    }
    return ProjectSetupResult::Failed;
}
#else
ProjectSetupResult launchProjectSetup(QWidget*, const QString&, const ProjectBrowserPaths&) {
    return ProjectSetupResult::Unavailable;
}
#endif

void showProjectOpenError(QWidget* parent, const QString& path, const QString& error, const QString& details) {
    QMessageBox message(QMessageBox::Critical, QStringLiteral("Could not open project"), {}, QMessageBox::Ok, parent);
    message.setTextFormat(Qt::PlainText);
    message.setText(QDir::toNativeSeparators(path));
    message.setInformativeText(error);
    if (!details.isEmpty()) {
        message.setDetailedText(details);
    }
    message.exec();
}

QString chooseProject(QWidget* parent, const ProjectBrowserPaths& paths, const QString& currentDescriptor) {
    QDialog dialog(parent);
    dialog.setWindowTitle(QStringLiteral("Open Phlosion Project"));
    dialog.resize(700, 340);
    auto* layout = new QVBoxLayout(&dialog);
    auto* projects = new QTreeWidget(&dialog);
    projects->setAccessibleName(QStringLiteral("Projects"));
    projects->setRootIsDecorated(false);
    projects->setUniformRowHeights(true);
    projects->setHeaderLabels({QStringLiteral("Project"), QStringLiteral("Descriptor")});
    projects->header()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    for (const auto& project : availableProjects(paths, currentDescriptor)) {
        const auto path = QDir::toNativeSeparators(project.path);
        auto* row = new QTreeWidgetItem(projects, {project.name, path});
        row->setData(0, Qt::UserRole, project.path);
        row->setToolTip(1, path);
    }
    layout->addWidget(projects);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Open | QDialogButtonBox::Cancel, &dialog);
    auto* open = buttons->button(QDialogButtonBox::Open);
    auto* browse = buttons->addButton(QStringLiteral("&Browse…"), QDialogButtonBox::ActionRole);
    layout->addWidget(buttons);
    open->setDefault(true);
    open->setEnabled(projects->topLevelItemCount() > 0);
    if (open->isEnabled()) {
        projects->setCurrentItem(projects->topLevelItem(0));
        projects->setFocus();
    } else {
        auto* empty = new QLabel(QStringLiteral("Browse to a phlosion.project.json to open a project."), &dialog);
        layout->insertWidget(0, empty);
        browse->setDefault(true);
        browse->setFocus();
    }
    QObject::connect(projects, &QTreeWidget::itemSelectionChanged, open, [projects, open] {
        open->setEnabled(!projects->selectedItems().isEmpty());
    });
    QString selected;
    const auto openProject = [&](QTreeWidgetItem* item) {
        if (item) {
            selected = item->data(0, Qt::UserRole).toString();
            dialog.accept();
        }
    };
    QObject::connect(projects, &QTreeWidget::itemActivated, &dialog, openProject);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, [&] { openProject(projects->currentItem()); });
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    QObject::connect(browse, &QPushButton::clicked, &dialog, [&] {
        const auto directory = !currentDescriptor.isEmpty() ? QFileInfo(currentDescriptor).absolutePath()
            : QDir(paths.projectsDirectory).exists() && !paths.projectsDirectory.isEmpty() ? paths.projectsDirectory
            : QDir::homePath();
        selected = QFileDialog::getOpenFileName(&dialog, QStringLiteral("Open Phlosion Project"), directory,
            QStringLiteral("Phlosion projects (*.phlosion.project.json phlosion.project.json);;JSON files (*.json)"));
        if (!selected.isEmpty()) {
            dialog.accept();
        }
    });
    return dialog.exec() == QDialog::Accepted ? selected : QString{};
}

} // namespace engine::editor::qt
