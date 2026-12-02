#include "QtCookManifest.h"

#include <nlohmann/json.hpp>

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QThread>

#include <cstdint>
#include <filesystem>
#include <map>
#include <utility>

namespace engine::editor::qt {

QString writeCookManifest(const QString& cookedRoot, std::string_view sceneId, const QString& output,
                          std::optional<std::chrono::steady_clock::time_point> deadline) {
    const auto interrupted = [&]() -> QString {
        if (QThread::currentThread()->isInterruptionRequested()) {
            return QStringLiteral("Cook manifest preparation stopped.");
        }
        return deadline && std::chrono::steady_clock::now() >= *deadline
            ? QStringLiteral("Cooked scene capture exceeded its deadline.") : QString{};
    };
    const QDir root(cookedRoot);
    std::error_code error;
    std::filesystem::recursive_directory_iterator file(root.filesystemPath(), error);
    const std::filesystem::recursive_directory_iterator end;
    std::map<std::string, nlohmann::json> records;
    QByteArray buffer(256 * 1024, Qt::Uninitialized);
    for (; !error && file != end; file.increment(error)) {
        if (const auto stop = interrupted(); !stop.isEmpty()) {
            return stop;
        }
        const auto status = file->symlink_status(error);
        if (error) {
            break;
        }
        if (std::filesystem::is_directory(status)) {
            continue;
        }
        const auto path = QFileInfo(file->path()).filePath();
        const auto relative = root.relativeFilePath(path);
        auto record = nlohmann::json{{"path", relative.toStdString()}};
        if (std::filesystem::is_symlink(status)) {
            const auto target = std::filesystem::read_symlink(file->path(), error);
            if (error) {
                break;
            }
            record["kind"] = "symlink";
            record["target"] = QFileInfo(target).filePath().toStdString();
        } else if (std::filesystem::is_regular_file(status)) {
            QFile input(path);
            if (!input.open(QIODevice::ReadOnly)) {
                return QStringLiteral("Could not read cooked file %1. %2").arg(relative, input.errorString());
            }
            QCryptographicHash sha256(QCryptographicHash::Sha256);
            std::uint64_t bytes = 0;
            for (auto length = input.read(buffer.data(), buffer.size()); length != 0;
                length = input.read(buffer.data(), buffer.size())) {
                if (length < 0) {
                    return QStringLiteral("Could not read cooked file %1. %2").arg(relative, input.errorString());
                }
                if (const auto stop = interrupted(); !stop.isEmpty()) {
                    return stop;
                }
                sha256.addData(QByteArrayView(buffer.constData(), length));
                bytes += static_cast<std::uint64_t>(length);
            }
            record["kind"] = "file";
            record["bytes"] = bytes;
            record["sha256"] = sha256.result().toHex().toStdString();
        } else {
            record["kind"] = "other";
        }
        if (!records.emplace(relative.toStdString(), std::move(record)).second) {
            return QStringLiteral("Two cooked files have the same manifest path %1.").arg(relative);
        }
    }
    if (error) {
        return QStringLiteral("Could not inventory the cooked directory. %1").arg(QString::fromStdString(error.message()));
    }
    if (const auto stop = interrupted(); !stop.isEmpty()) {
        return stop;
    }
    auto files = nlohmann::json::array();
    for (auto& entry : records) {
        files.push_back(std::move(entry.second));
    }
    const nlohmann::json manifest{{"schema", "phlosion-cook-manifest-v1"}, {"scene_id", sceneId}, {"files", std::move(files)}};
    const auto payload = QByteArray::fromStdString(manifest.dump(2)) + '\n';
    QSaveFile destination(output);
    if (!destination.open(QIODevice::WriteOnly) || destination.write(payload) != payload.size() || !destination.commit()) {
        return QStringLiteral("Could not write the cook manifest. %1").arg(destination.errorString());
    }
    return {};
}

} // namespace engine::editor::qt
