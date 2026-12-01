#include "QtProjectWindow.h"

#include <QCloseEvent>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QKeySequence>
#include <QMenuBar>
#include <QMessageBox>
#include <QProcess>
#include <QSettings>

#include <algorithm>
#include <utility>
#include <vector>

namespace engine::editor::qt {
namespace {

QString canonicalProjectPath(const QString& path) {
    const QFileInfo file(path);
    const auto canonical = file.canonicalFilePath();
    return canonical.isEmpty() ? file.absoluteFilePath() : canonical;
}

QString projectKey(const QString& path) {
    const auto hash = QCryptographicHash::hash(path.toCaseFolded().toUtf8(), QCryptographicHash::Sha256);
    return QStringLiteral("projects/") + QString::fromLatin1(hash.toHex());
}

} // namespace

ProjectWindow::ProjectWindow(QString descriptor, QString projectName, QString stateDirectory, bool rememberWorkspace)
    : descriptor_(canonicalProjectPath(descriptor)), projectName_(std::move(projectName)),
      stateDirectory_(std::move(stateDirectory)), settingsPath_(QDir(stateDirectory_).filePath(QStringLiteral("workspace.ini"))),
      projectKey_(projectKey(descriptor_)), rememberWorkspace_(rememberWorkspace) {
    auto* file = menuBar()->addMenu(QStringLiteral("&File"));
    auto* open = file->addAction(QStringLiteral("&Open Project…"));
    open->setShortcuts(QKeySequence::Open);
    connect(open, &QAction::triggered, this, &ProjectWindow::openProjectDialog);
    recentProjects_ = file->addMenu(QStringLiteral("Open &Recent"));
    recentProjects_->setToolTipsVisible(true);
    connect(recentProjects_, &QMenu::aboutToShow, this, &ProjectWindow::populateRecentProjects);
    file->addSeparator();
    auto* close = file->addAction(QStringLiteral("&Close Window"));
    close->setShortcuts(QKeySequence::Close);
    connect(close, &QAction::triggered, this, &QWidget::close);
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

void ProjectWindow::openProjectDialog() {
    const auto path = chooseProjectFile(this, QFileInfo(descriptor_).absolutePath());
    if (!path.isEmpty()) {
        launchProject(path);
    }
}

void ProjectWindow::reportOpenError(const QString& error) {
    showProjectOpenError(this, descriptor_, error);
}

void ProjectWindow::populateRecentProjects() {
    struct RecentProject {
        QString path;
        QString name;
        qint64 lastOpened;
    };
    QSettings settings(settingsPath_, QSettings::IniFormat);
    settings.beginGroup(QStringLiteral("projects"));
    std::vector<RecentProject> recent;
    for (const auto& project : settings.childGroups()) {
        settings.beginGroup(project);
        const auto path = settings.value(QStringLiteral("descriptor")).toString();
        if (QFileInfo(path).isFile()) {
            recent.push_back({path, settings.value(QStringLiteral("name"), QFileInfo(path).fileName()).toString(),
                              settings.value(QStringLiteral("lastOpened")).toLongLong()});
        }
        settings.endGroup();
    }
    std::sort(recent.begin(), recent.end(), [](const RecentProject& left, const RecentProject& right) {
        return left.lastOpened != right.lastOpened ? left.lastOpened > right.lastOpened : left.path < right.path;
    });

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
    const QStringList arguments{QStringLiteral("--project=") + descriptor,
        QStringLiteral("--state-directory=") + stateDirectory_, QStringLiteral("--show-open-error")};
    if (!QProcess::startDetached(QCoreApplication::applicationFilePath(), arguments)) {
        showProjectOpenError(this, descriptor, QStringLiteral("The editor process could not be started."));
    }
}

void showProjectOpenError(QWidget* parent, const QString& path, const QString& error) {
    QMessageBox message(QMessageBox::Critical, QStringLiteral("Could not open project"), {}, QMessageBox::Ok, parent);
    message.setTextFormat(Qt::PlainText);
    message.setText(QDir::toNativeSeparators(path));
    message.setInformativeText(error);
    message.exec();
}

QString chooseProjectFile(QWidget* parent, const QString& directory) {
    return QFileDialog::getOpenFileName(parent, QStringLiteral("Open Phlosion Project"), directory,
        QStringLiteral("Phlosion projects (*.phlosion.project.json phlosion.project.json);;JSON files (*.json)"));
}

} // namespace engine::editor::qt
