#include "QtSceneSourceMonitor.h"

#include <QCryptographicHash>
#include <QFile>
#include <QFileInfo>

#include <utility>

namespace engine::editor::qt {
namespace {

QByteArray sourceHash(const QString& path) {
    QFile file(path);
    QCryptographicHash hash(QCryptographicHash::Sha256);
    return file.open(QIODevice::ReadOnly) && hash.addData(&file) ? hash.result() : QByteArray{};
}

} // namespace

SceneSourceVersion snapshotSceneSource(const std::filesystem::path& path) {
    if (path.empty()) {
        return {};
    }
    const auto absolute = QFileInfo(path).absoluteFilePath();
    return {absolute, sourceHash(absolute)};
}

SceneSourceMonitor::SceneSourceMonitor(std::function<void(bool)> reportChange) : reportChange_(std::move(reportChange)) {
    checkTimer_.setSingleShot(true);
    checkTimer_.setInterval(100);
    const auto checkLater = [this] { checkTimer_.start(); };
    connect(&watcher_, &QFileSystemWatcher::fileChanged, this, checkLater);
    connect(&watcher_, &QFileSystemWatcher::directoryChanged, this, checkLater);
    connect(&checkTimer_, &QTimer::timeout, this, &SceneSourceMonitor::checkSource);
}

void SceneSourceMonitor::sceneLoaded(SceneSourceVersion source) {
    checkTimer_.stop();
    const auto paths = watcher_.files() + watcher_.directories();
    if (!paths.isEmpty()) {
        watcher_.removePaths(paths);
    }
    loaded_ = std::move(source);
    checkSource();
}

void SceneSourceMonitor::sceneSaved() {
    if (!loaded_.path.isEmpty()) {
        loaded_.contentHash = sourceHash(loaded_.path);
        watchSource();
        setChanged(false);
    }
}

void SceneSourceMonitor::watchSource() {
    if (loaded_.path.isEmpty()) {
        return;
    }
    const QFileInfo source(loaded_.path);
    auto folder = source.absolutePath();
    // A save can replace the original file. Keep the directory watched so the
    // file watch can be installed again. Use an ancestor if the scene's
    // source folder has not been created yet.
    while (!QFileInfo(folder).isDir()) {
        auto parent = QFileInfo(folder).absolutePath();
        if (parent == folder) {
            break;
        }
        folder = std::move(parent);
    }
    if (!watcher_.directories().contains(folder)) {
        const auto oldFolders = watcher_.directories();
        if (!oldFolders.isEmpty()) {
            watcher_.removePaths(oldFolders);
        }
        watcher_.addPath(folder);
    }
    if (!watcher_.files().contains(loaded_.path) && source.isFile()) {
        watcher_.addPath(loaded_.path);
    }
}

void SceneSourceMonitor::checkSource() {
    watchSource();
    setChanged(!loaded_.path.isEmpty() && sourceHash(loaded_.path) != loaded_.contentHash);
}

void SceneSourceMonitor::setChanged(bool changed) {
    if (std::exchange(changed_, changed) != changed) {
        reportChange_(changed);
    }
}

} // namespace engine::editor::qt
