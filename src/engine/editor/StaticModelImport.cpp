#include "StaticModelImport.h"

#include "engine/assets/ResourceBank.h"
#include "engine/assets/phlosion/PhlosionBinaryCodec.h"
#include "engine/assets/phlosion/PhlosionResourceContainer.h"
#include "engine/core/Paths.h"
#include "engine/render/gltf/GltfSceneAsset.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <stdexcept>
#include <glm/gtc/matrix_inverse.hpp>

namespace engine::editor {
namespace {

namespace fs = std::filesystem;
namespace gltf = engine::render::gltf::scene;
constexpr std::size_t kMaxImportId = 64;

bool asciiLetter(char value) {
    return (value >= 'a' && value <= 'z') || (value >= 'A' && value <= 'Z');
}

bool asciiDigit(char value) {
    return value >= '0' && value <= '9';
}

bool fail(std::string* error, std::string message) {
    if (error) *error = std::move(message);
    return false;
}

bool within(const fs::path& path, const fs::path& root) {
    const auto relative = path.lexically_relative(root);
    return !relative.empty() && !relative.has_root_path() && *relative.begin() != "..";
}

bool libraryMount(const ContentMount& mount, const AssetBrowserSources& sources) {
    return std::ranges::find(sources.libraryMounts, mount.id) != sources.libraryMounts.end();
}

bool validAssetId(std::string_view id) {
    constexpr std::array<std::string_view, 22> reserved{
        "con", "prn", "aux", "nul", "com1", "com2", "com3", "com4", "com5", "com6", "com7",
        "com8", "com9", "lpt1", "lpt2", "lpt3", "lpt4", "lpt5", "lpt6", "lpt7", "lpt8", "lpt9"
    };
    return !id.empty() && id.size() <= kMaxImportId && suggestStaticModelImportId(id) == id &&
        std::ranges::find(reserved, id) == reserved.end();
}

fs::path projectImportDirectory(const fs::path& root, const ProjectDescriptor& project,
    const AssetBrowserSources& sources, std::string_view mountId) {
    const auto mount = std::ranges::find(project.contentMounts, mountId, &ContentMount::id);
    if (mount == project.contentMounts.end() || libraryMount(*mount, sources)) {
        throw std::runtime_error("Select a writable project content mount.");
    }
    const auto mountRoot = fs::weakly_canonical(root / mount->root);
    const auto output = mountRoot / "Imported";
    if (!within(mountRoot, root) || fs::weakly_canonical(output) != output ||
        fs::weakly_canonical(output / "objects") != output / "objects" ||
        fs::weakly_canonical(output / "dependencies/ktx2") != output / "dependencies/ktx2") {
        throw std::runtime_error("The import directory must stay inside the project content mount.");
    }
    if (!sources.workspace.empty() && within(output, fs::weakly_canonical(root / sources.workspace))) {
        throw std::runtime_error("The selected content mount would publish inside workspace drafts.");
    }
    for (const auto& candidate : project.contentMounts) {
        if (libraryMount(candidate, sources) && within(output, fs::weakly_canonical(root / candidate.root))) {
            throw std::runtime_error("The selected content mount would publish inside a shared library.");
        }
    }
    return output;
}

std::string readExpectedImportRoot(const fs::path& destination, std::uint64_t expectedHash) {
    if (!fs::is_regular_file(destination) || fs::canonical(destination) != destination) {
        throw std::runtime_error("The imported model is unavailable at its project path.");
    }
    assets::ResourceLoadContext context;
    assets::ResourceFileStore store(context, destination.parent_path());
    std::vector<std::uint8_t> bytes;
    std::string error;
    assets::phrc::Document document;
    if (!store.readBytes(destination.filename().generic_string(), bytes, &error) ||
        !assets::phrc::decode(bytes, document, &error)) {
        throw std::runtime_error(error);
    }
    if (document.contentHash != expectedHash) {
        throw std::runtime_error("The cooked asset changed since inspection. Refresh it before reimporting.");
    }
    const auto manifest = nlohmann::json::parse(document.manifestJson);
    if (document.magic != assets::phrc::magic("PHLO") || manifest.value("prefab_kind", std::string{}) != "Static Mesh" ||
        !manifest.value("source_model", std::string{}).starts_with("forge/static/") ||
        !manifest.contains("import_sources") || !manifest.at("import_sources").is_array()) {
        throw std::runtime_error("Only Forge static model imports can be updated here.");
    }
    return {bytes.begin(), bytes.end()};
}

models::CachedTextureRgba takeTexture(const gltf::GltfSceneTexture& texture) {
    if (!texture.authored) return {};
    return {.width = texture.width, .height = texture.height, .wrapS = texture.wrapS, .wrapT = texture.wrapT,
        .minF = texture.linearWithoutMipmaps ? 9729 : 9987, .magF = 9729, .rgba = texture.rgba};
}

void appendMaterial(const gltf::GltfSceneMaterial& material, models::MeshData& mesh) {
    if (material.unlit || material.alphaMode == 2) {
        throw std::runtime_error("Static model import supports opaque and alpha-cutout PBR materials.");
    }
    mesh.submeshBaseColors.emplace_back(material.baseColorFactor[0], material.baseColorFactor[1],
                                         material.baseColorFactor[2], material.baseColorFactor[3]);
    mesh.submeshBaseTextures.push_back(takeTexture(material.baseColor));
    mesh.submeshNormalTextures.push_back(takeTexture(material.normal));
    mesh.submeshMetallicRoughnessTextures.push_back(takeTexture(material.metallicRoughness));
    mesh.submeshOcclusionTextures.push_back(takeTexture(material.occlusion));
    mesh.submeshEmissiveTextures.push_back(takeTexture(material.emissive));
    mesh.submeshAlphaMode.push_back(material.alphaMode);
    mesh.submeshAlphaCutoff.push_back(material.alphaCutoff);
    mesh.submeshNormalScale.push_back(material.normalScale);
    mesh.submeshMetallicFactor.push_back(material.metallicFactor);
    mesh.submeshRoughnessFactor.push_back(material.roughnessFactor);
    mesh.submeshOcclusionStrength.push_back(material.occlusionStrength);
    mesh.submeshEmissiveFactors.emplace_back(material.emissiveFactor[0], material.emissiveFactor[1],
                                             material.emissiveFactor[2]);
}

glm::vec3 fallbackTangent(const glm::vec3& normal) {
    const auto axis = std::abs(normal.x) < 0.9f ? glm::vec3(1, 0, 0) : glm::vec3(0, 1, 0);
    return glm::normalize(glm::cross(axis, normal));
}

models::MeshData bakeStaticModel(const gltf::GltfSceneAsset& scene) {
    if (!scene.skins.empty() || !scene.animations.empty() || scene.primitives.empty()) {
        throw std::runtime_error("Choose a static glTF scene with triangle geometry and no skins or animation.");
    }
    models::MeshData mesh;
    mesh.vertices.reserve(scene.stats.vertexCount);
    mesh.indices.reserve(scene.stats.indexCount);
    mesh.triangleSubmesh.reserve(scene.stats.indexCount / 3);
    bool firstVertex = true;
    for (const auto& primitive : scene.primitives) {
        const auto& world = scene.nodes.at(static_cast<std::size_t>(primitive.nodeIndex)).defaultGlobal;
        const glm::mat3 linear(world);
        const float determinant = glm::determinant(linear);
        if (!std::isfinite(determinant) || determinant == 0) {
            throw std::runtime_error("Apply any zero-scale transforms before importing the model.");
        }
        const auto normalMatrix = glm::inverseTranspose(linear);
        const bool mirrored = determinant < 0;
        const auto submesh = static_cast<std::uint16_t>(mesh.submeshIndexCount.size());
        const auto baseVertex = static_cast<std::uint32_t>(mesh.vertices.size());
        mesh.submeshIndexOffset.push_back(static_cast<std::uint32_t>(mesh.indices.size()));
        mesh.submeshIndexCount.push_back(static_cast<std::uint32_t>(primitive.indices.size()));
        mesh.submeshMeshIndex.push_back(-1);
        const auto& material = scene.materials.at(static_cast<std::size_t>(primitive.materialIndex));
        appendMaterial(material, mesh);
        const auto factor = mesh.submeshBaseColors.back();

        for (const auto& vertex : primitive.vertices) {
            const glm::vec3 position(world * glm::vec4(vertex.x, vertex.y, vertex.z, 1));
            const auto normal = glm::normalize(normalMatrix * glm::vec3(vertex.nx, vertex.ny, vertex.nz));
            const auto transformedTangent = linear * glm::vec3(vertex.tx, vertex.ty, vertex.tz);
            const auto adjustedTangent = transformedTangent - normal * glm::dot(normal, transformedTangent);
            const auto tangent = glm::dot(adjustedTangent, adjustedTangent) > 1.0e-12f
                ? glm::normalize(adjustedTangent) : fallbackTangent(normal);
            for (const auto& value : {position, normal, tangent}) {
                if (!std::isfinite(value.x) || !std::isfinite(value.y) || !std::isfinite(value.z)) {
                    throw std::runtime_error("A node transform produced invalid model geometry.");
                }
            }
            const auto color = glm::vec4(vertex.r, vertex.g, vertex.b, vertex.a) * factor;
            const float handedness = (vertex.tw < 0) == mirrored ? 1.0f : -1.0f;
            mesh.vertices.push_back({.position = position, .normal = normal,
                .tangent = {tangent, handedness}, .uv = {vertex.u, vertex.v}, .color = color});
            mesh.hasVertexColor = mesh.hasVertexColor || color != glm::vec4(1);
            mesh.boundsMin = firstVertex ? position : glm::min(mesh.boundsMin, position);
            mesh.boundsMax = firstVertex ? position : glm::max(mesh.boundsMax, position);
            firstVertex = false;
        }

        for (std::size_t index = 0; index < primitive.indices.size(); index += 3) {
            mesh.indices.push_back(baseVertex + primitive.indices[index]);
            mesh.indices.push_back(baseVertex + primitive.indices[index + (mirrored ? 2 : 1)]);
            mesh.indices.push_back(baseVertex + primitive.indices[index + (mirrored ? 1 : 2)]);
            mesh.triangleSubmesh.push_back(submesh);
            const auto color = glm::vec3(mesh.vertices[baseVertex + primitive.indices[index]].color +
                mesh.vertices[baseVertex + primitive.indices[index + 1]].color +
                mesh.vertices[baseVertex + primitive.indices[index + 2]].color) / 3.0f;
            mesh.triangleBaseColors.push_back(color);
        }
    }
    return mesh;
}

std::uint64_t sourceHash(std::span<const models::ModelCookSource> sources) {
    assets::phrc::BinaryWriter manifest;
    for (const auto& source : sources) {
        manifest.string(source.path);
        manifest.u64(source.bytes);
        manifest.u64(source.contentHash);
    }
    return assets::phrc::contentHash64(manifest.take());
}

bool prepareStaticModel(const fs::path& sourcePath, models::MeshData& mesh, StaticModelCandidate& candidate,
    std::string* error) {
    auto extension = sourcePath.extension().string();
    std::ranges::transform(extension, extension.begin(), [](char c) {
        return c >= 'A' && c <= 'Z' ? static_cast<char>(c + ('a' - 'A')) : c;
    });
    if (extension != ".gltf" && extension != ".glb") return fail(error, "Choose a .gltf or .glb source.");
    const auto source = fs::canonical(sourcePath);
    assets::ResourceLoadContext context;
    assets::ResourceFileStore store(context, source.parent_path(), assets::ResourceFileStore::PathEncoding::Utf8);
    std::shared_ptr<const gltf::GltfSceneAsset> asset;
    const gltf::GltfSceneLoadOptions limits{.maxNodes = 2'048, .maxPrimitives = 4'096,
        .maxVertices = 1'048'576, .maxIndices = 3'145'728, .maxTextureBytes = 128ull << 20};
    if (!gltf::loadGltfSceneAsset(store, paths::toUtf8(source.filename()), asset, error, limits)) return false;
    mesh = bakeStaticModel(*asset);

    candidate.suggestedAssetId = suggestStaticModelImportId(paths::toUtf8(sourcePath.stem()));
    candidate.vertices = static_cast<std::uint32_t>(mesh.vertices.size());
    candidate.triangles = static_cast<std::uint32_t>(mesh.indices.size() / 3);
    candidate.materialSlots = static_cast<std::uint32_t>(mesh.submeshIndexCount.size());
    candidate.boundsMin = {mesh.boundsMin.x, mesh.boundsMin.y, mesh.boundsMin.z};
    candidate.boundsMax = {mesh.boundsMax.x, mesh.boundsMax.y, mesh.boundsMax.z};
    for (const auto* textures : {&mesh.submeshBaseTextures, &mesh.submeshNormalTextures,
             &mesh.submeshMetallicRoughnessTextures, &mesh.submeshOcclusionTextures, &mesh.submeshEmissiveTextures}) {
        candidate.textureBindings += static_cast<std::uint32_t>(std::ranges::count_if(*textures, &models::CachedTextureRgba::hasPixels));
    }
    for (const auto& dependency : context.dependencies()) {
        if (!dependency.current()) return fail(error, "Source files changed during inspection. Try again once they are saved.");
        candidate.sources.push_back({paths::toUtf8(dependency.path.lexically_relative(source.parent_path())),
                                     dependency.bytes, dependency.hash});
    }
    std::ranges::sort(candidate.sources, {}, &models::ModelCookSource::path);
    candidate.sourceHash = sourceHash(candidate.sources);
    return true;
}

} // namespace

std::string suggestStaticModelImportId(std::string_view name) {
    std::string id;
    bool separator = false;
    for (const char character : name) {
        if (!asciiLetter(character) && !asciiDigit(character)) {
            separator = !id.empty();
            continue;
        }
        if (id.size() + static_cast<std::size_t>(separator) >= kMaxImportId) break;
        if (separator) id += '-';
        separator = false;
        id += character >= 'A' && character <= 'Z' ? static_cast<char>(character + ('a' - 'A')) : character;
    }
    return id;
}

std::optional<std::uint64_t> parseStaticModelHash(std::string_view value) {
    if (value.empty() || value.size() > 16) return std::nullopt;
    std::uint64_t hash = 0;
    const auto converted = std::from_chars(value.data(), value.data() + value.size(), hash, 16);
    if (converted.ec != std::errc{} || converted.ptr != value.data() + value.size()) return std::nullopt;
    return hash;
}

std::vector<std::string> staticModelImportMounts(const ProjectDescriptor& project, const AssetBrowserSources& sources) {
    std::vector<std::string> result;
    for (const auto& mount : project.contentMounts) {
        if (!libraryMount(mount, sources)) result.push_back(mount.id);
    }
    return result;
}

bool inspectStaticModel(const fs::path& source, StaticModelCandidate& result, std::string* error) {
    try {
        models::MeshData mesh;
        StaticModelCandidate candidate;
        if (!prepareStaticModel(source, mesh, candidate, error)) return false;
        result = std::move(candidate);
        if (error) error->clear();
        return true;
    } catch (const std::exception& failure) {
        return fail(error, failure.what());
    }
}

bool importStaticModel(const fs::path& projectRoot, const ProjectDescriptor& project,
    const AssetBrowserSources& sources, const StaticModelImportRequest& request,
    StaticModelImportResult& result, std::string* error) {
    try {
        if (!validAssetId(request.assetId)) return fail(error, "Use a portable asset ID with lowercase letters, digits and hyphens.");
        const auto root = fs::canonical(projectRoot);
        const auto output = projectImportDirectory(root, project, sources, request.mountId);
        const std::string identity = "forge/static/" + request.assetId + ".gltf";
        const fs::path destination = models::objectPathForModel(identity, output.generic_string());
        std::optional<std::string> priorRoot;
        if (request.expectedCookedHash) {
            priorRoot = readExpectedImportRoot(destination, *request.expectedCookedHash);
        } else if (fs::exists(destination.parent_path())) {
            return fail(error, "An imported model with that asset ID already exists on this mount.");
        }

        models::MeshData mesh;
        StaticModelCandidate candidate;
        if (!prepareStaticModel(request.source, mesh, candidate, error)) return false;
        if (request.expectedSourceHash && *request.expectedSourceHash != candidate.sourceHash) {
            return fail(error, "Source files changed since inspection. Review the current model before importing.");
        }
        StaticModelImportResult ready{.assetPath = destination.lexically_relative(root).generic_string(),
            .vertices = candidate.vertices, .triangles = candidate.triangles, .bytes = {}};
        models::ModelCookOptions options{.sources = candidate.sources, .replaceExisting = false};
        if (priorRoot) options.expectedRoot = *priorRoot;
        if (!models::cookModelObject(identity, mesh, output.generic_string(), "Static Mesh", options, ready.bytes, error)) return false;
        result = std::move(ready);
        if (error) error->clear();
        return true;
    } catch (const std::exception& failure) {
        return fail(error, failure.what());
    }
}

} // namespace engine::editor
