#pragma once

#include <glm/glm.hpp>

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace engine::scene {

enum class LandscapeTool { Raise, Lower, Smooth, Flatten, Sand, Gravel };

constexpr bool landscapePaintTool(LandscapeTool tool) {
    return tool == LandscapeTool::Sand || tool == LandscapeTool::Gravel;
}

struct LandscapeBrush {
    LandscapeTool tool = LandscapeTool::Raise;
    float radius = 3;
    float strength = .35f;
};

struct LandscapeSurface {
    std::array<int, 3> sandRgb{161, 122, 83};
    std::array<int, 3> gravelRgb{91, 95, 100};
    float roughness = .91f;
    bool operator==(const LandscapeSurface&) const = default;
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
    bool dab(glm::vec2 world, const LandscapeBrush&, float flattenHeight);
    // Grid triangles have upward-facing winding.
    std::vector<std::uint32_t> indices() const;
private:
    std::size_t index(int x, int z) const;
};

} // namespace engine::scene
