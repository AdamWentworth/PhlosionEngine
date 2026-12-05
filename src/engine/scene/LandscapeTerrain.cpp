#include "LandscapeTerrain.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace engine::scene {
namespace {

constexpr float minHeight = -256.f;
constexpr float maxHeight = 256.f;

bool finite(glm::vec3 v) {
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}

void validateGrid(int columns, int rows, glm::vec3 origin, float spacing) {
    if (columns < 2 || columns > LandscapeTerrain::maxSamples ||
        rows < 2 || rows > LandscapeTerrain::maxSamples) {
        throw std::invalid_argument("Landscape dimensions must be between 2 and 129 samples per side.");
    }
    if (!finite(origin) || glm::any(glm::greaterThan(glm::abs(origin), glm::vec3(4096))) ||
        !std::isfinite(spacing) || spacing < .25f || spacing > 16.f) {
        throw std::invalid_argument("Choose a finite landscape origin and a sample spacing from 0.25 to 16 metres.");
    }
}

std::optional<float> triangleHit(glm::vec3 start, glm::vec3 ray, glm::vec3 a, glm::vec3 b, glm::vec3 c) {
    const auto ab = b - a, ac = c - a;
    const auto p = glm::cross(ray, ac);
    const auto determinant = glm::dot(ab, p);
    if (std::abs(determinant) < 1e-8f) return {};
    const auto s = start - a;
    const float u = glm::dot(s, p) / determinant;
    if (u < 0 || u > 1) return {};
    const auto q = glm::cross(s, ab);
    const float v = glm::dot(ray, q) / determinant;
    if (v < 0 || u + v > 1) return {};
    const float t = glm::dot(ac, q) / determinant;
    return t >= 0 && t <= 1 ? std::optional{t} : std::nullopt;
}

struct Cell {
    int x, z;
    float u, v;
};

Cell cellAt(glm::vec2 grid, int columns, int rows) {
    const int x = std::min(static_cast<int>(grid.x), columns - 2);
    const int z = std::min(static_cast<int>(grid.y), rows - 2);
    return {x, z, grid.x - x, grid.y - z};
}

} // namespace

LandscapeTerrain LandscapeTerrain::make(int columns, int rows, glm::vec3 origin, float spacing,
                                        std::span<const float> elevations) {
    validateGrid(columns, rows, origin, spacing);
    const auto sampleCount = static_cast<std::size_t>(columns) * rows;
    if (!elevations.empty() && elevations.size() != sampleCount) {
        throw std::invalid_argument("The heightmap sample count must match the landscape grid.");
    }
    LandscapeTerrain result{columns, rows, origin, spacing, std::vector<float>(sampleCount),
                            std::vector<std::uint8_t>(sampleCount), {}};
    if (!elevations.empty()) std::ranges::copy(elevations, result.heights.begin());
    result.validate();
    return result;
}

void LandscapeTerrain::validate() const {
    validateGrid(columns, rows, origin, spacing);
    const auto sampleCount = static_cast<std::size_t>(columns) * rows;
    if (heights.size() != sampleCount || gravel.size() != sampleCount ||
        !std::ranges::all_of(heights, [](float h) { return h >= minHeight && h <= maxHeight; })) {
        throw std::invalid_argument("Landscape samples are incomplete or outside the supported height range.");
    }
    const auto validChannel = [](int value) { return value >= 0 && value <= 255; };
    if (!std::ranges::all_of(surface.sandRgb, validChannel) ||
        !std::ranges::all_of(surface.gravelRgb, validChannel) ||
        !(surface.roughness >= .05f && surface.roughness <= 1.0f)) {
        throw std::invalid_argument("Landscape colors require RGB channels from 0 to 255 and roughness from .05 to 1.");
    }
}

std::size_t LandscapeTerrain::index(int x, int z) const {
    return static_cast<std::size_t>(z) * columns + x;
}

glm::vec3 LandscapeTerrain::vertex(int x, int z) const {
    return origin + glm::vec3(x * spacing, heights[index(x, z)], z * spacing);
}

glm::vec3 LandscapeTerrain::upperCorner() const {
    return origin + glm::vec3((columns - 1) * spacing, 0, (rows - 1) * spacing);
}

std::optional<float> LandscapeTerrain::heightAt(glm::vec2 world) const {
    const auto grid = (world - glm::vec2(origin.x, origin.z)) / spacing;
    if (!std::isfinite(grid.x) || !std::isfinite(grid.y) ||
        grid.x < 0 || grid.y < 0 || grid.x > columns - 1 || grid.y > rows - 1) return {};
    const auto [x, z, u, v] = cellAt(grid, columns, rows);
    if (u + v <= 1) {
        return origin.y + heights[index(x, z)] * (1 - u - v) +
            heights[index(x + 1, z)] * u + heights[index(x, z + 1)] * v;
    }
    return origin.y + heights[index(x + 1, z + 1)] * (u + v - 1) +
        heights[index(x + 1, z)] * (1 - v) + heights[index(x, z + 1)] * (1 - u);
}

std::optional<glm::vec3> LandscapeTerrain::hit(glm::vec3 start, glm::vec3 end) const {
    if (!finite(start) || !finite(end)) return {};
    const auto ray = end - start;
    const auto corner = upperCorner();
    float lo = 0, hi = 1;
    for (const int axis : {0, 2}) {
        if (std::abs(ray[axis]) < 1e-8f) {
            if (start[axis] < origin[axis] || start[axis] > corner[axis]) return {};
            continue;
        }
        const float a = (origin[axis] - start[axis]) / ray[axis];
        const float b = (corner[axis] - start[axis]) / ray[axis];
        lo = std::max(lo, std::min(a, b));
        hi = std::min(hi, std::max(a, b));
        if (lo > hi) return {};
    }
    const auto a = (start + lo * ray - origin) / spacing;
    const auto b = (start + hi * ray - origin) / spacing;
    const int lowX = std::clamp(static_cast<int>(std::floor(std::min(a.x, b.x))), 0, columns - 2);
    const int highX = std::clamp(static_cast<int>(std::floor(std::max(a.x, b.x))), 0, columns - 2);
    const int lowZ = std::clamp(static_cast<int>(std::floor(std::min(a.z, b.z))), 0, rows - 2);
    const int highZ = std::clamp(static_cast<int>(std::floor(std::max(a.z, b.z))), 0, rows - 2);
    float nearest = std::numeric_limits<float>::infinity();
    for (int z = lowZ; z <= highZ; ++z) for (int x = lowX; x <= highX; ++x) {
        const auto p = vertex(x, z), q = vertex(x + 1, z);
        const auto r = vertex(x, z + 1), s = vertex(x + 1, z + 1);
        if (const auto t = triangleHit(start, ray, p, r, q)) nearest = std::min(nearest, *t);
        if (const auto t = triangleHit(start, ray, q, r, s)) nearest = std::min(nearest, *t);
    }
    return std::isfinite(nearest) ? std::optional{start + nearest * ray} : std::nullopt;
}

float LandscapeTerrain::gravelAt(glm::vec2 world) const {
    const auto grid = glm::clamp((world - glm::vec2(origin.x, origin.z)) / spacing,
        glm::vec2(0), glm::vec2(columns - 1, rows - 1));
    const auto [x, z, u, v] = cellAt(grid, columns, rows);
    return std::lerp(std::lerp(float(gravel[index(x, z)]), float(gravel[index(x + 1, z)]), u),
                     std::lerp(float(gravel[index(x, z + 1)]), float(gravel[index(x + 1, z + 1)]), u), v) / 255.f;
}

bool LandscapeTerrain::dab(glm::vec2 world, const LandscapeBrush& brush, float flattenHeight) {
    if ((!hasPaintMaterial && landscapePaintTool(brush.tool)) || !heightAt(world) || !std::isfinite(brush.radius) || brush.radius < .25f || brush.radius > 64 ||
        !std::isfinite(brush.strength) || brush.strength < .01f || brush.strength > 2 ||
        !std::isfinite(flattenHeight)) return false;
    const auto grid = (world - glm::vec2(origin.x, origin.z)) / spacing;
    const float reach = brush.radius / spacing;
    const int lowX = std::max(0, static_cast<int>(std::floor(grid.x - reach)));
    const int highX = std::min(columns - 1, static_cast<int>(std::ceil(grid.x + reach)));
    const int lowZ = std::max(0, static_cast<int>(std::floor(grid.y - reach)));
    const int highZ = std::min(rows - 1, static_cast<int>(std::ceil(grid.y + reach)));
    const bool smooth = brush.tool == LandscapeTool::Smooth;
    const auto original = smooth ? heights : std::vector<float>{};
    bool changed = false;
    for (int z = lowZ; z <= highZ; ++z) for (int x = lowX; x <= highX; ++x) {
        const float distance = glm::length(grid - glm::vec2(x, z)) / reach;
        if (distance >= 1) continue;
        const float falloff = 1 - distance * distance * (3 - 2 * distance);
        const float amount = falloff * brush.strength;
        const auto offset = index(x, z);
        if (brush.tool == LandscapeTool::Sand || brush.tool == LandscapeTool::Gravel) {
            auto& value = gravel[offset];
            const auto target = brush.tool == LandscapeTool::Gravel ? 255.f : 0.f;
            const auto adjusted = static_cast<std::uint8_t>(std::lround(std::lerp(float(value), target, std::min(amount, 1.f))));
            changed |= adjusted != value;
            value = adjusted;
            continue;
        }
        auto& height = heights[offset];
        float adjusted = height;
        switch (brush.tool) {
        case LandscapeTool::Raise: adjusted += amount; break;
        case LandscapeTool::Lower: adjusted -= amount; break;
        case LandscapeTool::Flatten: adjusted = std::lerp(height, flattenHeight - origin.y, std::min(amount, 1.f)); break;
        case LandscapeTool::Smooth: {
            const float average = (original[index(std::max(x - 1, 0), z)] + original[index(std::min(x + 1, columns - 1), z)] +
                original[index(x, std::max(z - 1, 0))] + original[index(x, std::min(z + 1, rows - 1))]) * .25f;
            adjusted = std::lerp(height, average, std::min(amount, 1.f));
            break;
        }
        default: break;
        }
        adjusted = std::clamp(adjusted, minHeight, maxHeight);
        changed |= adjusted != height;
        height = adjusted;
    }
    return changed;
}

std::vector<std::uint32_t> LandscapeTerrain::indices() const {
    std::vector<std::uint32_t> result;
    result.reserve(static_cast<std::size_t>(columns - 1) * (rows - 1) * 6);
    for (int z = 0; z < rows - 1; ++z) for (int x = 0; x < columns - 1; ++x) {
        const auto a = static_cast<std::uint32_t>(index(x, z));
        const auto b = a + 1, c = a + columns, d = c + 1;
        result.insert(result.end(), {a, c, b, b, c, d});
    }
    return result;
}

} // namespace engine::scene
