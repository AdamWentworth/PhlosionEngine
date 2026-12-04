#include "Relay.h"

#include "engine/assets/phlosion/PhlosionSceneArchive.h"
#include "engine/core/AtomicFile.h"
#include "engine/editor/ProjectDescriptor.h"
#include "engine/render/gltf/GltfSceneAsset.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>

namespace {
namespace fs = std::filesystem;
namespace gltf = engine::render::gltf::scene;
using namespace relay;

void importBeacon(const fs::path& sourceFile, const fs::path& output) {
    if ((sourceFile.extension() != ".gltf" && sourceFile.extension() != ".glb") || output.extension() != ".phlo") {
        throw std::runtime_error("Use a .gltf or .glb source and a .phlo destination.");
    }
    std::error_code ignored;
    if (fs::equivalent(sourceFile, output, ignored)) throw std::runtime_error("Import cannot replace its source file.");
    std::shared_ptr<const gltf::GltfSceneAsset> source;
    std::string error;
    if (!gltf::loadGltfSceneAsset(sourceFile.string(), source, &error)) throw std::runtime_error(error);
    if (!source->skins.empty() || !source->animations.empty() || source->primitives.size() != 1) {
        throw std::runtime_error("The beacon importer takes one static, untextured triangle primitive.");
    }
    const auto& primitive = source->primitives.front();
    if (source->nodes.at(static_cast<std::size_t>(primitive.nodeIndex)).defaultGlobal != glm::mat4(1)) {
        throw std::runtime_error("Apply the beacon's transforms before exporting it.");
    }
    std::array<float, 4> factor{1, 1, 1, 1};
    if (primitive.materialIndex >= 0) {
        const auto& material = source->materials.at(static_cast<std::size_t>(primitive.materialIndex));
        if (material.alphaMode != 0 || material.hasBaseColorMap || material.hasNormalMap ||
            material.hasMetallicRoughnessMap || material.hasOcclusionMap || material.hasEmissiveMap ||
            material.emissiveFactor != std::array<float, 3>{}) {
            throw std::runtime_error("The beacon importer takes opaque vertex colors and a plain base color.");
        }
        factor = material.baseColorFactor;
    }
    assets::MeshAsset mesh;
    mesh.meshId = kBeaconId;
    mesh.materialSlots = {"Beacon Color"};
    mesh.indices = primitive.indices;
    mesh.submeshes = {{0, static_cast<std::uint32_t>(mesh.indices.size()), 0}};
    mesh.bounds.min.fill(std::numeric_limits<float>::infinity());
    mesh.bounds.max.fill(-std::numeric_limits<float>::infinity());
    for (const auto& vertex : primitive.vertices) {
        const std::array point{vertex.x, vertex.y, vertex.z};
        const glm::vec3 normal{vertex.nx, vertex.ny, vertex.nz};
        glm::vec3 tangent{vertex.tx, vertex.ty, vertex.tz};
        if (glm::dot(tangent, tangent) < 1.0e-8f) {
            const auto axis = std::abs(normal.x) < 0.9f ? glm::vec3(1, 0, 0) : glm::vec3(0, 1, 0);
            tangent = glm::normalize(glm::cross(axis, normal));
        }
        mesh.vertices.push_back({
            .position = point, .normal = {normal.x, normal.y, normal.z},
            .tangent = {tangent.x, tangent.y, tangent.z, vertex.tw < 0 ? -1.0f : 1.0f}, .texcoord = {vertex.u, vertex.v},
            .color = {vertex.r * factor[0], vertex.g * factor[1], vertex.b * factor[2], vertex.a * factor[3]}
        });
        for (std::size_t axis = 0; axis < point.size(); ++axis) {
            mesh.bounds.min[axis] = std::min(mesh.bounds.min[axis], point[axis]);
            mesh.bounds.max[axis] = std::max(mesh.bounds.max[axis], point[axis]);
        }
    }
    std::vector<std::uint8_t> data;
    std::vector<std::uint8_t> prefab;
    const auto metadata = nlohmann::json{{"source_format", "glTF 2.0"}, {"source_hash", source->sourceIdentity},
        {"source_name", sourceFile.filename().string()}, {"vertices", mesh.vertices.size()}}.dump();
    if (!assets::encodeMeshAsset(mesh, data, {}, &error) ||
        !assets::encodePrefabArchive(kBeaconId, "Object", metadata, {{kMeshPath, std::move(data)}}, prefab, &error)) {
        throw std::runtime_error(error);
    }
    if (!engine::files::atomicWrite(fs::absolute(output), prefab)) throw std::runtime_error("Could not save beacon prefab.");
    std::cout << "Imported " << mesh.indices.size() / 3 << " triangles to " << output.string() << '\n';
}

void cookArena(const fs::path& descriptorPath, const fs::path& output, std::string_view requestedScene) {
    const auto descriptor = fs::absolute(descriptorPath);
    engine::editor::ProjectDescriptor project;
    std::string error;
    if (!engine::editor::loadProjectDescriptor(descriptor, project, &error)) throw std::runtime_error(error);
    if (project.projectId != "phlosion-beacon-relay" || project.startupSceneId != kSceneId ||
        (!requestedScene.empty() && requestedScene != "--scene=relay/arena")) {
        throw std::runtime_error("BeaconRelayCook requires the Beacon Relay project's arena scene.");
    }
    const auto& scene = *std::ranges::find(project.scenes, project.startupSceneId, &engine::editor::ProjectScene::sceneId);
    fs::path authoredPath;
    if (!engine::editor::resolveAuthoredScenePath(descriptor, scene, authoredPath, &error)) throw std::runtime_error(error);
    const auto layout = parseLayout(readText(authoredPath.parent_path(), authoredPath.filename().string()));
    const auto source = assets::serializeAuthoredSceneDocument(layout);
    auto mesh = readBeaconMesh(descriptor.parent_path() / "content");
    assets::MeshAsset checked;
    if (!assets::decodeMeshAsset(mesh, checked, {}, &error)) throw std::runtime_error(error);
    if (checked.meshId != kBeaconId) throw std::runtime_error("Unexpected mesh in beacon prefab.");
    const auto destination = fs::absolute(output) / kArchivePath;
    for (const auto& input : {descriptor, authoredPath, descriptor.parent_path() / "content" / kPrefabPath}) {
        std::error_code ignored;
        if (fs::equivalent(input, destination, ignored)) throw std::runtime_error("Cook output overlaps a source file.");
    }
    std::vector<std::uint8_t> cooked;
    if (!assets::encodeSceneArchive(kSceneId, {{kLayoutPath, {source.begin(), source.end()}},
                                             {kMeshPath, std::move(mesh)}}, cooked, &error)) {
        throw std::runtime_error(error);
    }
    if (!engine::files::atomicWrite(destination, cooked)) throw std::runtime_error("Could not save cooked arena.");
    std::cout << "Cooked " << destination.string() << " with " << checked.indices.size() / 3 << " beacon triangles\n";
}
} // namespace

int main(int argc, char** argv) {
    try {
        if (argc == 4 && std::string_view(argv[1]) == "import") {
            importBeacon(argv[2], argv[3]);
            return 0;
        }
        if (argc == 3 || argc == 4) {
            cookArena(argv[1], argv[2], argc == 4 ? argv[3] : "");
            return 0;
        }
        std::cout << "BeaconRelayCook import <source.gltf> <beacon.phlo>\n"
                     "BeaconRelayCook <project.json> <output-directory> [--scene=relay/arena]\n";
        return argc == 2 && std::string_view(argv[1]) == "--help" ? 0 : 1;
    } catch (const std::exception& error) {
        std::cerr << "[Beacon Relay cook] " << error.what() << '\n';
        return 1;
    }
}
