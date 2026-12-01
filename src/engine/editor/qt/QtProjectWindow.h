#pragma once

#include <QMainWindow>

#include <functional>

class QMenu;

namespace engine::editor::qt {

struct ProjectBrowserPaths {
    QString stateDirectory;
    QString projectsDirectory;
    QString sampleDescriptor;
};

class ProjectWindow final : public QMainWindow {
public:
    ProjectWindow(QString descriptor, QString projectName, ProjectBrowserPaths browserPaths, bool rememberWorkspace);

    void restoreWorkspace();
    void recordProjectOpened();
    void openProjectDialog();
    void reportOpenError(const QString& error);
    void setBeforeClose(std::function<void()> callback);

protected:
    void closeEvent(QCloseEvent* event) override;

private:
    void populateRecentProjects();
    void launchProject(const QString& path);

    QString descriptor_;
    QString projectName_;
    ProjectBrowserPaths browserPaths_;
    QString settingsPath_;
    QString projectKey_;
    QMenu* recentProjects_ = nullptr;
    std::function<void()> beforeClose_;
    bool rememberWorkspace_;
    bool projectOpened_ = false;
};

void showProjectOpenError(QWidget* parent, const QString& path, const QString& error);
QString chooseProject(QWidget* parent, const ProjectBrowserPaths& paths, const QString& currentDescriptor = {});

} // namespace engine::editor::qt
