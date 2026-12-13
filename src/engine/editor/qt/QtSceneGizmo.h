#pragma once

#include <QPointF>
#include <QSize>

#include <array>
#include <cstdint>
#include <optional>
#include <span>

class IRenderBackend;

namespace engine::editor {

struct EditorProjectLayoutObject;
struct SceneTransform;
struct SceneTransformEdit;

namespace qt {

inline constexpr qreal kScenePickRadius = 24.0;

std::optional<QPointF> sceneObjectCenter(const EditorProjectLayoutObject& object, QSize pixels, qreal scale);

// The group gizmo edits an offset, never an individual object's grid position.
EditorProjectLayoutObject groupMoveHandle(std::span<const EditorProjectLayoutObject> objects, QSize pixels, qreal scale);
bool offsetSelection(std::span<SceneTransformEdit> edits, const std::array<float, 3>& offset);

enum class TransformTool { Move, Rotate, Scale };
enum class TransformHandle { X, Y, Z, Center };

std::uint32_t transformCapability(TransformTool tool);

class TransformGizmo {
public:
    struct Drag {
        TransformHandle handle;
        QPointF start;
        std::optional<qreal> angle;
        qreal rotationDegrees = 0.0;
    };

    static std::optional<TransformGizmo> project(const EditorProjectLayoutObject& object,
                                                  TransformTool tool, QSize pixels, qreal scale);

    std::optional<TransformHandle> hit(QPointF position) const;
    Drag beginDrag(TransformHandle handle, QPointF position) const;
    void apply(Drag& drag, QPointF position, bool snap, const EditorProjectLayoutObject& object,
               SceneTransform& edit) const;
    void draw(IRenderBackend& renderer, std::optional<TransformHandle> active) const;

private:
    struct Axis {
        QPointF direction;
        qreal unitsPerPixel = 0.0;
        qreal length = 0.0;
    };

    struct Ring {
        QPointF major;
        QPointF minor;
    };

    std::array<qreal, 3> moveDelta(TransformHandle handle, QPointF delta) const;
    std::optional<qreal> ringAngle(TransformHandle handle, QPointF position) const;

    TransformTool tool_ = TransformTool::Move;
    QPointF center_;
    QSize pixels_;
    qreal scale_ = 1.0;
    std::array<Axis, 3> axes_{};
    std::array<Ring, 3> rings_{};
    std::array<std::size_t, 2> planeAxes_{0, 1};
    qreal planeDeterminant_ = 0.0;
};

} // namespace qt
} // namespace engine::editor
