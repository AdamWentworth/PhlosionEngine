#include "CookedStaticScene.h"
#include "GltfSceneAsset.h"
#include "GltfSceneDrawPlan.h"
#include "engine/assets/phlosion/PhlosionResourceContainer.h"
#include "engine/models/PhlosionModelObject.h"

#include <algorithm>
#include <cstdint>
#include <format>
#include <bit>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace engine::render::gltf::scene {
namespace {

bool bindTexture(GltfSceneAsset& asset, GltfSceneTexture& texture, models::CachedTextureRgba& source,
                 const std::string& key, bool srgb) {
    if (source.rgba.empty()) return false;
    texture.width = source.width;
    texture.height = source.height;
    texture.wrapS = source.wrapS;
    texture.wrapT = source.wrapT;
    texture.textureSrgb = srgb;
    texture.linearWithoutMipmaps = source.minF == 9729;
    texture.authored = true;
    texture.rgba = std::move(source.rgba);
    if (texture.empty()) throw std::runtime_error("Invalid cooked static texture dimensions.");
    texture.contentHash = assets::phrc::contentHash64(texture.rgba);
    texture.key = texture.cacheKey = key;
    ++asset.stats.textureCount;
    asset.stats.retainedTextureBytes += texture.rgba.size();
    return true;
}

void appendMaterial(GltfSceneAsset& asset, models::MeshData& mesh, std::size_t slot) {
    auto& m = asset.materials.emplace_back();
    m.name = "Slot " + std::to_string(slot);
    const auto key = asset.sourceIdentity + "/material/" + std::to_string(slot);
    m.bindKey = key;
    // Forge has already multiplied the base color factor into the vertex colors.
    m.alphaMode = mesh.submeshAlphaMode.at(slot);
    if (m.alphaMode > 1) throw std::runtime_error("Unsupported cooked static alpha mode.");
    m.alphaCutoff = mesh.submeshAlphaCutoff.at(slot);
    m.normalScale = mesh.submeshNormalScale.at(slot);
    m.metallicFactor = mesh.submeshMetallicFactor.at(slot);
    m.roughnessFactor = mesh.submeshRoughnessFactor.at(slot);
    m.occlusionStrength = mesh.submeshOcclusionStrength.at(slot);
    const auto e = mesh.submeshEmissiveFactors.at(slot);
    m.emissiveFactor = {e.r, e.g, e.b};
    m.hasBaseColorMap = bindTexture(asset, m.baseColor, mesh.submeshBaseTextures.at(slot), key + "/base", true);
    m.hasNormalMap = bindTexture(asset, m.normal, mesh.submeshNormalTextures.at(slot), key + "/normal", false);
    m.hasMetallicRoughnessMap = bindTexture(asset, m.metallicRoughness,
        mesh.submeshMetallicRoughnessTextures.at(slot), key + "/metallic-roughness", false);
    m.hasOcclusionMap = bindTexture(asset, m.occlusion, mesh.submeshOcclusionTextures.at(slot), key + "/occlusion", false);
    m.hasEmissiveMap = bindTexture(asset, m.emissive, mesh.submeshEmissiveTextures.at(slot), key + "/emissive", true);
}

WorldMeshVertex vertex(const models::MeshVertex& v) {
    return {.x=v.position.x, .y=v.position.y, .z=v.position.z, .u=v.uv.x, .v=v.uv.y,
            .r=v.color.r, .g=v.color.g, .b=v.color.b, .a=v.color.a,
            .nx=v.normal.x, .ny=v.normal.y, .nz=v.normal.z,
            .tx=v.tangent.x, .ty=v.tangent.y, .tz=v.tangent.z, .tw=v.tangent.w};
}

} // namespace

bool loadCookedStaticScene(const std::filesystem::path& path, CookedStaticScene& out, std::string* error) {
    try {
        models::MeshData mesh;
        std::uint64_t revision;
        if (!models::loadStaticModelImport(path, mesh, revision, error)) return false;
        if (mesh.submeshIndexCount.empty() || !mesh.skins.empty() || !mesh.animations.empty())
            throw std::runtime_error("Expected a static mesh without skins or animation.");

        auto asset = std::make_shared<GltfSceneAsset>();
        asset->sourcePath = path.generic_string();
        asset->sourceIdentity = "forge/static/" + std::to_string(revision);
        asset->generation = detail::nextGltfSceneAssetGeneration();
        auto& node = asset->nodes.emplace_back();
        node.name = path.stem().string();
        node.meshIndex = 0;
        asset->sceneRoots = {0};
        asset->nodesDefault = {node.local};
        asset->nodeNames = {node.name};
        asset->nodeChildren.resize(1);
        auto& stats = asset->stats;
        stats.nodeCount = 1;
        glm::vec3 minimum(std::numeric_limits<float>::max()), maximum(-minimum);
        constexpr auto unused = std::numeric_limits<std::uint32_t>::max();
        std::vector<std::uint32_t> remap(mesh.vertices.size(), unused);
        std::vector<std::string> slotGeometry;
        slotGeometry.reserve(mesh.submeshIndexCount.size());
        for (std::size_t slot = 0; slot < mesh.submeshIndexCount.size(); ++slot) {
            const auto count = mesh.submeshIndexCount[slot];
            std::uint64_t signature = 14695981039346656037ull;
            const auto mix = [&](float value) {
                signature = (signature ^ std::bit_cast<std::uint32_t>(value)) * 1099511628211ull;
            };
            const std::size_t first = mesh.submeshIndexOffset.at(slot);
            if (first != stats.indexCount || !count || count % 3 || count > mesh.indices.size() - first)
                throw std::runtime_error("Invalid cooked static triangle range.");
            appendMaterial(*asset, mesh, slot);
            auto& part = asset->primitives.emplace_back();
            part.nodeIndex = part.meshIndex = 0;
            part.materialIndex = part.primitiveIndex = static_cast<int>(slot);
            part.geometryKey = asset->sourceIdentity + "/mesh/" + std::to_string(slot);
            part.triangleCount = count / 3;
            part.indices.reserve(count);
            glm::vec3 low(std::numeric_limits<float>::max()), high(-low);
            for (std::size_t i = first; i < first + count; ++i) {
                const auto index = mesh.indices[i];
                auto& local = remap.at(index);
                if (local == unused) {
                    const auto& v = mesh.vertices[index];
                    if (!std::isfinite(v.position.x) || !std::isfinite(v.position.y) || !std::isfinite(v.position.z))
                        throw std::runtime_error("Invalid cooked static position.");
                    low = glm::min(low, v.position);
                    high = glm::max(high, v.position);
                    local = static_cast<std::uint32_t>(part.vertices.size());
                    part.vertices.push_back(vertex(v));
                }
                // Use the triangle stream so a split vertex or different
                // packing in the source buffer does not invalidate the slot.
                const auto& vertexData = part.vertices[local];
                mix(vertexData.x); mix(vertexData.y); mix(vertexData.z);
                mix(vertexData.u); mix(vertexData.v);
                part.indices.push_back(local);
            }
            for (std::size_t i = first; i < first + count; ++i) remap[mesh.indices[i]] = unused;
            part.boundsMin = {low.x, low.y, low.z};
            part.boundsMax = {high.x, high.y, high.z};
            slotGeometry.push_back(std::format("{:016x}", signature));
            part.boundsValid = true;
            minimum = glm::min(minimum, low);
            maximum = glm::max(maximum, high);
            stats.vertexCount += part.vertices.size();
            stats.indexCount += part.indices.size();
        }
        if (stats.indexCount != mesh.indices.size()) throw std::runtime_error("Incomplete cooked static triangle ranges.");
        stats.materialCount = asset->materials.size();
        stats.primitiveCount = asset->primitives.size();
        stats.retainedGeometryBytes = stats.indexCount * sizeof(std::uint32_t) + stats.vertexCount * sizeof(WorldMeshVertex);
        stats.retainedAssetBytes = stats.retainedTextureBytes + stats.retainedGeometryBytes;
        if (!detail::publishGltfSceneDrawPlan(*asset, error)) return false;
        out = {std::move(asset), minimum, maximum, std::move(slotGeometry)};
        return true;
    } catch (const std::exception& ex) {
        if (error) *error = "Cannot prepare cooked static mesh " + path.filename().string() + ". " + ex.what();
        return false;
    }
}

} // namespace engine::render::gltf::scene
