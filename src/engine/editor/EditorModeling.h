#pragma once

#include "engine/editor/EditorLandscape.h"

#include <cmath>
#include <optional>

namespace engine::editor {

enum class EditorModelingShape { Block, Platform, Road, Wall, Ramp };

struct EditorModelingBrush {
    EditorModelingShape shape = EditorModelingShape::Block;
    float grid = .5f;
    float base = .05f;
    float height = 1.f;
    bool solid = true;
};

struct EditorModelingFootprint {
    glm::vec2 minimum, maximum;
    glm::vec3 dimensions;
    float yaw = 0;
};

inline std::optional<EditorModelingFootprint> modelingFootprint(
    glm::vec2 first, glm::vec2 last, const EditorModelingBrush& brush) {
    if (!std::isfinite(brush.grid) || brush.grid < .1f || brush.grid > 8.f ||
        !std::isfinite(brush.base) || brush.base < -40.f || brush.base > 60.f ||
        !std::isfinite(brush.height) || brush.height < .05f || brush.height > 30.f ||
        !std::isfinite(first.x) || !std::isfinite(first.y) || !std::isfinite(last.x) || !std::isfinite(last.y))
        return {};

    const auto firstCell = glm::floor(first / brush.grid) * brush.grid;
    auto lastCell = glm::floor(last / brush.grid) * brush.grid;
    const auto travel = lastCell - firstCell;
    const bool alongX = std::abs(travel.x) > std::abs(travel.y);
    if (brush.shape == EditorModelingShape::Wall) lastCell[alongX ? 1 : 0] = firstCell[alongX ? 1 : 0];
    EditorModelingFootprint result{};
    result.minimum = glm::min(firstCell, lastCell);
    result.maximum = glm::max(firstCell, lastCell) + glm::vec2(brush.grid);
    const auto size = result.maximum - result.minimum;
    if (size.x > 60.f || size.y > 60.f || result.minimum.x < -150.f || result.minimum.y < -150.f ||
        result.maximum.x > 150.f || result.maximum.y > 150.f) return {};
    result.dimensions = {size.x, brush.height, size.y};
    if (brush.shape == EditorModelingShape::Ramp) {
        if (alongX) {
            result.yaw = travel.x > 0 ? 90.f : -90.f;
            result.dimensions = {size.y, brush.height, size.x};
        } else if (travel.y < 0) result.yaw = 180.f;
    }
    return result;
}

struct EditorModelingStroke {
    EditorLandscapeStrokePhase phase = EditorLandscapeStrokePhase::Hover;
    EditorSceneAssetDrop pixel;
    EditorModelingBrush brush;
};

struct EditorModelingTools {
    bool (*available)(const IEditorProjectRuntime*) = nullptr;
    bool (*stroke)(IEditorProjectRuntime*, const EditorModelingStroke*, std::string* created, std::string* error) = nullptr;
};

inline constexpr char kEditorModelingToolsSymbol[] = "phlosionEditorModelingToolsV1";
using EditorModelingToolsFn = const EditorModelingTools* (*)();

} // namespace engine::editor
