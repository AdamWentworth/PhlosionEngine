#pragma once

#include <QString>

#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <string_view>

class QMainWindow;
class QMenu;

namespace engine::editor::qt {

struct CookAndPlayPrograms {
    QString cooker;
    QString runtime;
    bool supportsSceneSelection = false;
};

std::optional<CookAndPlayPrograms> readCookAndPlayPrograms(
    const std::string& projectJson, const std::filesystem::path& descriptor);

struct CookAndPlayControls {
    std::function<void(std::string_view)> selectScene;
    std::function<bool()> busy;
};

CookAndPlayControls addCookAndPlayControls(
    QMainWindow& window, QMenu& view, const CookAndPlayPrograms& programs,
    const std::filesystem::path& descriptor, bool useVulkan, std::string_view startupScene);

} // namespace engine::editor::qt
