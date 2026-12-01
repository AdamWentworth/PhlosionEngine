#pragma once

#include <QPointF>
#include <QSize>

#include <array>
#include <optional>

class IRenderBackend;

namespace engine::editor {

struct EditorProjectLayoutObject;

namespace qt {

inline constexpr qreal kScenePickRadius = 24.0;

std::optional<QPointF> sceneObjectCenter(const EditorProjectLayoutObject& object, QSize pixels, qreal scale);

enum class MoveHandle { X, Y, Z, Plane };

class MoveGizmo {
public:
    static std::optional<MoveGizmo> project(const EditorProjectLayoutObject& object, QSize pixels, qreal scale);

    std::optional<MoveHandle> hit(QPointF position) const;
    std::array<float, 3> translationDelta(MoveHandle handle, QPointF delta) const;
    void draw(IRenderBackend& renderer, std::optional<MoveHandle> active) const;

private:
    struct Axis {
        QPointF direction;
        qreal unitsPerPixel = 0.0;
        qreal length = 0.0;
    };

    QPointF center_;
    QSize pixels_;
    qreal scale_ = 1.0;
    std::array<Axis, 3> axes_{};
    qreal planeDeterminant_ = 0.0;
};

} // namespace qt
} // namespace engine::editor
