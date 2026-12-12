#include "engine/render/LandscapePalette.h"

#include "engine/assets/phlosion/PhlosionResourceContainer.h"
#include "engine/core/AtomicFile.h"
#include "engine/render/WorldTextureQuality.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <charconv>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <stdexcept>
#include <unordered_map>

namespace engine::render {
namespace {
using Json = nlohmann::json;
namespace phrc = engine::assets::phrc;
constexpr phrc::Magic kMagic{'P','H','L','P'};
constexpr phrc::Magic kImage{'R','G','B','A'};
constexpr std::size_t kFileLimit = 260u << 20;
constexpr std::size_t kManifestLimit = 256u << 10;

void require(bool valid, const char* reason) {
    if (!valid) throw std::invalid_argument(reason);
}

std::string key(std::uint64_t hash) {
    std::ostringstream text;
    text << "palette-" << std::hex << std::setw(16) << std::setfill('0') << hash;
    return text.str();
}

Json recordJson(const WorldLayerRecord& layer) {
    return {{"tint",layer.tintOpacity},{"roughness",layer.roughnessRemap},
        {"metalness",layer.metalnessRemap},{"color_mask",layer.colorMaskRemap},
        {"detail",layer.detail},{"micro_offset",layer.microOffset},
        {"normal_offset",layer.layerOffsetNormal},{"maps",layer.textures}};
}

WorldLayerRecord readRecord(const Json& item) {
    return {item.at("tint"),item.at("roughness"),item.at("metalness"),item.at("color_mask"),
        item.at("detail"),item.at("micro_offset"),item.at("normal_offset"),item.at("maps")};
}

// Validate the surface table with the production renderer's validator. The
// temporary mask has one white tile and is never serialized or assigned.
void validateSurfaces(WorldLayerMaterialSet& set) {
    auto& material = set.materials.front();
    material.maskTexture = static_cast<std::uint32_t>(set.textures.size());
    material.masks = {{1,1},{1,1},{4,4},1,{{0,1}},{{0,0}},{0},std::vector<std::uint8_t>(16,255)};
    set.textures.push_back({.identity="palette-validation-mask",
        .mips={{4,4,std::vector<std::uint8_t>(64,255)},{2,2,std::vector<std::uint8_t>(16,255)},
               {1,1,std::vector<std::uint8_t>(4,255)}}});
    (void)packWorldLayerMaterialSet(set);
    set.textures.pop_back();
    material.masks = {};
    material.maskTexture = kWorldLayerNoTexture;
}

void validateName(std::string_view name) {
    require(!name.empty() && name.size() <= 64 &&
        std::ranges::none_of(name, [](unsigned char c) { return c < 32; }),
        "Use a Landscape palette name between 1 and 64 bytes.");
}

void validatePaint(const scene::LandscapeProjectPaint& paint) {
    auto terrain = scene::LandscapeTerrain::make(2,2,{},1);
    terrain.projectPaint = paint;
    terrain.validate();
}

LandscapePalette parse(const std::vector<std::uint8_t>& bytes) {
    phrc::Document doc;
    std::string error;
    if (!phrc::decode(bytes,doc,&error)) throw std::invalid_argument(error);
    require(doc.magic == kMagic && doc.schemaVersion == 1 && doc.dependencies.empty() &&
        doc.manifestJson.size() <= kManifestLimit, "Unsupported Landscape palette.");
    const auto manifest = Json::parse(doc.manifestJson);
    LandscapePalette palette;
    palette.id = key(doc.contentHash);
    palette.name = manifest.at("name").get<std::string>();
    validateName(palette.name);
    auto& paint = palette.paint;
    paint.recipe = palette.id;
    paint.columns = manifest.at("columns").get<int>();
    paint.rows = manifest.at("rows").get<int>();
    require(paint.columns>=2 && paint.rows>=2 &&
        paint.columns<=scene::LandscapeProjectPaint::maxSamples &&
        paint.rows<=scene::LandscapeProjectPaint::maxSamples, "Invalid Landscape palette resolution.");
    const auto& layers = manifest.at("layers");
    require(layers.is_array() && !layers.empty() && layers.size()<=scene::kLandscapeTargetLimit,
        "Invalid Landscape palette layer count.");
    const auto& textures = manifest.at("textures");
    require(textures.is_array() && textures.size()==doc.chunks.size() &&
        !textures.empty() && textures.size()<kWorldLayerTextureLimit, "Invalid Landscape palette texture count.");
    auto set = std::make_shared<WorldLayerMaterialSet>();
    set->identity = palette.id;
    auto& material = set->materials.emplace_back();
    material.terrain = true;
    const auto& profile = manifest.at("profile");
    material.tiling.fill(profile.at("tiling").get<float>());
    material.normalStrength = profile.at("normal_strength").get<float>();
    material.normalGradient = profile.at("normal_gradient").get<std::array<float,2>>();
    material.microGradient = profile.at("micro_gradient").get<std::array<float,2>>();
    material.terrainDistanceFade = profile.at("distance_fade").get<bool>();
    const auto weights = static_cast<std::size_t>(paint.columns)*paint.rows;
    for (const auto& layer : layers) {
        const auto index = paint.layers.size();
        paint.layers.push_back({.id=layer.at("id"),.name=layer.at("name"),
            .material="palette/"+palette.id+"/"+std::to_string(index),
            .blend=layer.at("microblend").get<bool>()?scene::LandscapeBlend::Height:scene::LandscapeBlend::Weight,
            .overlay=layer.at("overlay"),.scale=layer.at("scale"),.tint=layer.at("tint"),
            .weights=std::vector<std::uint8_t>(index?weights:0)});
        material.layers.push_back(readRecord(layer.at("surface")));
    }
    validatePaint(paint);
    for (std::size_t i=0;i<textures.size();++i) {
        auto& texture = set->textures.emplace_back();
        const auto& chunk = doc.chunks[i];
        require(chunk.type==kImage,"Unexpected Landscape palette payload.");
        const auto& image = textures.at(i);
        texture.srgb = image.at("srgb").get<bool>();
        texture.identity = palette.id+"/"+std::to_string(i);
        const auto& mips = image.at("mips");
        require(mips.is_array() && !mips.empty() && mips.size()<=15,"Invalid Landscape palette mip count.");
        std::size_t offset = 0;
        for (const auto& mip : mips) {
            const auto size = mip.get<std::array<std::uint32_t,2>>();
            require(size[0] && size[1] && size[0]<=16384 && size[1]<=16384,"Invalid Landscape palette dimensions.");
            const auto length = static_cast<std::size_t>(size[0])*size[1]*4;
            require(length<=chunk.bytes.size()-offset,"Truncated Landscape palette image.");
            const auto first = chunk.bytes.begin()+offset;
            texture.mips.push_back({size[0],size[1],{first,first+length}});
            offset += length;
        }
        require(offset==chunk.bytes.size(),"Unexpected trailing Landscape palette image data.");
    }
    validateSurfaces(*set);
    palette.surfaces = std::move(set);
    return palette;
}

std::vector<std::uint8_t> read(const std::filesystem::path& path) {
    std::ifstream file(path,std::ios::binary|std::ios::ate);
    const auto size = file.tellg();
    require(size>0 && static_cast<std::uint64_t>(size)<=kFileLimit,"Landscape palette missing or exceeds its file budget.");
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(size));
    file.seekg(0);
    require(bool(file.read(reinterpret_cast<char*>(bytes.data()),size)),"Could not read Landscape palette.");
    return bytes;
}

void save(const std::filesystem::path& path, const std::vector<std::uint8_t>& bytes) {
    require(path.extension()==kLandscapePaletteExtension,"Use the .phlandscape file extension.");
    require(engine::files::atomicWrite(std::filesystem::absolute(path),bytes),"Could not save Landscape palette.");
}
} // namespace

WorldLayerMaterialSet assembleLandscapeSurfaces(std::span<const LandscapeSurfaceSource> sources) {
    require(!sources.empty() && bool(sources.front().set),"Assign a material to the Landscape base.");
    const auto& base = sources.front().set->materials.at(sources.front().material);
    WorldLayerMaterialSet result;
    auto& profile = result.materials.emplace_back();
    profile.terrain = true;
    profile.normalStrength = base.normalStrength;
    profile.normalGradient = base.normalGradient;
    profile.microGradient = base.microGradient;
    profile.terrainDistanceFade = base.terrainDistanceFade;
    profile.tiling.fill(base.tiling.front());
    std::unordered_map<std::string,std::uint32_t> mapped;
    for (const auto& source : sources) {
        if (!source.set) continue;
        const auto& material = source.set->materials.at(source.material);
        require(material.terrain,"Landscape layers need terrain surfaces.");
        auto layer = material.layers.at(source.layer);
        const auto map = [&](std::uint32_t index) {
            const auto& image = source.set->textures.at(index);
            const auto [entry,added] = mapped.try_emplace(image.identity,static_cast<std::uint32_t>(result.textures.size()));
            if (added) result.textures.push_back({.identity=image.identity,.srgb=image.srgb,
                .source=std::shared_ptr<const WorldLayerTexture>(source.set,&image)});
            return entry->second;
        };
        const auto pair = [&](std::uint32_t value) { return map(value&65535u)|(map(value>>16u)<<16u); };
        layer.textures[0] = map(layer.textures[0]);
        layer.textures[1] = pair(layer.textures[1]);
        layer.textures[2] = pair(layer.textures[2]);
        profile.layers.push_back(layer);
    }
    return result;
}

std::string landscapePaletteId(std::string_view surfaceId) {
    constexpr std::string_view prefix = "palette/";
    if (!surfaceId.starts_with(prefix)) return {};
    surfaceId.remove_prefix(prefix.size());
    const auto slash = surfaceId.find('/');
    if (slash!=24 || !surfaceId.starts_with("palette-")) return {};
    const auto hash = surfaceId.substr(8,16);
    if (!std::ranges::all_of(hash,[](char c) { return (c>='0'&&c<='9')||(c>='a'&&c<='f'); })) return {};
    if (landscapePaletteLayer(surfaceId)>=scene::kLandscapeTargetLimit) return {};
    return std::string(surfaceId.substr(0,slash));
}

std::size_t landscapePaletteLayer(std::string_view surfaceId) {
    const auto slash = surfaceId.rfind('/');
    if (slash==std::string_view::npos) return scene::kLandscapeTargetLimit;
    surfaceId.remove_prefix(slash+1);
    unsigned index = 0;
    const auto [end,error] = std::from_chars(surfaceId.data(),surfaceId.data()+surfaceId.size(),index);
    return error==std::errc{} && end==surfaceId.data()+surfaceId.size()?index:scene::kLandscapeTargetLimit;
}

LandscapePalette readLandscapePalette(const std::filesystem::path& path) {
    return parse(read(path));
}

static std::vector<std::uint8_t> encodePalette(std::string_view name,
    const scene::LandscapeProjectPaint& paint, std::span<const LandscapeSurfaceSource> sources) {
    validateName(name);
    validatePaint(paint);
    require(sources.size()==paint.layers.size() &&
        std::ranges::all_of(sources,[](const auto& source) { return bool(source.set); }),
        "Assign a surface to every Landscape target before exporting.");
    auto set = assembleLandscapeSurfaces(sources);
    set.identity = "landscape-palette-export";
    validateSurfaces(set);
    const auto& material = set.materials.front();
    Json layers = Json::array(), textures = Json::array();
    for (std::size_t i=0;i<paint.layers.size();++i) {
        const auto& target = paint.layers[i];
        layers.push_back({{"id",target.id},{"name",target.name},{"scale",target.scale},{"tint",target.tint},
            {"overlay",target.overlay},{"microblend",target.blend==scene::LandscapeBlend::Height},
            {"surface",recordJson(material.layers[i])}});
    }
    phrc::Document doc;
    doc.magic = kMagic;
    for (const auto& texture : set.textures) {
        Json mips = Json::array();
        auto& chunk = doc.chunks.emplace_back();
        chunk.type = kImage;
        for (const auto& image : texture.levels()) {
            mips.push_back({image.width,image.height});
            chunk.bytes.insert(chunk.bytes.end(),image.rgba.begin(),image.rgba.end());
        }
        textures.push_back({{"mips",std::move(mips)},{"srgb",texture.srgb}});
    }
    doc.manifestJson = Json{{"name",name},{"columns",paint.columns},{"rows",paint.rows},
        {"profile",{{"tiling",material.tiling.front()},{"normal_strength",material.normalStrength},
            {"normal_gradient",material.normalGradient},{"micro_gradient",material.microGradient},
            {"distance_fade",material.terrainDistanceFade}}},
        {"layers",std::move(layers)},{"textures",std::move(textures)}}.dump();
    std::vector<std::uint8_t> bytes;
    std::string error;
    if (!phrc::encode(doc,bytes,&error)) throw std::runtime_error(error);
    return bytes;
}

std::string writeLandscapePalette(const std::filesystem::path& path, std::string_view name,
    const scene::LandscapeProjectPaint& paint, std::span<const LandscapeSurfaceSource> sources) {
    const auto bytes=encodePalette(name,paint,sources);
    save(path,bytes);
    phrc::ManifestInspection info;
    std::string error;
    if (!phrc::inspectFileManifest(path,info,&error)) throw std::runtime_error(error);
    return key(info.contentHash);
}

std::string saveLandscapePalette(const std::filesystem::path& library, std::string_view name,
    const scene::LandscapeProjectPaint& paint, std::span<const LandscapeSurfaceSource> sources) {
    const auto bytes=encodePalette(name,paint,sources);
    const auto palette=parse(bytes);
    const auto path=library/(palette.id+std::string(kLandscapePaletteExtension));
    if (!std::filesystem::exists(path) || read(path)!=bytes) save(path,bytes);
    return palette.id;
}

LandscapePalette importLandscapePalette(const std::filesystem::path& file,
    const std::filesystem::path& projectLibrary) {
    const auto bytes = read(file);
    auto palette = parse(bytes);
    const auto target = projectLibrary/(palette.id+std::string(kLandscapePaletteExtension));
    if (!std::filesystem::exists(target) || read(target)!=bytes) save(target,bytes);
    return palette;
}

LandscapeSurfaceSource makeLandscapeSurface(std::string_view name,
    const std::array<LandscapePaletteImage,4>& maps) {
    validateName(name);
    require(!maps.front().rgba.empty(),"Choose an albedo image for the Landscape surface.");
    const std::array<std::array<std::uint8_t,4>,5> fallback{{
        {255,255,255,255},{128,128,255,255},{232,232,232,255},{128,128,255,255},{0,0,0,255}}};
    auto set = std::make_shared<WorldLayerMaterialSet>();
    set->identity = "authored-landscape-surface";
    auto& material = set->materials.emplace_back();
    material.terrain = true;
    material.normalStrength = 1.f;
    auto& layer = material.layers.emplace_back();
    layer.textures = {3,0u|(1u<<16u),2u|(4u<<16u),0};
    layer.detail[3] = maps[3].rgba.empty()?0.f:1.f;
    for (std::size_t i=0;i<fallback.size();++i) {
        auto image = i<maps.size()?maps[i]:LandscapePaletteImage{};
        if (image.rgba.empty()) image = {1,1,fallback[i]};
        require(image.width>0 && image.height>0 && image.width<=2048 && image.height<=2048 &&
            image.rgba.size()==static_cast<std::size_t>(image.width)*image.height*4,
            "Landscape surface images may be up to 2048 x 2048 RGBA pixels.");
        auto& texture = set->textures.emplace_back();
        texture.srgb = i==0;
        texture.identity = "authored-surface/"+std::to_string(i)+"/"+
            std::to_string(image.width)+"x"+std::to_string(image.height)+"/"+
            std::to_string(phrc::contentHash64(image.rgba.data(),image.rgba.size()));
        for (auto& mip : texture_quality::buildRgbaMipChain(image.rgba.data(),image.width,image.height,10497,10497,texture.srgb))
            texture.mips.push_back({static_cast<std::uint32_t>(mip.width),static_cast<std::uint32_t>(mip.height),
                std::move(mip.rgba)});
    }
    validateSurfaces(*set);
    return {std::move(set),0,0};
}

} // namespace engine::render
