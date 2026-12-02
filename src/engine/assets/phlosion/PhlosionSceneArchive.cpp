#include "engine/assets/phlosion/PhlosionSceneArchive.h"

#include "engine/assets/phlosion/PhlosionResourceContainer.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <set>
#include <string_view>
#include <utility>

namespace engine::assets::phlosion {
namespace {

constexpr std::uint32_t kSchemaVersion = 1u;
constexpr std::size_t kMaxArchiveFiles = 1'000'000u;

bool fail(std::string* outError, std::string message) {
    if (outError) {
        *outError = std::move(message);
    }
    return false;
}

bool normalizedVirtualPath(
    std::string_view input,
    std::string& out) {
    out.assign(input);
    std::replace(out.begin(), out.end(), '\\', '/');
    while (out.starts_with("./")) {
        out.erase(0u, 2u);
    }
    if (out.empty() ||
        out.front() == '/' ||
        out.find(':') != std::string::npos) {
        return false;
    }
    std::size_t begin = 0u;
    while (begin <= out.size()) {
        const std::size_t end = out.find('/', begin);
        const std::string_view part(
            out.data() + begin,
            (end == std::string::npos ? out.size() : end) - begin);
        if (part.empty() || part == "." || part == "..") {
            return false;
        }
        if (end == std::string::npos) break;
        begin = end + 1u;
    }
    return true;
}

using ArchiveFiles = std::map<std::string, std::vector<std::uint8_t>>;

bool decodeArchive(
    const std::vector<std::uint8_t>& bytes,
    CookedArchiveKind kind,
    CookedArchiveInfo& out,
    ArchiveFiles* retainedFiles,
    std::string* outError) {
    phrc::Document archive;
    if (!phrc::decode(bytes, archive, outError)) {
        return false;
    }
    const bool prefab = kind == CookedArchiveKind::Prefab;
    const std::string type = prefab ? "PHLO" : "PHSC";
    if (archive.magic != phrc::magic(type) || archive.schemaVersion != kSchemaVersion) {
        return fail(outError, type + " type or schema is unsupported.");
    }
    try {
        const auto manifest = nlohmann::json::parse(archive.manifestJson);
        if (manifest.at("schema_version").get<std::uint32_t>() != kSchemaVersion ||
            manifest.at("root_type") != (prefab ? "Prefab" : "Scene")) {
            return fail(outError, type + " manifest contract is unsupported.");
        }
        const auto& records = manifest.at("files");
        if (!records.is_array() || records.size() > kMaxArchiveFiles ||
            (records.empty() && (!prefab || archive.dependencies.empty()))) {
            return fail(outError, type + " manifest file count is invalid.");
        }

        CookedArchiveInfo candidate;
        candidate.id = manifest.at(prefab ? "prefab_id" : "scene_id").get<std::string>();
        candidate.schemaVersion = archive.schemaVersion;
        candidate.contentHash = archive.contentHash;
        if (candidate.id.empty()) {
            return fail(outError, type + " archive ID is empty.");
        }
        if (prefab) {
            candidate.prefabKind = manifest.at("prefab_kind").get<std::string>();
            const auto& metadata = manifest.at("metadata");
            if (candidate.prefabKind.empty() || !metadata.is_object()) {
                return fail(outError, "PHLO prefab kind or metadata is invalid.");
            }
            candidate.metadataJson = metadata.dump();
        }

        ArchiveFiles loaded;
        std::set<std::string> inspectedPaths;
        if (!retainedFiles) {
            candidate.files.reserve(records.size());
        }
        for (const auto& record : records) {
            std::string path;
            const auto storedPath = record.at("path").get<std::string>();
            const auto chunkIndex = record.at("chunk").get<std::size_t>();
            const auto expectedBytes = record.at("bytes").get<std::uint64_t>();
            const auto expectedHash = record.at("content_hash").get<std::uint64_t>();
            if (!normalizedVirtualPath(storedPath, path) || chunkIndex >= archive.chunks.size()) {
                return fail(outError, type + " manifest contains an invalid file record.");
            }
            const auto& chunk = archive.chunks[chunkIndex];
            if (chunk.type != phrc::magic("FILE") || chunk.bytes.size() != expectedBytes ||
                phrc::contentHash64(chunk.bytes) != expectedHash) {
                return fail(outError, type + " manifest contains an invalid file record.");
            }
            const bool unique = retainedFiles ? loaded.try_emplace(std::move(path), chunk.bytes).second
                : inspectedPaths.emplace(path).second;
            if (!unique) {
                return fail(outError, type + " manifest contains an invalid file record.");
            }
            if (!retainedFiles) {
                candidate.files.push_back({std::move(path), expectedBytes, expectedHash});
            }
        }
        if (retainedFiles) {
            *retainedFiles = std::move(loaded);
        } else {
            std::ranges::sort(candidate.files, {}, &CookedArchiveEntry::virtualPath);
        }
        candidate.declaredDependencies = std::move(archive.dependencies);
        out = std::move(candidate);
        if (outError) {
            outError->clear();
        }
        return true;
    } catch (const std::exception& error) {
        return fail(outError, "Could not decode " + type + " manifest: " + error.what());
    }
}

} // namespace

bool inspectCookedArchive(
    const std::vector<std::uint8_t>& bytes,
    CookedArchiveKind kind,
    CookedArchiveInfo& out,
    std::string* outError) {
    return decodeArchive(bytes, kind, out, nullptr, outError);
}

bool encodeSceneArchive(
    const std::string& sceneId,
    std::vector<SceneArchiveFile> files,
    std::vector<std::uint8_t>& outBytes,
    std::string* outError) {
    outBytes.clear();
    if (sceneId.empty()) {
        return fail(outError, "PHSC scene ID must not be empty.");
    }
    if (files.empty() || files.size() > kMaxArchiveFiles) {
        return fail(outError, "PHSC file count is invalid.");
    }
    for (SceneArchiveFile& file : files) {
        std::string path;
        if (!normalizedVirtualPath(file.virtualPath, path)) {
            return fail(
                outError,
                "PHSC contains an invalid virtual path: " +
                    file.virtualPath);
        }
        file.virtualPath = std::move(path);
    }
    std::sort(
        files.begin(),
        files.end(),
        [](const SceneArchiveFile& left, const SceneArchiveFile& right) {
            return left.virtualPath < right.virtualPath;
        });

    phrc::Document archive;
    archive.magic = phrc::magic("PHSC");
    archive.schemaVersion = kSchemaVersion;
    nlohmann::json manifest{
        {"schema_version", kSchemaVersion},
        {"container", "PHRC-1"},
        {"cooker", "PhlosionForge"},
        {"target_profile", "desktop-canonical-scene"},
        {"root_type", "Scene"},
        {"scene_id", sceneId},
        {"files", nlohmann::json::array()}};
    std::string previousPath;
    for (std::size_t index = 0u; index < files.size(); ++index) {
        const std::string& path = files[index].virtualPath;
        if (path == previousPath) {
            return fail(
                outError,
                "PHSC contains a duplicate virtual path: " + path);
        }
        previousPath = path;
        phrc::Chunk chunk;
        chunk.type = phrc::magic("FILE");
        chunk.alignment = 16u;
        chunk.bytes = std::move(files[index].bytes);
        manifest["files"].push_back({
            {"path", path},
            {"chunk", index},
            {"bytes", chunk.bytes.size()},
            {"content_hash", phrc::contentHash64(chunk.bytes)}});
        archive.chunks.push_back(std::move(chunk));
    }
    archive.manifestJson = manifest.dump();
    return phrc::encode(archive, outBytes, outError);
}

bool encodePrefabArchive(
    const std::string& prefabId,
    const std::string& prefabKind,
    const std::string& metadataJson,
    std::vector<SceneArchiveFile> files,
    std::vector<std::uint8_t>& outBytes,
    std::string* outError) {
    return encodePrefabArchive(
        prefabId,
        prefabKind,
        metadataJson,
        std::move(files),
        {},
        outBytes,
        outError);
}

bool encodePrefabArchive(
    const std::string& prefabId,
    const std::string& prefabKind,
    const std::string& metadataJson,
    std::vector<SceneArchiveFile> files,
    std::vector<phrc::Dependency> dependencies,
    std::vector<std::uint8_t>& outBytes,
    std::string* outError) {
    outBytes.clear();
    if (prefabId.empty() || prefabKind.empty()) {
        return fail(
            outError,
            "PHLO prefab ID and kind must not be empty.");
    }
    if ((files.empty() && dependencies.empty()) ||
        files.size() > kMaxArchiveFiles) {
        return fail(outError, "PHLO prefab file count is invalid.");
    }
    nlohmann::json metadata;
    try {
        metadata = nlohmann::json::parse(metadataJson);
    } catch (const std::exception& exception) {
        return fail(
            outError,
            "PHLO prefab metadata is invalid: " +
                std::string(exception.what()));
    }
    if (!metadata.is_object()) {
        return fail(
            outError,
            "PHLO prefab metadata must be a JSON object.");
    }
    for (SceneArchiveFile& file : files) {
        std::string path;
        if (!normalizedVirtualPath(file.virtualPath, path)) {
            return fail(
                outError,
                "PHLO contains an invalid virtual path: " +
                    file.virtualPath);
        }
        file.virtualPath = std::move(path);
    }
    std::sort(
        files.begin(),
        files.end(),
        [](const SceneArchiveFile& left, const SceneArchiveFile& right) {
            return left.virtualPath < right.virtualPath;
        });

    phrc::Document archive;
    archive.magic = phrc::magic("PHLO");
    archive.schemaVersion = kSchemaVersion;
    archive.dependencies = std::move(dependencies);
    nlohmann::json manifest{
        {"schema_version", kSchemaVersion},
        {"container", "PHRC-1"},
        {"cooker", "PhlosionForge"},
        {"target_profile", "desktop-canonical-prefab"},
        {"root_type", "Prefab"},
        {"prefab_id", prefabId},
        {"prefab_kind", prefabKind},
        {"metadata", std::move(metadata)},
        {"files", nlohmann::json::array()}};
    std::string previousPath;
    for (std::size_t index = 0u; index < files.size(); ++index) {
        const std::string& path = files[index].virtualPath;
        if (path == previousPath) {
            return fail(
                outError,
                "PHLO contains a duplicate virtual path: " + path);
        }
        previousPath = path;
        phrc::Chunk chunk;
        chunk.type = phrc::magic("FILE");
        chunk.alignment = 16u;
        chunk.bytes = std::move(files[index].bytes);
        manifest["files"].push_back({
            {"path", path},
            {"chunk", index},
            {"bytes", chunk.bytes.size()},
            {"content_hash", phrc::contentHash64(chunk.bytes)}});
        archive.chunks.push_back(std::move(chunk));
    }
    archive.manifestJson = manifest.dump();
    return phrc::encode(archive, outBytes, outError);
}

bool SceneArchiveStore::load(
    const IAssetStore& hostStore,
    const std::string& archiveVirtualPath,
    std::string* outError) {
    std::vector<std::uint8_t> bytes;
    if (!hostStore.readBytes(archiveVirtualPath, bytes, outError)) {
        return false;
    }
    return loadBytes(bytes, outError);
}

bool SceneArchiveStore::loadBytes(
    const std::vector<std::uint8_t>& archiveBytes,
    std::string* outError) {
    CookedArchiveInfo info;
    if (!decodeArchive(archiveBytes, CookedArchiveKind::Scene, info, &files_, outError)) {
        return false;
    }
    sceneId_ = std::move(info.id);
    return true;
}

bool SceneArchiveStore::readText(
    const std::string& virtualPath,
    std::string& outText,
    std::string* outError) const {
    std::vector<std::uint8_t> bytes;
    if (!readBytes(virtualPath, bytes, outError)) {
        return false;
    }
    if (bytes.empty()) {
        outText.clear();
    } else {
        outText.assign(
            reinterpret_cast<const char*>(bytes.data()),
            bytes.size());
    }
    return true;
}

bool SceneArchiveStore::readBytes(
    const std::string& virtualPath,
    std::vector<std::uint8_t>& outBytes,
    std::string* outError) const {
    std::string path;
    if (!normalizedVirtualPath(virtualPath, path)) {
        return fail(outError, "Invalid PHSC virtual path.");
    }
    const auto found = files_.find(path);
    if (found == files_.end()) {
        return fail(
            outError,
            "PHSC asset does not exist: " + path);
    }
    outBytes = found->second;
    return true;
}

bool SceneArchiveStore::exists(
    const std::string& virtualPath) const {
    std::string path;
    return normalizedVirtualPath(virtualPath, path) &&
        files_.contains(path);
}

bool PrefabArchiveStore::load(
    const IAssetStore& hostStore,
    const std::string& archiveVirtualPath,
    std::string* outError) {
    std::vector<std::uint8_t> bytes;
    if (!hostStore.readBytes(archiveVirtualPath, bytes, outError)) {
        return false;
    }
    return loadBytes(bytes, outError);
}

bool PrefabArchiveStore::loadBytes(
    const std::vector<std::uint8_t>& archiveBytes,
    std::string* outError) {
    CookedArchiveInfo info;
    if (!decodeArchive(archiveBytes, CookedArchiveKind::Prefab, info, &files_, outError)) {
        return false;
    }
    prefabId_ = std::move(info.id);
    prefabKind_ = std::move(info.prefabKind);
    metadataJson_ = std::move(info.metadataJson);
    return true;
}

bool PrefabArchiveStore::readText(
    const std::string& virtualPath,
    std::string& outText,
    std::string* outError) const {
    std::vector<std::uint8_t> bytes;
    if (!readBytes(virtualPath, bytes, outError)) {
        return false;
    }
    if (bytes.empty()) {
        outText.clear();
    } else {
        outText.assign(
            reinterpret_cast<const char*>(bytes.data()),
            bytes.size());
    }
    return true;
}

bool PrefabArchiveStore::readBytes(
    const std::string& virtualPath,
    std::vector<std::uint8_t>& outBytes,
    std::string* outError) const {
    std::string path;
    if (!normalizedVirtualPath(virtualPath, path)) {
        return fail(outError, "Invalid PHLO virtual path.");
    }
    const auto found = files_.find(path);
    if (found == files_.end()) {
        return fail(
            outError,
            "PHLO asset does not exist: " + path);
    }
    outBytes = found->second;
    return true;
}

bool PrefabArchiveStore::exists(
    const std::string& virtualPath) const {
    std::string path;
    return normalizedVirtualPath(virtualPath, path) &&
        files_.contains(path);
}

} // namespace engine::assets::phlosion
