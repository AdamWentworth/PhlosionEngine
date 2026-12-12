#include "LandscapeTerrain.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <unordered_set>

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
                            std::vector<std::uint8_t>(sampleCount), {}, false, {}};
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
    if (surface.blend != LandscapeBlend::Weight && surface.blend != LandscapeBlend::Height) {
        throw std::invalid_argument("Unknown Landscape blend.");
    }
    if (surface.layers[0].name == surface.layers[1].name) {
        throw std::invalid_argument("Landscape target layers need distinct names.");
    }
    if (projectPaint) {
        const auto& paint = *projectPaint;
        const auto validText = [](const std::string& text, std::size_t max) {
            return text.size() <= max && std::ranges::none_of(text, [](unsigned char c) { return c < 32; });
        };
        if (paint.columns < 2 || paint.rows < 2 || paint.columns > LandscapeProjectPaint::maxSamples ||
            paint.rows > LandscapeProjectPaint::maxSamples || !validText(paint.recipe, 96) ||
            paint.layers.empty() || paint.layers.size() > kLandscapeTargetLimit || paint.layers.front().overlay) {
            throw std::invalid_argument("Invalid Landscape material stack or coverage resolution.");
        }
        const auto coverageCount = static_cast<std::size_t>(paint.columns) * paint.rows;
        std::unordered_set<std::string> ids;
        for (std::size_t i = 0; i < paint.layers.size(); ++i) {
            const auto& layer = paint.layers[i];
            if (layer.id.empty() || !validText(layer.id, 96) || !ids.insert(layer.id).second ||
                layer.name.empty() || !validText(layer.name, 64) || !validText(layer.material, 96) ||
                !std::ranges::all_of(layer.tint, validChannel) || !(layer.scale >= .125f && layer.scale <= 8.f) ||
                (layer.blend != LandscapeBlend::Weight && layer.blend != LandscapeBlend::Height) ||
                layer.weights.size() != (i == 0 ? 0 : coverageCount)) {
                throw std::invalid_argument("Invalid Landscape target layer or coverage data.");
            }
        }
    }
    constexpr std::size_t pixels = LandscapePaintLayer::tileSize * LandscapePaintLayer::tileSize;
    for (const auto& layer : surface.layers) {
        if (layer.name.empty() || layer.name.size() > 64 ||
            std::ranges::any_of(layer.name, [](unsigned char c) { return c < 32; }) ||
            !std::ranges::all_of(layer.color, validChannel) ||
            (!layer.albedo.empty() && layer.albedo.size() != 3 * pixels) ||
            (!layer.relief.empty() && layer.relief.size() != pixels)) {
            throw std::invalid_argument("Invalid Landscape target layer or image tile.");
        }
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
    return weightAt(gravel, world);
}

LandscapeProjectPaint LandscapeProjectPaint::make(int columns, int rows) {
    LandscapeProjectPaint paint;
    paint.columns = columns;
    paint.rows = rows;
    paint.layers.push_back({.id="base", .name="Base"});
    return paint;
}

float LandscapeProjectPaint::coverage(std::size_t layer, glm::vec2 uv) const {
    const auto& weights = layers.at(layer).weights;
    if (layer == 0) return 1;
    const auto grid = glm::clamp(uv, glm::vec2(0), glm::vec2(1)) * glm::vec2(columns - 1, rows - 1);
    const auto [x, z, u, v] = cellAt(grid, columns, rows);
    const auto at = [&](int x, int z) { return float(weights[static_cast<std::size_t>(z) * columns + x]); };
    return std::lerp(std::lerp(at(x, z), at(x + 1, z), u),
                     std::lerp(at(x, z + 1), at(x + 1, z + 1), u), v) / 255.f;
}

bool LandscapeProjectPaint::fill(std::size_t target, bool erase) {
    if (target >= layers.size() || layers.front().material.empty() || layers[target].material.empty() ||
        (target == 0 && erase)) return false;
    auto& selected = layers[target];
    if (!erase && !selected.overlay) {
        for (auto& layer : layers)
            if (!layer.overlay) std::ranges::fill(layer.weights, std::uint8_t{});
    }
    std::ranges::fill(selected.weights, static_cast<std::uint8_t>(erase ? 0 : 255));
    return true;
}

float LandscapeTerrain::projectWeightAt(std::size_t overlay, glm::vec2 world) const {
    const glm::vec2 minimum(origin.x, origin.z);
    const auto corner = upperCorner();
    return projectPaint.value().coverage(overlay + 1,
        (world - minimum) / (glm::vec2(corner.x, corner.z) - minimum));
}

float LandscapeTerrain::weightAt(std::span<const std::uint8_t> samples, glm::vec2 world) const {
    const auto grid = glm::clamp((world - glm::vec2(origin.x, origin.z)) / spacing,
        glm::vec2(0), glm::vec2(columns - 1, rows - 1));
    const auto [x, z, u, v] = cellAt(grid, columns, rows);
    return std::lerp(std::lerp(float(samples[index(x, z)]), float(samples[index(x + 1, z)]), u),
                     std::lerp(float(samples[index(x, z + 1)]), float(samples[index(x + 1, z + 1)]), u), v) / 255.f;
}

namespace {

struct ProjectStroke {
    LandscapeTool action;
    std::size_t target;
};

std::optional<ProjectStroke> projectStroke(LandscapeTool tool) {
    switch (tool) {
    case LandscapeTool::PaintBase: return ProjectStroke{LandscapeTool::ProjectPaint, 0};
    case LandscapeTool::PaintLayerOne: return ProjectStroke{LandscapeTool::ProjectPaint, 1};
    case LandscapeTool::PaintLayerTwo: return ProjectStroke{LandscapeTool::ProjectPaint, 2};
    case LandscapeTool::EraseLayerOne: return ProjectStroke{LandscapeTool::ProjectErase, 1};
    case LandscapeTool::EraseLayerTwo: return ProjectStroke{LandscapeTool::ProjectErase, 2};
    default: break;
    }
    for (auto action : {LandscapeTool::ProjectPaint, LandscapeTool::ProjectErase, LandscapeTool::ProjectSmooth}) {
        if (tool >= action && tool < landscapeTargetTool(action, kLandscapeTargetLimit))
            return ProjectStroke{action, static_cast<std::size_t>(static_cast<int>(tool) - static_cast<int>(action))};
    }
    return {};
}

bool dabProject(LandscapeProjectPaint& paint, glm::vec2 world, glm::vec2 origin, glm::vec2 extent,
                const LandscapeBrush& brush) {
    const auto counts = glm::vec2(paint.columns - 1, paint.rows - 1);
    const auto grid = (world - origin) / extent * counts;
    const auto reach = brush.radius / extent * counts;
    const auto low = glm::ivec2(glm::max(glm::floor(grid - reach), glm::vec2(0)));
    const auto high = glm::ivec2(glm::min(glm::ceil(grid + reach), counts));
    const auto at = [&](int x, int z) { return static_cast<std::size_t>(z) * paint.columns + x; };
    const auto operation = projectStroke(brush.tool);
    const bool smoothAll = brush.tool == LandscapeTool::SmoothWeights;
    const bool smoothing = smoothAll || operation->action == LandscapeTool::ProjectSmooth;
    const auto original = smoothing ? paint.layers : std::vector<LandscapeProjectLayer>{};
    bool changed = false;
    for (int z = low.y; z <= high.y; ++z) for (int x = low.x; x <= high.x; ++x) {
        const float d = glm::length((grid - glm::vec2(x, z)) / reach);
        if (d >= 1) continue;
        const float amount = std::min(brush.strength * (1 - d * d * (3 - 2 * d)), 1.f);
        const auto offset = at(x, z);
        for (std::size_t i = 1; i < paint.layers.size(); ++i) {
            auto& layer = paint.layers[i];
            if (layer.material.empty()) continue;
            auto& value = layer.weights[offset];
            float target = 0;
            if (smoothing) {
                if (!smoothAll && operation->target != i) continue;
                const auto& samples = original[i].weights;
                target = .25f * (samples[at(std::max(x-1,0),z)] + samples[at(std::min(x+1,paint.columns-1),z)] +
                    samples[at(x,std::max(z-1,0))] + samples[at(x,std::min(z+1,paint.rows-1))]);
            } else if (operation->target == i) {
                target = operation->action == LandscapeTool::ProjectPaint ? 255.f : 0.f;
            } else if (operation->action != LandscapeTool::ProjectPaint || layer.overlay ||
                       paint.layers[operation->target].overlay) {
                continue;
            }
            const auto adjusted = static_cast<std::uint8_t>(std::lround(std::lerp(float(value), target, amount)));
            changed |= adjusted != value;
            value = adjusted;
        }
    }
    return changed;
}

} // namespace

bool LandscapeTerrain::canPaint(LandscapeTool tool) const {
    if (!hasPaintMaterial || !landscapePaintTool(tool)) return false;
    if (!paintsProjectMaterials()) return tool <= LandscapeTool::SmoothWeights;
    const auto& layers = projectPaint->layers;
    if (layers.empty() || layers.front().material.empty()) return false;
    if (tool == LandscapeTool::SmoothWeights) return true;
    const auto stroke = projectStroke(tool);
    return stroke && stroke->target < layers.size() && !layers[stroke->target].material.empty() &&
        (stroke->target != 0 || stroke->action == LandscapeTool::ProjectPaint);
}

bool LandscapeTerrain::dab(glm::vec2 world, const LandscapeBrush& brush, float flattenHeight) {
    if ((landscapePaintTool(brush.tool) && !canPaint(brush.tool)) || !heightAt(world) ||
        !std::isfinite(brush.radius) || brush.radius < .25f || brush.radius > 64 ||
        !std::isfinite(brush.strength) || brush.strength < .01f || brush.strength > 2 ||
        !std::isfinite(flattenHeight)) return false;
    if (paintsProjectMaterials() && landscapePaintTool(brush.tool)) {
        const glm::vec2 minimum(origin.x, origin.z);
        const auto corner = upperCorner();
        return dabProject(*projectPaint, world, minimum, glm::vec2(corner.x, corner.z) - minimum, brush);
    }
    const auto grid = (world - glm::vec2(origin.x, origin.z)) / spacing;
    const float reach = brush.radius / spacing;
    const int lowX = std::max(0, static_cast<int>(std::floor(grid.x - reach)));
    const int highX = std::min(columns - 1, static_cast<int>(std::ceil(grid.x + reach)));
    const int lowZ = std::max(0, static_cast<int>(std::floor(grid.y - reach)));
    const int highZ = std::min(rows - 1, static_cast<int>(std::ceil(grid.y + reach)));
    const bool smooth = brush.tool == LandscapeTool::Smooth;
    const auto original = smooth ? heights : std::vector<float>{};
    const bool smoothingWeights = brush.tool == LandscapeTool::SmoothWeights;
    const auto originalWeights = smoothingWeights ? gravel : std::vector<std::uint8_t>{};
    const auto averageWeight = [&](const auto& weights, int x, int z) {
        return (weights[index(std::max(x - 1, 0), z)] + weights[index(std::min(x + 1, columns - 1), z)] +
                weights[index(x, std::max(z - 1, 0))] + weights[index(x, std::min(z + 1, rows - 1))]) * .25f;
    };
    bool changed = false;
    for (int z = lowZ; z <= highZ; ++z) for (int x = lowX; x <= highX; ++x) {
        const float distance = glm::length(grid - glm::vec2(x, z)) / reach;
        if (distance >= 1) continue;
        const float falloff = 1 - distance * distance * (3 - 2 * distance);
        const float amount = falloff * brush.strength;
        const auto offset = index(x, z);
        if (landscapePaintTool(brush.tool)) {
            const auto adjust = [&](std::uint8_t& value, float target) {
                const auto adjusted = static_cast<std::uint8_t>(std::lround(
                    std::lerp(float(value), target, std::min(amount, 1.f))));
                changed |= adjusted != value;
                value = adjusted;
            };
            adjust(gravel[offset], smoothingWeights ? averageWeight(originalWeights, x, z) :
                brush.tool == LandscapeTool::Gravel ? 255.f : 0.f);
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
