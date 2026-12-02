#include "engine/assets/phlosion/PhlosionSceneArchive.h"

#include <nlohmann/json.hpp>

#include <cstdint>
#include <string>
#include <vector>

bool test_phlosion_scene_archive_contract(std::string& outFail) {
    using engine::assets::phlosion::SceneArchiveFile;
    using engine::assets::phlosion::SceneArchiveStore;
    using engine::assets::phlosion::CookedArchiveInfo;
    using engine::assets::phlosion::CookedArchiveKind;
    using engine::assets::phlosion::inspectCookedArchive;
    namespace phrc = engine::assets::phrc;

    const std::string sceneJson =
        R"({"schema_version":1,"kind":"test_scene"})";
    std::vector<SceneArchiveFile> files;
    files.push_back(
        SceneArchiveFile{
            "cache/sample/test/scene.json",
            std::vector<std::uint8_t>(
                sceneJson.begin(),
                sceneJson.end())});
    files.push_back(
        SceneArchiveFile{
            "cache/sample/test/geometry.bin",
            {0u, 1u, 2u, 3u, 255u}});

    std::vector<std::uint8_t> encoded;
    std::string error;
    if (!engine::assets::phlosion::encodeSceneArchive(
            "sample-scene",
            std::move(files),
            encoded,
            &error)) {
        outFail = "encode failed: " + error;
        return false;
    }

    SceneArchiveStore store;
    if (!store.loadBytes(encoded, &error)) {
        outFail = "load failed: " + error;
        return false;
    }
    if (store.sceneId() != "sample-scene" ||
        store.fileCount() != 2u ||
        !store.exists("cache/sample/test/scene.json") ||
        store.exists("../scene.json")) {
        outFail = "archive identity or virtual path contract changed";
        return false;
    }
    std::string decodedJson;
    std::vector<std::uint8_t> decodedGeometry;
    if (!store.readText(
            "cache/sample/test/scene.json",
            decodedJson,
            &error) ||
        !store.readBytes(
            "cache/sample/test/geometry.bin",
            decodedGeometry,
            &error) ||
        decodedJson != sceneJson ||
        decodedGeometry !=
            std::vector<std::uint8_t>({0u, 1u, 2u, 3u, 255u})) {
        outFail = "archive file bytes did not round-trip";
        return false;
    }

    std::vector<std::uint8_t> corrupt = encoded;
    corrupt.back() ^= 0xffu;
    if (store.loadBytes(corrupt, nullptr)) {
        outFail = "archive integrity check accepted corruption";
        return false;
    }

    CookedArchiveInfo inspection;
    if (!inspectCookedArchive(encoded, CookedArchiveKind::Scene, inspection, &error) ||
        inspection.id != "sample-scene" || inspection.contentHash == 0u ||
        inspection.files.size() != 2u || inspection.files[0].virtualPath != "cache/sample/test/geometry.bin" ||
        inspection.files[0].byteCount != decodedGeometry.size() ||
        inspection.files[0].contentHash != phrc::contentHash64(decodedGeometry) ||
        !inspection.declaredDependencies.empty()) {
        outFail = "scene archive inspection did not report the validated file table: " + error;
        return false;
    }
    phrc::Document invalidPaths;
    if (!phrc::decode(encoded, invalidPaths, &error)) {
        outFail = "could not prepare invalid archive path: " + error;
        return false;
    }
    auto invalidManifest = nlohmann::json::parse(invalidPaths.manifestJson);
    invalidManifest["files"][0]["path"] = "../geometry.bin";
    invalidPaths.manifestJson = invalidManifest.dump();
    if (!phrc::encode(invalidPaths, corrupt, &error) ||
        inspectCookedArchive(corrupt, CookedArchiveKind::Scene, inspection, &error) ||
        store.loadBytes(corrupt, nullptr) || inspection.id != "sample-scene" ||
        store.sceneId() != "sample-scene" || store.fileCount() != 2u) {
        outFail = "a rejected archive path changed the active archive or report: " + error;
        return false;
    }

    files.clear();
    files.push_back(
        SceneArchiveFile{
            "canonical/scene.json",
            std::vector<std::uint8_t>{
                '{', '}', '\n'}});
    files.push_back(
        SceneArchiveFile{
            "canonical/geometry.bin",
            {1u, 2u, 3u, 4u}});
    encoded.clear();
    if (!engine::assets::phlosion::encodePrefabArchive(
            "sample/flower02",
            "SampleEnvironment",
            R"({"canonical_root":"canonical","motion":"wind"})",
            std::move(files),
            encoded,
            &error)) {
        outFail = "prefab archive encode failed: " + error;
        return false;
    }
    engine::assets::phlosion::PrefabArchiveStore prefab;
    if (!prefab.loadBytes(encoded, &error) ||
        prefab.prefabId() != "sample/flower02" ||
        prefab.prefabKind() != "SampleEnvironment" ||
        prefab.fileCount() != 2u ||
        prefab.metadataJson().find("canonical_root") ==
            std::string::npos) {
        outFail = "prefab archive identity did not round-trip: " + error;
        return false;
    }
    decodedGeometry.clear();
    if (!prefab.readBytes(
            "canonical/geometry.bin",
            decodedGeometry,
            &error) ||
        decodedGeometry !=
            std::vector<std::uint8_t>({1u, 2u, 3u, 4u})) {
        outFail = "prefab archive file bytes did not round-trip";
        return false;
    }

    encoded.clear();
    if (!engine::assets::phlosion::encodePrefabArchive(
            "sample/tree001",
            "SampleEnvironment",
            R"({"canonical_storage":"scene_dependency"})",
            {},
            {engine::assets::phrc::Dependency{
                "scenes/sample.phscene",
                0x1234u,
                engine::assets::phrc::kDependencyRequired}},
            encoded,
            &error) ||
        !prefab.loadBytes(encoded, &error) ||
        prefab.prefabId() != "sample/tree001" ||
        prefab.fileCount() != 0u) {
        outFail =
            "dependency-backed prefab archive did not round-trip: " +
            error;
        return false;
    }
    if (!inspectCookedArchive(encoded, CookedArchiveKind::Prefab, inspection, &error) ||
        inspection.id != "sample/tree001" || inspection.prefabKind != "SampleEnvironment" ||
        !inspection.files.empty() || inspection.declaredDependencies.size() != 1u ||
        inspection.declaredDependencies[0].expectedContentHash != 0x1234u ||
        inspection.declaredDependencies[0].assetId != "scenes/sample.phscene") {
        outFail = "prefab inspection omitted a declared dependency: " + error;
        return false;
    }
    return true;
}
