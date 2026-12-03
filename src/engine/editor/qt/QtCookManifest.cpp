#include "QtCookManifest.h"

#include <nlohmann/json.hpp>

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QThread>

#include <cstdint>
#include <algorithm>
#include <filesystem>
#include <map>
#include <utility>

namespace engine::editor::qt {
namespace {

using nlohmann::json;
using CookEntries = std::map<std::string, json>;
constexpr auto manifestSchema = "phlosion-cook-manifest-v1";

bool withinPackage(const std::filesystem::path& root, const std::filesystem::path& path) {
    const auto relative = path.lexically_relative(root);
    return !relative.empty() && !relative.is_absolute() && *relative.begin() != "..";
}

QString collectCookEntries(const QString& cookedRoot, CookEntries& records, bool skipManifest,
                           std::optional<std::chrono::steady_clock::time_point> deadline) {
    const auto interrupted = [&]() -> QString {
        if (QThread::currentThread()->isInterruptionRequested()) {
            return QStringLiteral("Cook manifest preparation stopped.");
        }
        return deadline && std::chrono::steady_clock::now() >= *deadline
            ? QStringLiteral("Cooked scene capture exceeded its deadline.") : QString{};
    };
    const QDir root(cookedRoot);
    const auto rootPath = root.filesystemAbsolutePath();
    std::error_code error;
    const auto resolvedRoot = std::filesystem::canonical(rootPath, error);
    if (error) {
        return QStringLiteral("Could not resolve the cooked directory. %1").arg(QString::fromStdString(error.message()));
    }
    std::filesystem::recursive_directory_iterator file(rootPath, error);
    const std::filesystem::recursive_directory_iterator end;
    QByteArray buffer(256 * 1024, Qt::Uninitialized);
    for (; !error && file != end; file.increment(error)) {
        if (const auto stop = interrupted(); !stop.isEmpty()) {
            return stop;
        }
        const auto status = file->symlink_status(error);
        if (error) {
            break;
        }
        const QFileInfo info(file->path());
        const auto path = info.filePath();
        const auto relative = root.relativeFilePath(path);
#ifdef _WIN32
        if (info.isJunction()) {
            return QStringLiteral("Cooked directory junction %1 cannot be relocated.").arg(relative);
        }
#endif
        if (std::filesystem::is_directory(status)) {
            continue;
        }
        if (skipManifest && relative == QStringLiteral("phlosion-cook.json")) {
            continue;
        }
        auto record = json{{"path", relative.toStdString()}};
        if (std::filesystem::is_symlink(status)) {
            const auto target = std::filesystem::read_symlink(file->path(), error);
            if (error) {
                break;
            }
            if (target.has_root_path()) {
                return QStringLiteral("Cooked link %1 needs a relative target inside the package.").arg(relative);
            }
            if (!withinPackage(rootPath, (file->path().parent_path() / target).lexically_normal())) {
                return QStringLiteral("Cooked link %1 points outside the package.").arg(relative);
            }
            const auto resolved = std::filesystem::canonical(file->path(), error);
            if (error) {
                return QStringLiteral("Could not resolve cooked link %1. %2")
                    .arg(relative, QString::fromStdString(error.message()));
            }
            if (!withinPackage(resolvedRoot, resolved)) {
                return QStringLiteral("Cooked link %1 points outside the package.").arg(relative);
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
            return QStringLiteral("Cooked path %1 is not a regular file or directory.").arg(relative);
        }
        if (!records.emplace(relative.toStdString(), std::move(record)).second) {
            return QStringLiteral("Two cooked files have the same manifest path %1.").arg(relative);
        }
    }
    if (error) {
        return QStringLiteral("Could not inventory the cooked directory. %1").arg(QString::fromStdString(error.message()));
    }
    return interrupted();
}

bool validCookEntry(const json& entry) {
    if (!entry.is_object() || entry.value("path", std::string{}).empty()) {
        return false;
    }
    const auto kind = entry.value("kind", std::string{});
    if (kind == "file") {
        const auto digest = entry.value("sha256", std::string{});
        return entry.size() == 4 && entry.contains("bytes") && entry.at("bytes").is_number_unsigned() &&
            digest.size() == 64 && std::ranges::all_of(digest, [](char value) {
                return (value >= '0' && value <= '9') || (value >= 'a' && value <= 'f');
            });
    }
    if (kind == "symlink") {
        return entry.size() == 3 && entry.contains("target") && entry.at("target").is_string();
    }
    return kind == "other" && entry.size() == 2;
}

} // namespace

QString writeCookManifest(const QString& cookedRoot, std::string_view sceneId, const QString& output,
                          std::optional<std::chrono::steady_clock::time_point> deadline) {
    CookEntries records;
    if (const auto error = collectCookEntries(cookedRoot, records, false, deadline); !error.isEmpty()) {
        return error;
    }
    auto files = json::array();
    for (auto& entry : records) {
        files.push_back(std::move(entry.second));
    }
    const json manifest{{"schema", manifestSchema}, {"scene_id", sceneId}, {"files", std::move(files)}};
    const auto payload = QByteArray::fromStdString(manifest.dump(2)) + '\n';
    QSaveFile destination(output);
    if (!destination.open(QIODevice::WriteOnly) || destination.write(payload) != payload.size() || !destination.commit()) {
        return QStringLiteral("Could not write the cook manifest. %1").arg(destination.errorString());
    }
    return {};
}

CookVerification verifyCookManifest(const QString& cookedRoot) {
    json report{{"schema", "phlosion-cook-verification-v1"}, {"matches", false},
        {"missing", json::array()}, {"changed", json::array()}, {"unexpected", json::array()}};
    const auto fail = [&](std::string_view message) {
        report["error"] = message;
        return CookVerification{false, QString::fromStdString(report.dump())};
    };
    try {
        const QDir root(cookedRoot);
        const QFileInfo receipt(root.filePath(QStringLiteral("phlosion-cook.json")));
        QFile file(receipt.filePath());
        if (!receipt.isFile() || receipt.isSymbolicLink() || !file.open(QIODevice::ReadOnly)) {
            return fail("Could not read phlosion-cook.json in the cooked folder.");
        }
        const auto bytes = file.readAll();
        if (file.error() != QFileDevice::NoError) {
            return fail(file.errorString().toStdString());
        }
        const auto manifest = json::parse(bytes.begin(), bytes.end());
        if (manifest.value("schema", std::string{}) != manifestSchema || manifest.value("scene_id", std::string{}).empty() ||
            !manifest.contains("files") || !manifest.at("files").is_array()) {
            return fail("Use the phlosion-cook-manifest-v1 schema with a scene ID and file inventory.");
        }
        CookEntries expected;
        for (const auto& entry : manifest.at("files")) {
            if (!validCookEntry(entry) || !expected.emplace(entry.at("path").get<std::string>(), entry).second) {
                return fail("The cook manifest contains an invalid record or a repeated path.");
            }
        }
        CookEntries actual;
        if (const auto error = collectCookEntries(root.absolutePath(), actual, true, std::nullopt); !error.isEmpty()) {
            return fail(error.toStdString());
        }
        auto& missing = report["missing"];
        auto& changed = report["changed"];
        auto& unexpected = report["unexpected"];
        for (const auto& [path, entry] : expected) {
            const auto match = actual.find(path);
            if (match == actual.end()) {
                missing.push_back(path);
            } else if (match->second != entry) {
                changed.push_back(path);
            }
        }
        for (const auto& entry : actual) {
            if (!expected.contains(entry.first)) {
                unexpected.push_back(entry.first);
            }
        }
        const bool matches = missing.empty() && changed.empty() && unexpected.empty();
        report["scene_id"] = manifest.at("scene_id");
        report["matches"] = matches;
        return {matches, QString::fromStdString(report.dump())};
    } catch (const std::exception& error) {
        return fail(error.what());
    }
}

} // namespace engine::editor::qt
