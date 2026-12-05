#pragma once

#include "engine/editor/EditorModeling.h"

#include <QWidget>

#include <functional>

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;

namespace engine::editor::qt {

class ModelingPanel final : public QWidget {
public:
    explicit ModelingPanel(QWidget* parent = nullptr);
    EditorModelingBrush brush() const;

    std::function<void()> onBrushChanged;

private:
    QComboBox* shape_ = nullptr;
    QComboBox* grid_ = nullptr;
    QDoubleSpinBox* base_ = nullptr;
    QDoubleSpinBox* height_ = nullptr;
    QCheckBox* solid_ = nullptr;
};

} // namespace engine::editor::qt
