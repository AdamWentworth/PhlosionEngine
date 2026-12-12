#pragma once

#include "engine/render/WorldLayeredMaterial.h"
#include "engine/scene/LandscapeTerrain.h"

#include <filesystem>

namespace engine::render {

struct LandscapeSurfaceSource {
    std::shared_ptr<const WorldLayerMaterialSet> set;
    std::size_t material = 0;
    std::size_t layer = 0;
};

// The base establishes terrain sampling parameters. Unassigned inputs may be
// omitted for live previews. This table never owns level-local mask data.
WorldLayerMaterialSet assembleLandscapeSurfaces(std::span<const LandscapeSurfaceSource>);

struct LandscapePalette {
    std::string id;
    std::string name;
    scene::LandscapeProjectPaint paint;
    std::shared_ptr<const WorldLayerMaterialSet> surfaces;
};

inline constexpr std::string_view kLandscapePaletteExtension = ".phlandscape";

std::string landscapePaletteId(std::string_view surfaceId);
std::size_t landscapePaletteLayer(std::string_view surfaceId);
LandscapePalette readLandscapePalette(const std::filesystem::path&);
std::string writeLandscapePalette(const std::filesystem::path&, std::string_view name,
    const scene::LandscapeProjectPaint&, std::span<const LandscapeSurfaceSource>);
std::string saveLandscapePalette(const std::filesystem::path& projectLibrary, std::string_view name,
    const scene::LandscapeProjectPaint&, std::span<const LandscapeSurfaceSource>);
LandscapePalette importLandscapePalette(const std::filesystem::path& file,
    const std::filesystem::path& projectLibrary);

struct LandscapePaletteImage {
    int width = 0, height = 0;
    std::span<const std::uint8_t> rgba;
};
LandscapeSurfaceSource makeLandscapeSurface(std::string_view name,
    const std::array<LandscapePaletteImage, 4>& maps);

} // namespace engine::render
