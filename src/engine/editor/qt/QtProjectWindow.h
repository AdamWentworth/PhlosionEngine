#pragma once

#include <QMainWindow>

class QMenu;

namespace engine::editor::qt {

class ProjectWindow final : public QMainWindow {
public:
    ProjectWindow(QString descriptor, QString projectName, QString stateDirectory, bool rememberWorkspace);

    void restoreWorkspace();
    void recordProjectOpened();
    void openProjectDialog();
    void reportOpenError(const QString& error);

protected:
    void closeEvent(QCloseEvent* event) override;

private:
    void populateRecentProjects();
    void launchProject(const QString& path);

    QString descriptor_;
    QString projectName_;
    QString stateDirectory_;
    QString settingsPath_;
    QString projectKey_;
    QMenu* recentProjects_ = nullptr;
    bool rememberWorkspace_;
    bool projectOpened_ = false;
};

void showProjectOpenError(QWidget* parent, const QString& path, const QString& error);
QString chooseProjectFile(QWidget* parent, const QString& directory);

} // namespace engine::editor::qt
