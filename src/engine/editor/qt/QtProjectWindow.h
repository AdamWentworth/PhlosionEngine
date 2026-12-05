#pragma once

#include "engine/editor/EditorSceneView.h"

#include <QByteArray>
#include <QList>
#include <QMainWindow>
#include <QStringList>

#include <functional>
#include <optional>
#include <vector>

class QAction;
class QDockWidget;
class QKeyEvent;
class QKeySequence;
class QMenu;

namespace engine::editor::qt {

struct PlaceActorHistory;

struct ProjectBrowserPaths {
    QString stateDirectory;
    QString projectsDirectory;
    QString sampleDescriptor;
};

enum class ProjectSetupResult { Unavailable, Launched, Failed };

struct SceneCameraBookmark {
    QString name;
    EditorSceneCameraPose pose;
};

struct SceneSelectionSet {
    QString name;
    QList<QByteArray> objectIds;
};

struct ContentBrowserLayout {
    bool listView = false;
    int tileSize = 136;
    bool mountedFolders = false;
    bool folderTree = true;
    bool details = false;
    bool includeSubfolders = false;
    QString folder{};
};

class ProjectWindow final : public QMainWindow {
public:
    ProjectWindow(QString descriptor, QString projectName, ProjectBrowserPaths browserPaths, bool rememberWorkspace);

    QAction& reloadSceneAction() const { return *reloadScene_; }
    QAction& addResetDockLayoutAction(QMenu& view);
    QAction& addFocusAction(QMenu& menu, const QString& label, const QKeySequence& shortcut,
                            QWidget& target, QDockWidget* dock = nullptr);
    QAction& addCommandPaletteAction(QMenu& view);
    void addContentDrawer(QMenu& view, QDockWidget& dock);
    bool triggerWorkspaceShortcut(const QKeyEvent& event);
    void restoreWorkspace();
    void recordProjectOpened();
    void recordScenePresented(const QString& scene);
    std::optional<EditorSceneCameraPose> sceneCamera(const QString& scene) const;
    void saveSceneCamera(const QString& scene, const EditorSceneCameraPose& pose);
    std::vector<SceneCameraBookmark> sceneCameraBookmarks(const QString& scene) const;
    bool saveSceneCameraBookmark(const QString& scene, const QString& name, const EditorSceneCameraPose& pose);
    bool removeSceneCameraBookmark(const QString& scene, const QString& name);
    std::vector<SceneSelectionSet> sceneSelectionSets(const QString& scene) const;
    bool saveSceneSelectionSet(const QString& scene, const QString& name, QList<QByteArray> objectIds);
    bool removeSceneSelectionSet(const QString& scene, const QString& name);
    PlaceActorHistory placeActorHistory() const;
    void savePlaceActorHistory(const PlaceActorHistory& history);
    QStringList favoriteAssets() const;
    bool setAssetFavorite(const QString& id, bool favorite);
    ContentBrowserLayout contentBrowserLayout() const;
    void saveContentBrowserLayout(const ContentBrowserLayout& layout);
    QString contentBrowserThumbnailCache() const;
    QString lastReviewFolder() const;
    void saveReviewFolder(const QString& folder);
    void openProjectDialog();
    void reportOpenError(const QString& error);
    void setBeforeClose(std::function<void()> callback);
    bool saveRendererPreference(const QString& renderer);
    bool returnsToProjectBrowser() const { return returnToProjectBrowser_; }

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
    QAction* reloadScene_ = nullptr;
    std::vector<QAction*> workspaceShortcuts_;
    std::function<void()> beforeClose_;
    bool rememberWorkspace_;
    bool projectOpened_ = false;
    bool returnToProjectBrowser_ = false;
};

void showProjectOpenError(QWidget* parent, const QString& path, const QString& error, const QString& details = {});
QString savedRendererPreference(const QString& descriptor, const QString& stateDirectory);
QString savedStartupScene(const QString& descriptor, const QString& stateDirectory);
QString chooseProject(QWidget* parent, const ProjectBrowserPaths& paths, const QString& currentDescriptor = {});
ProjectSetupResult launchProjectSetup(QWidget* parent, const QString& descriptor, const ProjectBrowserPaths& paths);

} // namespace engine::editor::qt
