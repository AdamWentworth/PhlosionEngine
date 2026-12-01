#pragma once

#include <QString>

#include <filesystem>
#include <optional>
#include <string>

class QMainWindow;
class QMenu;

namespace engine::editor::qt {

struct CookAndPlayPrograms {
    QString cooker;
    QString runtime;
};

std::optional<CookAndPlayPrograms> readCookAndPlayPrograms(
    const std::string& projectJson, const std::filesystem::path& descriptor);

void addCookAndPlayControls(QMainWindow& window, QMenu& view, const CookAndPlayPrograms& programs,
                            const std::filesystem::path& descriptor, bool useVulkan);

} // namespace engine::editor::qt
