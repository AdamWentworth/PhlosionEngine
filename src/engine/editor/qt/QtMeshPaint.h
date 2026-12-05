#pragma once

#include "engine/editor/EditorMeshPaint.h"

#include <QWidget>
#include <functional>

class QComboBox;
class QDoubleSpinBox;

namespace engine::editor::qt {

class MeshPaintPanel final : public QWidget {
public:
    explicit MeshPaintPanel(QWidget* parent = nullptr);
    EditorMeshPaintBrush brush(bool eraseModifier = false) const;

    std::function<void()> onBrushChanged;

private:
    QComboBox* tool_ = nullptr;
    QComboBox* pigment_ = nullptr;
    QDoubleSpinBox* radius_ = nullptr;
    QDoubleSpinBox* strength_ = nullptr;
};

} // namespace engine::editor::qt
