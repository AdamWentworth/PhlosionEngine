#include "QtSceneGizmo.h"

#include "engine/editor/EditorProjectPlugin.h"
#include "engine/render/IRenderBackend.h"

#include <algorithm>
#include <cmath>

namespace engine::editor::qt {
namespace {

constexpr qreal kCenterRadius = 12.0;
constexpr qreal kShaftRadius = 7.0;
constexpr qreal kMinArrowLength = 24.0;
constexpr qreal kMaxArrowLength = 52.0;

qreal cross(QPointF left, QPointF right) {
    return left.x() * right.y() - left.y() * right.x();
}

qreal lengthToEdge(qreal position, qreal direction, qreal extent) {
    if (direction > 0.0) {
        return (extent - position) / direction;
    }
    if (direction < 0.0) {
        return -position / direction;
    }
    return kMaxArrowLength + kShaftRadius;
}

} // namespace

std::optional<QPointF> sceneObjectCenter(const EditorProjectLayoutObject& object, QSize pixels, qreal scale) {
    const auto [x, y] = object.viewportPosition;
    if (!object.stableId || !*object.stableId || !object.viewportVisible
        || !(object.viewportMask & EditorProjectLayoutViewportScene) || scale <= 0.0
        || !(x >= 0 && x < pixels.width() && y >= 0 && y < pixels.height())) {
        return std::nullopt;
    }
    return QPointF(x / scale, y / scale);
}

std::optional<MoveGizmo> MoveGizmo::project(const EditorProjectLayoutObject& object, QSize pixels, qreal scale) {
    const auto center = sceneObjectCenter(object, pixels, scale);
    if (!center || !(object.capabilities & EditorProjectLayoutTranslate)) {
        return std::nullopt;
    }

    MoveGizmo gizmo;
    gizmo.center_ = *center;
    gizmo.pixels_ = pixels;
    gizmo.scale_ = scale;
    for (std::size_t index = 0; index < gizmo.axes_.size(); ++index) {
        const auto& values = object.viewportAxisDirections;
        const QPointF projected(values[index * 2], values[index * 2 + 1]);
        const qreal length = std::hypot(projected.x(), projected.y());
        const qreal units = object.viewportSourceUnitsPerPixel[index] * scale;
        if (!std::isfinite(length) || length <= 1.0e-5 || !std::isfinite(units) || units <= 0.0) {
            continue;
        }
        const auto direction = projected / length;
        // Keep the arrowhead visible when the selected object is near a viewport edge.
        const qreal available = std::min(lengthToEdge(center->x(), direction.x(), pixels.width() / scale),
                                        lengthToEdge(center->y(), direction.y(), pixels.height() / scale));
        auto& axis = gizmo.axes_[index];
        axis = {direction, units, std::min(kMaxArrowLength, available - kShaftRadius)};
        for (std::size_t previous = 0; previous < index; ++previous) {
            const auto& other = gizmo.axes_[previous];
            if (other.length >= kMinArrowLength && QPointF::dotProduct(other.direction, direction) > 0.985) {
                axis.length = 0.0;
                break;
            }
        }
    }
    gizmo.planeDeterminant_ = cross(gizmo.axes_[0].direction, gizmo.axes_[1].direction);
    return gizmo;
}

std::optional<MoveHandle> MoveGizmo::hit(QPointF position) const {
    const auto offset = position - center_;
    const auto distance = std::hypot(offset.x(), offset.y());
    const bool plane = std::abs(planeDeterminant_) > 1.0e-5;
    if (plane && distance <= kCenterRadius) {
        return MoveHandle::Plane;
    }

    std::optional<MoveHandle> result;
    qreal best = kShaftRadius;
    for (std::size_t index = 0; index < axes_.size(); ++index) {
        const auto& axis = axes_[index];
        const auto along = QPointF::dotProduct(offset, axis.direction);
        const auto across = std::abs(cross(offset, axis.direction));
        if (axis.length >= kMinArrowLength && along >= kCenterRadius
            && along <= axis.length + kShaftRadius && across < best) {
            result = static_cast<MoveHandle>(index);
            best = across;
        }
    }
    if (!result && plane && distance <= kScenePickRadius) {
        return MoveHandle::Plane;
    }
    return result;
}

std::array<float, 3> MoveGizmo::translationDelta(MoveHandle handle, QPointF delta) const {
    if (handle == MoveHandle::Plane) {
        const auto position = center_ + delta;
        delta = QPointF(std::clamp(position.x(), 0.0, (pixels_.width() - 1.0) / scale_),
                        std::clamp(position.y(), 0.0, (pixels_.height() - 1.0) / scale_)) - center_;
        return {static_cast<float>(cross(delta, axes_[1].direction) / planeDeterminant_ * axes_[0].unitsPerPixel),
                static_cast<float>(cross(axes_[0].direction, delta) / planeDeterminant_ * axes_[1].unitsPerPixel),
                0.0f};
    }
    std::array<float, 3> translation{};
    const auto index = static_cast<std::size_t>(handle);
    const auto& axis = axes_[index];
    translation[index] = static_cast<float>(QPointF::dotProduct(delta, axis.direction) * axis.unitsPerPixel);
    return translation;
}

void MoveGizmo::draw(IRenderBackend& renderer, std::optional<MoveHandle> active) const {
    constexpr std::array colors{std::array{1.00f, 0.37f, 0.34f}, std::array{0.54f, 0.93f, 0.32f},
                                std::array{0.32f, 0.66f, 1.00f}};
    constexpr std::array outline{0.08f, 0.09f, 0.11f};
    constexpr std::array highlight{1.0f, 0.89f, 0.56f};
    std::array<IRenderBackend::DebugLine, 26> lines;
    std::size_t count = 0;
    const auto line = [&](QPointF start, QPointF end, float width, const std::array<float, 3>& color) {
        lines[count++] = {static_cast<float>(start.x() * scale_), static_cast<float>(start.y() * scale_),
                          static_cast<float>(end.x() * scale_), static_cast<float>(end.y() * scale_),
                          static_cast<float>(width * scale_), color[0], color[1], color[2], 1.0f};
    };
    const auto stroke = [&](QPointF start, QPointF end, const std::array<float, 3>& color) {
        line(start, end, 5.0f, outline);
        line(start, end, 2.5f, color);
    };
    for (std::size_t index = 0; index < axes_.size(); ++index) {
        const auto& axis = axes_[index];
        if (axis.length < kMinArrowLength) {
            continue;
        }
        const auto& color = active == static_cast<MoveHandle>(index) ? highlight : colors[index];
        const auto tip = center_ + axis.direction * axis.length;
        const auto base = tip - axis.direction * 9.0;
        const QPointF wing(-axis.direction.y() * 5.0, axis.direction.x() * 5.0);
        stroke(center_ + axis.direction * 8.0, tip, color);
        stroke(tip, base + wing, color);
        stroke(tip, base - wing, color);
    }
    constexpr std::array corners{QPointF(0, -7), QPointF(7, 0), QPointF(0, 7), QPointF(-7, 0)};
    constexpr std::array neutral{0.96f, 0.96f, 0.96f};
    for (std::size_t index = 0; index < corners.size(); ++index) {
        stroke(center_ + corners[index], center_ + corners[(index + 1) % corners.size()],
               active == MoveHandle::Plane ? highlight : neutral);
    }
    renderer.drawDebugLines(lines.data(), count, pixels_.width(), pixels_.height());
}

} // namespace engine::editor::qt
