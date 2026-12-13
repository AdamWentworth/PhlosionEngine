#include "QtSceneGizmo.h"

#include "engine/editor/EditorProjectPlugin.h"
#include "engine/editor/EditorSceneTransforms.h"
#include "engine/render/IRenderBackend.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>

namespace engine::editor::qt {
namespace {

constexpr qreal kCenterRadius = 12.0;
constexpr qreal kShaftRadius = 7.0;
constexpr qreal kMinArrowLength = 24.0;
constexpr qreal kMaxArrowLength = 52.0;
constexpr std::size_t kRingSegments = 48;

const auto kCircle = [] {
    std::array<QPointF, kRingSegments> points;
    for (std::size_t index = 0; index < points.size(); ++index) {
        const qreal angle = index * 2.0 * std::numbers::pi_v<qreal> / points.size();
        points[index] = QPointF(std::cos(angle), std::sin(angle));
    }
    return points;
}();

qreal cross(QPointF left, QPointF right) {
    return left.x() * right.y() - left.y() * right.x();
}

QPointF perpendicular(QPointF point) {
    return {-point.y(), point.x()};
}

qreal distanceToSegment(QPointF point, QPointF start, QPointF end) {
    const auto segment = end - start;
    const auto progress = std::clamp(QPointF::dotProduct(point - start, segment)
                                    / QPointF::dotProduct(segment, segment), 0.0, 1.0);
    const auto offset = point - (start + segment * progress);
    return std::hypot(offset.x(), offset.y());
}

qreal snapped(qreal value, qreal step) {
    return std::isfinite(step) && step > 0.0 ? std::round(value / step) * step : value;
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
        || !(object.viewportMask & EditorProjectLayoutViewportScene) || !std::isfinite(scale) || scale <= 0.0
        || !(x >= 0 && x < pixels.width() && y >= 0 && y < pixels.height())) {
        return std::nullopt;
    }
    return QPointF(x / scale, y / scale);
}

EditorProjectLayoutObject groupMoveHandle(std::span<const EditorProjectLayoutObject> objects, QSize pixels, qreal scale) {
    EditorProjectLayoutObject handle{.capabilities = 0};
    if (objects.size() < 2) return handle;
    const auto& first = objects.front();
    constexpr auto locks = EditorProjectLayoutLockTranslationX | EditorProjectLayoutLockTranslationY |
                           EditorProjectLayoutLockTranslationZ;
    std::uint32_t capabilities = EditorProjectLayoutTranslate;
    QPointF sum;
    int visible = 0;
    for (const auto& object : objects) {
        if (!(object.capabilities & EditorProjectLayoutTranslate) || object.useGridTranslationEditor ||
            !object.coordinateSystem || !*object.coordinateSystem || std::string_view(object.coordinateSystem) != first.coordinateSystem ||
            object.translationSnap != first.translationSnap || object.fineTranslationSnap != first.fineTranslationSnap) return handle;
        capabilities |= object.capabilities & locks;
        if (const auto center = sceneObjectCenter(object, pixels, scale)) {
            sum += *center;
            ++visible;
        }
    }
    if (!visible || (capabilities & locks) == locks) return handle;
    const auto center = sum / visible;
    // Use the projection of the nearest member rather than averaging axis directions across depths.
    auto nearest = std::numeric_limits<qreal>::max();
    for (const auto& object : objects) {
        if (const auto point = sceneObjectCenter(object, pixels, scale)) {
            const auto delta = *point - center;
            const auto distance = QPointF::dotProduct(delta, delta);
            if (distance < nearest) {
                nearest = distance;
                handle.viewportAxisDirections = object.viewportAxisDirections;
                handle.viewportSourceUnitsPerPixel = object.viewportSourceUnitsPerPixel;
            }
        }
    }
    handle.stableId = "selection";
    handle.capabilities = capabilities;
    handle.translationSnap = first.translationSnap;
    handle.fineTranslationSnap = first.fineTranslationSnap;
    handle.viewportPosition = {static_cast<float>(center.x() * scale), static_cast<float>(center.y() * scale)};
    handle.viewportVisible = true;
    return handle;
}

bool offsetSelection(std::span<SceneTransformEdit> edits, const std::array<float, 3>& offset) {
    bool changed = false;
    for (auto& edit : edits) {
        for (std::size_t axis = 0; axis < offset.size(); ++axis) {
            const float position = edit.before.transform.translation[axis] + offset[axis];
            changed |= edit.after.translation[axis] != position;
            edit.after.translation[axis] = position;
        }
    }
    return changed;
}

std::uint32_t transformCapability(TransformTool tool) {
    switch (tool) {
    case TransformTool::Move: return EditorProjectLayoutTranslate;
    case TransformTool::Rotate: return EditorProjectLayoutRotate;
    case TransformTool::Scale: return EditorProjectLayoutScale;
    }
    return 0u;
}

std::optional<TransformGizmo> TransformGizmo::project(const EditorProjectLayoutObject& object,
                                                      TransformTool tool, QSize pixels, qreal scale) {
    const auto center = sceneObjectCenter(object, pixels, scale);
    if (!center || !(object.capabilities & transformCapability(tool))) {
        return std::nullopt;
    }

    TransformGizmo gizmo;
    gizmo.tool_ = tool;
    gizmo.center_ = *center;
    gizmo.pixels_ = pixels;
    gizmo.scale_ = scale;
    for (std::size_t index = 0; index < gizmo.axes_.size(); ++index) {
        if (tool == TransformTool::Move && !editorProjectLayoutCanTranslateAxis(object.capabilities, index)) {
            continue;
        }
        const auto& values = object.viewportAxisDirections;
        const QPointF projected(values[index * 2], values[index * 2 + 1]);
        const qreal length = std::hypot(projected.x(), projected.y());
        const qreal units = object.viewportSourceUnitsPerPixel[index] * scale;
        if (!std::isfinite(length) || length <= 1.0e-5
            || (tool == TransformTool::Move && (!std::isfinite(units) || units <= 0.0))) {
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
    if (tool == TransformTool::Move) {
        constexpr std::array planes{std::array<std::size_t, 2>{0, 1},
                                     std::array<std::size_t, 2>{0, 2},
                                     std::array<std::size_t, 2>{1, 2}};
        for (const auto& plane : planes) {
            const auto determinant = cross(gizmo.axes_[plane[0]].direction, gizmo.axes_[plane[1]].direction);
            if (std::abs(determinant) > 1.0e-5) {
                gizmo.planeAxes_ = plane;
                gizmo.planeDeterminant_ = determinant;
                break;
            }
        }
    }
    if (tool == TransformTool::Rotate) {
        for (std::size_t axis = 0; axis < gizmo.rings_.size(); ++axis) {
            const auto first = gizmo.axes_[(axis + 1) % 3].direction;
            const auto second = gizmo.axes_[(axis + 2) % 3].direction;
            const qreal det = cross(first, second);
            const qreal radius = 40.0 + 13.0 * axis;
            const auto major = !first.isNull() ? first : !second.isNull() ? perpendicular(second) : QPointF(1, 0);
            // Keep edge-on rings wide enough to click and drag.
            const qreal aspect = std::clamp(std::abs(det), 0.32, 1.0);
            const qreal sign = det > 0.0 ? 1.0 : -1.0;
            gizmo.rings_[axis] = {major * radius, perpendicular(major) * (radius * aspect * sign)};
        }
    }
    return gizmo;
}

std::optional<TransformHandle> TransformGizmo::hit(QPointF position) const {
    const auto offset = position - center_;
    const auto distance = std::hypot(offset.x(), offset.y());
    const bool centerHandle = tool_ == TransformTool::Scale ||
        (tool_ == TransformTool::Move && std::abs(planeDeterminant_) > 1.0e-5);
    if (centerHandle && distance <= kCenterRadius) {
        return TransformHandle::Center;
    }

    std::optional<TransformHandle> result;
    qreal best = kShaftRadius;
    if (tool_ == TransformTool::Rotate) {
        for (std::size_t index = 0; index < rings_.size(); ++index) {
            const auto& ring = rings_[index];
            auto previous = ring.major;
            for (std::size_t segment = 1; segment <= kCircle.size(); ++segment) {
                const auto point = kCircle[segment % kCircle.size()];
                const auto next = ring.major * point.x() + ring.minor * point.y();
                const auto segmentDistance = distanceToSegment(offset, previous, next);
                if (segmentDistance < best) {
                    result = static_cast<TransformHandle>(index);
                    best = segmentDistance;
                }
                previous = next;
            }
        }
        return result;
    }
    for (std::size_t index = 0; index < axes_.size(); ++index) {
        const auto& axis = axes_[index];
        const auto along = QPointF::dotProduct(offset, axis.direction);
        const auto across = std::abs(cross(offset, axis.direction));
        if (axis.length >= kMinArrowLength && along >= kCenterRadius
            && along <= axis.length + kShaftRadius && across < best) {
            result = static_cast<TransformHandle>(index);
            best = across;
        }
    }
    if (!result && tool_ == TransformTool::Move && centerHandle && distance <= kScenePickRadius) {
        return TransformHandle::Center;
    }
    return result;
}

std::array<qreal, 3> TransformGizmo::moveDelta(TransformHandle handle, QPointF delta) const {
    if (delta.isNull()) {
        return {};
    }
    std::array<qreal, 3> translation{};
    if (handle == TransformHandle::Center) {
        if (planeDeterminant_ == 0.0) {
            return translation;
        }
        const auto position = center_ + delta;
        delta = QPointF(std::clamp(position.x(), 0.0, (pixels_.width() - 1.0) / scale_),
                        std::clamp(position.y(), 0.0, (pixels_.height() - 1.0) / scale_)) - center_;
        const auto [first, second] = planeAxes_;
        translation[first] = cross(delta, axes_[second].direction) / planeDeterminant_ * axes_[first].unitsPerPixel;
        translation[second] = cross(axes_[first].direction, delta) / planeDeterminant_ * axes_[second].unitsPerPixel;
        return translation;
    }
    const auto index = static_cast<std::size_t>(handle);
    const auto& axis = axes_[index];
    translation[index] = QPointF::dotProduct(delta, axis.direction) * axis.unitsPerPixel;
    return translation;
}

std::optional<qreal> TransformGizmo::ringAngle(TransformHandle handle, QPointF position) const {
    const auto offset = position - center_;
    if (std::hypot(offset.x(), offset.y()) < 5.0) {
        return std::nullopt;
    }
    const auto& ring = rings_[static_cast<std::size_t>(handle)];
    const auto x = QPointF::dotProduct(offset, ring.major) / QPointF::dotProduct(ring.major, ring.major);
    const auto y = QPointF::dotProduct(offset, ring.minor) / QPointF::dotProduct(ring.minor, ring.minor);
    return std::atan2(y, x) * 180.0 / std::numbers::pi_v<qreal>;
}

TransformGizmo::Drag TransformGizmo::beginDrag(TransformHandle handle, QPointF position) const {
    return {handle, position, tool_ == TransformTool::Rotate ? ringAngle(handle, position) : std::nullopt};
}

void TransformGizmo::apply(Drag& drag, QPointF position, bool snap, const EditorProjectLayoutObject& object,
                           SceneTransform& edit) const {
    constexpr qreal limit = std::numeric_limits<float>::max();
    const auto delta = position - drag.start;
    const auto axis = static_cast<std::size_t>(drag.handle);
    if (tool_ == TransformTool::Move) {
        const auto offsets = moveDelta(drag.handle, delta);
        for (std::size_t index = 0; index < offsets.size(); ++index) {
            const auto step = object.fineTranslationSnap[index];
            const auto offset = snap ? snapped(offsets[index], step > 0.0 ? step : 0.25) : offsets[index];
            if (offset != 0.0) {
                const auto value = snapped(object.translation[index] + offset, object.translationSnap[index]);
                edit.translation[index] = static_cast<float>(std::clamp(value, -limit, limit));
            }
        }
    } else if (tool_ == TransformTool::Rotate) {
        if (const auto angle = ringAngle(drag.handle, position)) {
            if (drag.angle) {
                drag.rotationDegrees += std::remainder(*angle - *drag.angle, 360.0);
            }
            drag.angle = angle;
        }
        const auto degrees = snap ? snapped(drag.rotationDegrees, 15.0) : drag.rotationDegrees;
        if (std::abs(degrees) > 1.0e-8) {
            edit.rotationDegrees[axis] = static_cast<float>(std::clamp(object.rotationDegrees[axis] + degrees, -limit, limit));
        }
    } else {
        const bool uniform = drag.handle == TransformHandle::Center;
        const qreal travel = uniform ? (delta.x() - delta.y()) * std::numbers::sqrt2_v<qreal> * 0.5
                                    : QPointF::dotProduct(delta, axes_[axis].direction);
        qreal factor = std::exp(std::clamp(travel / 90.0, -16.0, 16.0));
        if (snap) {
            factor = std::max(0.1, snapped(factor, 0.1));
        }
        for (std::size_t index = 0; index < edit.scale.size(); ++index) {
            if ((uniform || index == axis) && factor != 1.0) {
                const qreal minimum = std::min<qreal>(0.000001, object.scale[index]);
                edit.scale[index] = static_cast<float>(std::clamp(object.scale[index] * factor, minimum, limit));
            }
        }
    }
}

void TransformGizmo::draw(IRenderBackend& renderer, std::optional<TransformHandle> active) const {
    constexpr std::array colors{std::array{1.00f, 0.37f, 0.34f}, std::array{0.54f, 0.93f, 0.32f},
                                std::array{0.32f, 0.66f, 1.00f}};
    constexpr std::array outline{0.08f, 0.09f, 0.11f};
    constexpr std::array highlight{1.0f, 0.89f, 0.56f};
    std::array<IRenderBackend::DebugLine, 2 * (3 * kRingSegments + 4)> lines;
    std::size_t count = 0;
    const auto stroke = [&](QPointF start, QPointF end, const std::array<float, 3>& color) {
        lines[count++] = {static_cast<float>(start.x() * scale_), static_cast<float>(start.y() * scale_),
                          static_cast<float>(end.x() * scale_), static_cast<float>(end.y() * scale_),
                          static_cast<float>(2.5 * scale_), color[0], color[1], color[2], 1.0f};
    };
    for (std::size_t index = 0; index < axes_.size(); ++index) {
        const auto& color = active == static_cast<TransformHandle>(index) ? highlight : colors[index];
        if (tool_ == TransformTool::Rotate) {
            const auto& ring = rings_[index];
            auto previous = center_ + ring.major;
            for (std::size_t segment = 1; segment <= kCircle.size(); ++segment) {
                const auto point = kCircle[segment % kCircle.size()];
                const auto next = center_ + ring.major * point.x() + ring.minor * point.y();
                stroke(previous, next, color);
                previous = next;
            }
            continue;
        }
        const auto& axis = axes_[index];
        if (axis.length < kMinArrowLength) {
            continue;
        }
        const auto tip = center_ + axis.direction * axis.length;
        if (tool_ == TransformTool::Scale) {
            constexpr std::array square{QPointF(-4, -4), QPointF(4, -4), QPointF(4, 4), QPointF(-4, 4)};
            stroke(center_ + axis.direction * 8.0, tip - axis.direction * 4.0, color);
            for (std::size_t edge = 0; edge < square.size(); ++edge) {
                stroke(tip + square[edge], tip + square[(edge + 1) % square.size()], color);
            }
        } else {
            const auto base = tip - axis.direction * 9.0;
            const auto wing = perpendicular(axis.direction) * 5.0;
            stroke(center_ + axis.direction * 8.0, tip, color);
            stroke(tip, base + wing, color);
            stroke(tip, base - wing, color);
        }
    }
    constexpr std::array corners{QPointF(0, -7), QPointF(7, 0), QPointF(0, 7), QPointF(-7, 0)};
    constexpr std::array neutral{0.96f, 0.96f, 0.96f};
    if (tool_ != TransformTool::Move || planeDeterminant_ != 0.0) {
        for (std::size_t index = 0; index < corners.size(); ++index) {
            stroke(center_ + corners[index], center_ + corners[(index + 1) % corners.size()],
                   active == TransformHandle::Center ? highlight : neutral);
        }
    }
    for (std::size_t index = 0; index < count; ++index) {
        auto& line = lines[index];
        lines[count + index] = line;
        line.thickness += static_cast<float>(2.5 * scale_);
        line.r = outline[0];
        line.g = outline[1];
        line.b = outline[2];
    }
    renderer.drawDebugLines(lines.data(), count * 2, pixels_.width(), pixels_.height());
}

} // namespace engine::editor::qt
