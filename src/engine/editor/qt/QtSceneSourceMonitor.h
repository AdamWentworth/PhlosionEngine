#pragma once

#include <QByteArray>
#include <QFileSystemWatcher>
#include <QObject>
#include <QString>
#include <QTimer>

#include <filesystem>
#include <functional>

namespace engine::editor::qt {

struct SceneSourceVersion {
    QString path;
    QByteArray contentHash;
};

SceneSourceVersion snapshotSceneSource(const std::filesystem::path& path);

class SceneSourceMonitor final : public QObject {
public:
    explicit SceneSourceMonitor(std::function<void(bool)> reportChange);
    void sceneLoaded(SceneSourceVersion source);
    void sceneSaved();

private:
    void watchSource();
    void checkSource();
    void setChanged(bool changed);

    SceneSourceVersion loaded_;
    QFileSystemWatcher watcher_;
    QTimer checkTimer_;
    std::function<void(bool)> reportChange_;
    bool changed_ = false;
};

} // namespace engine::editor::qt
