#pragma once

#include <QString>

#include <chrono>
#include <optional>
#include <string_view>

namespace engine::editor::qt {

// Write an inventory of a completed cook without following links in the staging directory.
// An empty result indicates success.
QString writeCookManifest(const QString& cookedRoot, std::string_view sceneId, const QString& output,
                          std::optional<std::chrono::steady_clock::time_point> deadline);

struct CookVerification {
    bool matches = false;
    QString report;
};

CookVerification verifyCookManifest(const QString& cookedRoot);

} // namespace engine::editor::qt
