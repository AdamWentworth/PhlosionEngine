#include "QtModeling.h"
#include "QtWorkspaceIcons.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QLabel>
#include <QSignalBlocker>
#include <QVBoxLayout>

namespace engine::editor::qt {
namespace {
struct Tool {
    const char* name;
    EditorModelingShape shape;
    WorkspaceIcon icon;
    double height;
};
constexpr Tool tools[] = {
    {"Block", EditorModelingShape::Block, WorkspaceIcon::Cube, 1.0},
    {"Platform", EditorModelingShape::Platform, WorkspaceIcon::Plane, .4},
    {"Road", EditorModelingShape::Road, WorkspaceIcon::Road, .15},
    {"Wall", EditorModelingShape::Wall, WorkspaceIcon::Building, 2.5},
    {"Ramp", EditorModelingShape::Ramp, WorkspaceIcon::Ramp, 1.2},
};
}

ModelingPanel::ModelingPanel(QWidget* parent) : QWidget(parent) {
    setObjectName(QStringLiteral("ModelingPanel"));
    setMinimumWidth(250);
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(8, 8, 8, 8);
    auto* form = new QFormLayout;
    shape_ = new QComboBox(this);
    shape_->setObjectName(QStringLiteral("ModelingShape"));
    for (const auto& tool : tools) shape_->addItem(workspaceIcon(tool.icon), QString::fromLatin1(tool.name));
    form->addRow(QStringLiteral("Shape"), shape_);

    grid_ = new QComboBox(this);
    grid_->setObjectName(QStringLiteral("ModelingGrid"));
    for (double size : {.25, .5, 1., 2., 4., 8.})
        grid_->addItem(QStringLiteral("%1 m").arg(size), size);
    grid_->setCurrentIndex(1);
    form->addRow(QStringLiteral("Grid spacing"), grid_);

    base_ = new QDoubleSpinBox(this);
    base_->setObjectName(QStringLiteral("ModelingBase"));
    base_->setRange(-40, 60);
    base_->setSingleStep(.1);
    base_->setValue(.05);
    base_->setSuffix(QStringLiteral(" m"));
    base_->setKeyboardTracking(false);
    form->addRow(QStringLiteral("Base elevation"), base_);

    height_ = new QDoubleSpinBox(this);
    height_->setObjectName(QStringLiteral("ModelingHeight"));
    height_->setRange(.05, 30);
    height_->setSingleStep(.1);
    height_->setSuffix(QStringLiteral(" m"));
    height_->setValue(tools[0].height);
    height_->setKeyboardTracking(false);
    form->addRow(QStringLiteral("Height"), height_);

    solid_ = new QCheckBox(QStringLiteral("Solid in Play"), this);
    solid_->setObjectName(QStringLiteral("ModelingSolid"));
    solid_->setChecked(true);
    form->addRow(solid_);
    layout->addLayout(form);
    auto* hint = new QLabel(QStringLiteral("Drag on the grid to draw a footprint. For a ramp, drag from the low end to the high end. Escape cancels."), this);
    hint->setWordWrap(true);
    layout->addWidget(hint);
    layout->addStretch();

    const auto changed = [this] { if (onBrushChanged) onBrushChanged(); };
    connect(shape_, &QComboBox::currentIndexChanged, this, [this, changed](int index) {
        const QSignalBlocker blockHeightUpdates(height_);
        height_->setValue(tools[index].height);
        changed();
    });
    connect(grid_, &QComboBox::currentIndexChanged, this, changed);
    connect(base_, &QDoubleSpinBox::valueChanged, this, changed);
    connect(height_, &QDoubleSpinBox::valueChanged, this, changed);
    connect(solid_, &QCheckBox::toggled, this, changed);
}

EditorModelingBrush ModelingPanel::brush() const {
    return {tools[shape_->currentIndex()].shape, grid_->currentData().toFloat(),
            static_cast<float>(base_->value()), static_cast<float>(height_->value()), solid_->isChecked()};
}

} // namespace engine::editor::qt
