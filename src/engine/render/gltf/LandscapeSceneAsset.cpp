#include "LandscapeSceneAsset.h"
#include "GltfSceneAsset.h"
#include "GltfSceneDrawPlan.h"
#include "PrimitiveSceneAssets.h"
#include "engine/scene/LandscapeTerrain.h"

#include <algorithm>
#include <bit>
#include <ranges>
#include <cmath>
#include <stdexcept>
#include <unordered_map>

namespace engine::render::gltf::scene {
namespace {

float grain(unsigned x, unsigned z) {
    unsigned value = x * 0x45d9f3bu + z * 0x27d4eb2du;
    value ^= value >> 16;
    value *= 0x45d9f3bu;
    return float(value & 255u) / 255.f;
}

std::size_t tilePixel(glm::vec2 world) {
    using engine::scene::LandscapePaintLayer;
    constexpr int edge = LandscapePaintLayer::tileSize;
    const auto uv = glm::fract(world / 4.f);
    const int x = std::min(static_cast<int>(uv.x * edge), edge - 1);
    const int y = std::min(static_cast<int>(uv.y * edge), edge - 1);
    return static_cast<std::size_t>(y * edge + x);
}

GltfSceneTexture paintMap(const engine::scene::LandscapeTerrain& terrain, const std::string& key) {
    constexpr int edge = 256;
    GltfSceneTexture map;
    map.width = map.height = edge;
    map.key = map.cacheKey = key;
    map.authored = true;
    map.wrapS = map.wrapT = 33071; // Clamp the blended texture at the landscape boundary.
    map.rgba.resize(edge * edge * 4);
    const auto max = terrain.upperCorner();
    const auto rgb = [](const std::array<int, 3>& channels) {
        return glm::vec3(float(channels[0]), float(channels[1]), float(channels[2]));
    };
    const auto sandBase = rgb(terrain.surface.sandRgb);
    const auto gravelBase = rgb(terrain.surface.gravelRgb);
    for (int z = 0; z < edge; ++z) for (int x = 0; x < edge; ++x) {
        const glm::vec2 position{std::lerp(terrain.origin.x, max.x, (x + .5f) / edge),
                                 std::lerp(terrain.origin.z, max.z, (z + .5f) / edge)};
        const float grit = grain(x, z);
        auto base = sandBase + (13.f * grit);
        auto overlay = gravelBase + (grit > .68f ? 35.f * grit : -13.f * grit);
        float baseHeight = .5f + .15f * (grain(x + 31, z) - .5f);
        float overlayHeight = grit;
        if (terrain.surface.custom) {
            const auto tile = tilePixel(position);
            const auto albedo = [&](const auto& layer) {
                const auto i = tile * 3;
                return layer.albedo.empty() ? rgb(layer.color)
                    : glm::vec3(layer.albedo[i], layer.albedo[i + 1], layer.albedo[i + 2]) * rgb(layer.color) / 255.f;
            };
            const auto height = [tile](const auto& layer) {
                return layer.relief.empty() ? .5f : layer.relief[tile] / 255.f;
            };
            base = albedo(terrain.surface.layers[0]);
            overlay = albedo(terrain.surface.layers[1]);
            baseHeight = height(terrain.surface.layers[0]);
            overlayHeight = height(terrain.surface.layers[1]);
        }
        float weight = terrain.gravelAt(position);
        if (terrain.surface.blend == engine::scene::LandscapeBlend::Height) {
            weight = std::clamp(weight + (overlayHeight - baseHeight) * 2.f * weight * (1.f - weight), 0.f, 1.f);
        }
        const auto color = glm::clamp(glm::mix(base, overlay, weight), glm::vec3(0), glm::vec3(255));
        const auto offset = (z * edge + x) * 4;
        for (int channel = 0; channel < 3; ++channel) map.rgba[offset + channel] = static_cast<std::uint8_t>(color[channel]);
        map.rgba[offset + 3] = 255;
    }
    return map;
}

constexpr unsigned kMaskTileEdge = 64;

std::shared_ptr<const WorldLayerMaterialSet> projectMaterial(
    const engine::scene::LandscapeTerrain& terrain, const LandscapeProjectMaterialSource& source,
    const std::string& identity) {
    const auto& paint = *terrain.projectPaint;
    if (source.layers.size() != paint.layers.size() || !source.layers.front().set)
        throw std::invalid_argument("Landscape paint requires a terrain base material.");
    std::vector<std::size_t> slots;
    std::vector<LandscapeSurfaceSource> ordered;
    for (bool overlay : {false, true})
        for (std::size_t i = 0; i < paint.layers.size(); ++i)
            if (source.layers[i].set && paint.layers[i].overlay == overlay) {
                slots.push_back(i);
                ordered.push_back(source.layers[i]);
            }
    auto set = std::make_shared<WorldLayerMaterialSet>(assembleLandscapeSurfaces(ordered));
    set->identity = identity;
    auto& material = set->materials.front();
    for (std::size_t i = 0; i < slots.size(); ++i) {
        const auto& settings = paint.layers[slots[i]];
        auto& layer = material.layers[i];
        if (settings.blend == engine::scene::LandscapeBlend::Weight) {
            layer.detail[2] = 1.f;
            layer.detail[3] = 0.f;
        }
        for (std::size_t c = 0; c < settings.tint.size(); ++c)
            layer.tintOpacity[c] *= static_cast<float>(settings.tint[c]) / 255.f;
        layer.detail[0] *= settings.scale;
        layer.detail[1] *= settings.scale;
    }
    if (source.geometryGroup) set->sharedTextureCount = static_cast<unsigned>(set->textures.size());

    auto& masks = material.masks;
    constexpr unsigned pitch = kMaskTileEdge + 2;
    const auto width = std::bit_ceil(std::max(kMaskTileEdge, static_cast<unsigned>(paint.columns-1)));
    const auto height = std::bit_ceil(std::max(kMaskTileEdge, static_cast<unsigned>(paint.rows-1)));
    masks.tileSize = kMaskTileEdge;
    masks.highResolution = {width, height};
    masks.lowResolution = {kMaskTileEdge, kMaskTileEdge};
    masks.low.emplace_back();
    const auto pixels = static_cast<std::size_t>(width) * height;
    std::vector<std::vector<std::uint8_t>> coverage(slots.size() - 1, std::vector<std::uint8_t>(pixels));
    // The shader consumes coverage by priority. Convert normalized ground and
    // the ordered overlays into coverage shares for that same evaluator.
    const bool hasGroundBlend = std::ranges::any_of(slots | std::views::drop(1),
        [&](auto slot){return !paint.layers[slot].overlay;});
    std::array<float, engine::scene::kLandscapeTargetLimit> values{};
    for (unsigned y = 0; y < height; ++y) for (unsigned x = 0; x < width; ++x) {
        const glm::vec2 uv(float(x)/float(width-1), 1.f-float(y)/float(height-1));
        float ground = 0, overlay = 0;
        for (std::size_t i = 1; i < slots.size(); ++i) {
            const auto slot = slots[i];
            values[i] = paint.coverage(slot, uv);
            (paint.layers[slot].overlay ? overlay : ground) += values[i];
        }
        const auto scale = hasGroundBlend ? std::max(0.f, 1.f-overlay)/std::max(1.f,ground) : 1.f;
        for (std::size_t i = 1; i < slots.size(); ++i) {
            const float amount = paint.layers[slots[i]].overlay ? values[i] : values[i]*scale;
            coverage[i-1][static_cast<std::size_t>(y)*width+x]=static_cast<std::uint8_t>(std::lround(amount*255.f));
        }
    }
    using MaskTile = std::array<std::uint8_t, pitch*pitch>;
    std::vector<MaskTile> tiles(1);
    tiles.front().fill(255);
    for (unsigned oy=0; oy<height; oy+=kMaskTileEdge) for (unsigned ox=0; ox<width; ox+=kMaskTileEdge) {
        WorldLayerMaskTile tile{static_cast<unsigned>(masks.records.size()), 1};
        masks.records.push_back(0);
        for (std::size_t i=0; i<coverage.size(); ++i) {
            MaskTile pixelsWithBorder;
            bool occupied=false;
            for (unsigned y=0;y<pitch;++y) for (unsigned x=0;x<pitch;++x) {
                const auto sx=std::clamp(ox+x,1u,width)-1u;
                const auto sy=std::clamp(oy+y,1u,height)-1u;
                const auto v=coverage[i][static_cast<std::size_t>(sy)*width+sx];
                pixelsWithBorder[y*pitch+x]=v;
                occupied|=v!=0;
            }
            if (!occupied) continue;
            tile.layers|=1u<<(i+1);
            masks.records.push_back(static_cast<unsigned>(tiles.size()));
            tiles.push_back(pixelsWithBorder);
        }
        masks.high.push_back(tile);
    }
    const auto side=static_cast<unsigned>(std::ceil(std::sqrt(static_cast<double>(tiles.size()))));
    const auto atlasWidth=std::bit_ceil(side*pitch);
    const auto across=atlasWidth/pitch;
    const auto atlasHeight=std::bit_ceil(static_cast<unsigned>((tiles.size()+across-1)/across)*pitch);
    masks.atlasExtent={atlasWidth,atlasHeight};
    masks.atlas.resize(static_cast<std::size_t>(atlasWidth)*atlasHeight);
    for (std::size_t tile=0;tile<tiles.size();++tile) {
        const auto dx=(tile%across)*pitch;
        const auto dy=(tile/across)*pitch;
        for (unsigned y=0;y<pitch;++y)
            std::copy_n(tiles[tile].data()+y*pitch,pitch,masks.atlas.data()+(dy+y)*atlasWidth+dx);
    }
    for (auto& record : masks.records) record=(record%across)|((record/across)<<10);
    material.maskTexture = static_cast<unsigned>(set->textures.size());
    auto& map = set->textures.emplace_back();
    map.identity = identity + "/paint-weights";
    auto& full = map.mips.emplace_back(WorldLayerTextureMip{atlasWidth, atlasHeight,
        std::vector<std::uint8_t>(masks.atlas.size()*4)});
    for (std::size_t i = 0; i < masks.atlas.size(); ++i) {
        std::fill_n(full.rgba.data() + 4 * i, 3, masks.atlas[i]);
        full.rgba[4 * i + 3] = 255;
    }
    // Both renderers sample the coverage atlas explicitly at level zero.
    for (auto w = atlasWidth, h = atlasHeight; w > 1 || h > 1;) {
        w = std::max(1u, w / 2u);
        h = std::max(1u, h / 2u);
        map.mips.push_back({w, h, std::vector<std::uint8_t>(static_cast<std::size_t>(w)*h*4)});
    }
    return set;
}

} // namespace

std::shared_ptr<const GltfSceneAsset> makeLandscapeSceneAsset(
    const engine::scene::LandscapeTerrain& terrain, const LandscapeProjectMaterialSource* source) {
    terrain.validate();
    auto asset = std::make_shared<GltfSceneAsset>();
    asset->sourcePath = "Landscape";
    asset->generation = detail::nextGltfSceneAssetGeneration();
    asset->sourceIdentity = "phlosion-landscape/" + std::to_string(asset->generation);

    auto& material = asset->materials.emplace_back();
    material.bindKey = asset->sourceIdentity + "/material";
    material.metallicFactor = 0;
    const bool project = terrain.paintsProjectMaterials();
    if (project && !terrain.projectPaint->layers.front().material.empty()) {
        if (!source) throw std::invalid_argument("Landscape project material inputs are missing.");
        asset->layeredMaterials = projectMaterial(terrain, *source, asset->sourceIdentity);
        if (source->geometryGroup) material.bindKey = "landscape/material/" + std::to_string(source->geometryGroup);
        material.name = "Project Landscape Materials";
        material.layeredMaterialIndex = 1;
    } else if (terrain.hasPaintMaterial && !project) {
        material.name = terrain.surface.custom ? "Custom Landscape Paint" : "Landscape Sand and Gravel";
        material.hasBaseColorMap = true;
        material.baseColor = paintMap(terrain, asset->sourceIdentity + "/color");
        material.roughnessFactor = terrain.surface.roughness;
    } else {
        material.name = "Blockout";
        material.baseColorFactor = kBlockoutBaseColor;
        material.roughnessFactor = kBlockoutRoughness;
    }

    auto& node = asset->nodes.emplace_back();
    node.name = "Landscape";
    node.meshIndex = 0;
    asset->sceneRoots = {0};
    asset->nodesDefault = {node.local};
    asset->nodeNames = {node.name};
    asset->nodeChildren.resize(1);

    auto& mesh = asset->primitives.emplace_back();
    mesh.nodeIndex = mesh.meshIndex = mesh.primitiveIndex = mesh.materialIndex = 0;
    mesh.geometryKey = asset->layeredMaterials && source->geometryGroup
        ? "landscape/geometry/" + std::to_string(source->geometryGroup) : asset->sourceIdentity + "/geometry";
    mesh.indices = terrain.indices();
    mesh.vertices.reserve(terrain.heights.size());
    for (int z = 0; z < terrain.rows; ++z) for (int x = 0; x < terrain.columns; ++x) {
        const auto position = terrain.vertex(x, z);
        const auto tangent = glm::normalize(terrain.vertex(std::min(x + 1, terrain.columns - 1), z) -
                                            terrain.vertex(std::max(x - 1, 0), z));
        const auto across = terrain.vertex(x, std::min(z + 1, terrain.rows - 1)) - terrain.vertex(x, std::max(z - 1, 0));
        const auto normal = glm::normalize(glm::cross(across, tangent));
        auto& vertex = mesh.vertices.emplace_back();
        vertex.x = position.x;
        vertex.y = position.y;
        vertex.z = position.z;
        vertex.u = float(x) / (terrain.columns - 1);
        vertex.v = float(z) / (terrain.rows - 1);
        if (asset->layeredMaterials) {
            // The mask sampler wraps. Keep the four outer vertices at texel centres.
            const auto& size = asset->layeredMaterials->materials.front().masks.highResolution;
            vertex.u = (vertex.u * float(size[0]-1) + .5f) / float(size[0]);
            vertex.v = (vertex.v * float(size[1]-1) + .5f) / float(size[1]);
        }
        vertex.nx = normal.x;
        vertex.ny = normal.y;
        vertex.nz = normal.z;
        vertex.tx = tangent.x;
        vertex.ty = tangent.y;
        vertex.tz = tangent.z;
        vertex.tw = -1;
    }
    const auto elevations = std::ranges::minmax_element(terrain.heights);
    const auto high = terrain.upperCorner();
    mesh.boundsMin = {terrain.origin.x, terrain.origin.y + *elevations.min, terrain.origin.z};
    mesh.boundsMax = {high.x, terrain.origin.y + *elevations.max, high.z};
    mesh.boundsValid = true;
    mesh.triangleCount = mesh.indices.size() / 3;
    asset->stats = {.nodeCount=1, .primitiveCount=1, .vertexCount=mesh.vertices.size(),
        .indexCount=mesh.indices.size(), .materialCount=1,
        .textureCount=asset->layeredMaterials ? asset->layeredMaterials->textures.size() : material.hasBaseColorMap ? 1u : 0u};

    std::string error;
    if (!detail::publishGltfSceneDrawPlan(*asset, &error)) throw std::runtime_error(error);
    return asset;
}

} // namespace engine::render::gltf::scene
