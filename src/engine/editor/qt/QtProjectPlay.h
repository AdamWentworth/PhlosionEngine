#pragma once

#include <QSize>
#include <QString>
#include <QStringList>

#include <chrono>
#include <filesystem>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>

class QMenu;

namespace engine::editor {
struct PlayConfiguration;
}

namespace engine::editor::qt {

class ProjectWindow;

struct CookAndPlayPrograms {
    QString cooker;
    QString runtime;
    bool supportsSceneSelection = false;
    bool supportsCapture = false;

    bool canCookScene(std::string_view scene, std::string_view startupScene) const {
        return supportsSceneSelection || scene == startupScene;
    }
};

std::optional<CookAndPlayPrograms> readCookAndPlayPrograms(
    const std::string& projectJson, const std::filesystem::path& descriptor);

struct ReviewExportProgram {
    QString executable;
    QStringList arguments;
    QString folderName;
    QString entrypoint;
};

std::optional<ReviewExportProgram> readReviewExportProgram(const std::string& projectJson);

using PlayLaunchResult = std::function<void(bool)>;

struct CookedPlayCapture {
    QString output;
    QSize viewport;
    std::optional<std::chrono::steady_clock::time_point> deadline;
    bool manifest = false;
};

struct ProjectPlayControls {
    std::function<void(std::string_view)> selectScene;
    std::function<bool()> busy;
    std::function<bool()> building;
    std::function<void(bool)> setGameplayBuilding;
    std::function<void(const QString&)> setRenderer;
    std::function<void(const QString&, PlayLaunchResult)> launch;
    std::function<void(CookedPlayCapture, PlayLaunchResult)> captureCooked;
    std::function<void(const QString&, PlayLaunchResult)> exportCooked;
    std::function<void(const QString&, PlayLaunchResult)> verifyCooked;
    QMenu* profilesMenu = nullptr;
};

ProjectPlayControls addProjectPlayControls(
    ProjectWindow& window, QMenu& view, const std::optional<CookAndPlayPrograms>& cook,
    const std::optional<ReviewExportProgram>& review,
    std::span<const PlayConfiguration> configurations, const std::filesystem::path& descriptor,
    const QString& renderer, std::string_view startupScene, std::function<void()> standaloneStarted);

} // namespace engine::editor::qt
