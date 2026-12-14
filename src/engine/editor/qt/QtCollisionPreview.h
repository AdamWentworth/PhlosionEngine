#pragma once

#include "engine/editor/EditorCollisionPreview.h"
#include "engine/render/IRenderBackendDebug.h"

#include <algorithm>
#include <cmath>
#include <QSize>

namespace engine::editor::qt {

// Clip in homogeneous space before perspective division. A selected wall
// or trigger often extends behind the camera when inspecting a doorway.
inline bool clipCollisionEdge(glm::vec4& a, glm::vec4& b) {
    for (int i = 0; i < 3; ++i) {
        for (const float sign : {-1.0f, 1.0f}) {
            const float da = a.w + sign * a[i], db = b.w + sign * b[i];
            if (!std::isfinite(da) || !std::isfinite(db) || (da < 0 && db < 0)) return false;
            if (da < 0) a = glm::mix(a, b, da / (da - db));
            else if (db < 0) b = glm::mix(b, a, db / (db - da));
        }
    }
    return a.w > 0.000001f && b.w > 0.000001f;
}

inline std::vector<IRenderBackendDebug::DebugLine> collisionLines(const CollisionPreview& preview, QSize pixels, float scale) {
    std::vector<IRenderBackendDebug::DebugLine> lines;
    if (pixels.isEmpty() || !std::isfinite(scale) || scale <= 0) return lines;
    const auto project = [pixels](glm::vec4 p) {
        return glm::vec2((1 + p.x / p.w) * pixels.width() * .5f, (1 - p.y / p.w) * pixels.height() * .5f);
    };
    const bool detail = preview.edges.size() > 256;
    for (const auto& edge : preview.edges) {
        auto a = preview.clipFromWorld * glm::vec4(edge.a, 1);
        auto b = preview.clipFromWorld * glm::vec4(edge.b, 1);
        if (!clipCollisionEdge(a, b)) continue;
        const auto u = project(a), v = project(b);
        if (glm::dot(v - u, v - u) < .25f) continue;
        const auto color = edge.kind == CollisionEdgeKind::Trigger ? glm::vec3(.92f, .54f, 1) :
                           edge.kind == CollisionEdgeKind::Travel ? glm::vec3(1, .68f, .17f) : glm::vec3(.17f, .96f, .93f);
        lines.push_back({u.x, u.y, v.x, v.y, (detail ? 1.0f : 2.0f) * scale, color.r, color.g, color.b, 1});
    }
    if (!detail) {
        const auto count = lines.size();
        lines.resize(2 * count);
        for (std::size_t i = 0; i < count; ++i) {
            auto& stroke = lines[i];
            lines[i + count] = stroke;
            stroke.thickness += 2 * scale;
            stroke.r = stroke.g = stroke.b = .08f;
        }
    }
    return lines;
}

} // namespace engine::editor::qt
