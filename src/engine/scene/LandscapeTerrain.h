#pragma once

#include <glm/glm.hpp>

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace engine::scene {

inline constexpr std::size_t kLandscapeTargetLimit = 16;

enum class LandscapeTool { Raise, Lower, Smooth, Flatten, Sand, Gravel, SmoothWeights,
    PaintBase, PaintLayerOne, PaintLayerTwo, EraseLayerOne, EraseLayerTwo,
    ProjectPaint = 32, ProjectErase = 48, ProjectSmooth = 64 };

constexpr LandscapeTool landscapeTargetTool(LandscapeTool action, std::size_t target) {
    return static_cast<LandscapeTool>(static_cast<int>(action) + static_cast<int>(target));
}

constexpr bool landscapePaintTool(LandscapeTool tool) {
    return (tool >= LandscapeTool::Sand && tool <= LandscapeTool::EraseLayerTwo) ||
        (tool >= LandscapeTool::ProjectPaint && tool < landscapeTargetTool(LandscapeTool::ProjectSmooth, kLandscapeTargetLimit));
}

struct LandscapeBrush {
    LandscapeTool tool = LandscapeTool::Raise;
    float radius = 3;
    float strength = .35f;
};

enum class LandscapeBlend { Weight, Height };

struct LandscapePaintLayer {
    static constexpr int tileSize = 64;
    std::string name;
    std::array<int, 3> color;
    std::vector<std::uint8_t> albedo, relief;
    bool operator==(const LandscapePaintLayer&) const = default;
};

struct LandscapeSurface {
    std::array<int, 3> sandRgb{161, 122, 83};
    std::array<int, 3> gravelRgb{91, 95, 100};
    float roughness = .91f;
    LandscapeBlend blend = LandscapeBlend::Weight;
    bool custom = false;
    std::array<LandscapePaintLayer, 2> layers{{{"Base", {163, 163, 163}, {}, {}},
                                               {"Overlay", {106, 106, 106}, {}, {}}}};
    bool operator==(const LandscapeSurface&) const = default;
};

struct LandscapeMaterialChoice {
    const char* id;
    const char* name;
};

struct LandscapeProjectLayer {
    std::string id, name, material;
    LandscapeBlend blend = LandscapeBlend::Weight;
    bool overlay = false;
    float scale = 1;
    std::array<int, 3> tint{255, 255, 255};
    // The first target uses the remainder after the other targets are sampled.
    std::vector<std::uint8_t> weights;
    bool operator==(const LandscapeProjectLayer&) const = default;
};

struct LandscapeProjectPaint {
    static constexpr int maxSamples = 257;
    bool active = true;
    std::string recipe;
    int columns = 0, rows = 0;
    std::vector<LandscapeProjectLayer> layers;

    static LandscapeProjectPaint make(int columns, int rows);
    float coverage(std::size_t layer, glm::vec2 uv) const;
    bool fill(std::size_t layer, bool erase);
    bool operator==(const LandscapeProjectPaint&) const = default;
};

struct LandscapeTerrain {
    static constexpr int maxSamples = 129;
    int columns = 0, rows = 0;
    glm::vec3 origin{};
    float spacing = 1;
    std::vector<float> heights;
    std::vector<std::uint8_t> gravel;
    LandscapeSurface surface;
    bool hasPaintMaterial = false;
    std::optional<LandscapeProjectPaint> projectPaint;

    bool paintsProjectMaterials() const {
        return hasPaintMaterial && projectPaint && projectPaint->active;
    }
    bool operator==(const LandscapeTerrain&) const = default;

    static LandscapeTerrain make(int columns, int rows, glm::vec3 origin, float spacing,
                                 std::span<const float> heights = {});
    void validate() const;
    glm::vec3 vertex(int x, int z) const;
    glm::vec3 upperCorner() const;

    // Returns the height of the same triangle used by rendering and collision.
    std::optional<float> heightAt(glm::vec2 world) const;
    std::optional<glm::vec3> hit(glm::vec3 start, glm::vec3 end) const;
    float gravelAt(glm::vec2 world) const;
    float projectWeightAt(std::size_t overlay, glm::vec2 world) const;
    bool canPaint(LandscapeTool) const;
    bool dab(glm::vec2 world, const LandscapeBrush&, float flattenHeight);
    // Grid triangles have upward-facing winding.
    std::vector<std::uint32_t> indices() const;
private:
    std::size_t index(int x, int z) const;
    float weightAt(std::span<const std::uint8_t> samples, glm::vec2 world) const;
};

} // namespace engine::scene
