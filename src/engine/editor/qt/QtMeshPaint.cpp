#include "QtMeshPaint.h"

#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QIcon>
#include <QLabel>
#include <QPixmap>
#include <QVBoxLayout>

namespace engine::editor::qt {

MeshPaintPanel::MeshPaintPanel(QWidget* parent) : QWidget(parent) {
    setObjectName(QStringLiteral("MeshPaintPanel"));
    setMinimumWidth(245);
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(8,8,8,8);
    auto* form = new QFormLayout;
    tool_ = new QComboBox(this);
    tool_->setObjectName(QStringLiteral("MeshPaintTool"));
    tool_->addItems({QStringLiteral("Paint"), QStringLiteral("Erase")});
    form->addRow(QStringLiteral("Tool"), tool_);

    pigment_ = new QComboBox(this);
    pigment_->setObjectName(QStringLiteral("MeshPaintPigment"));
    const auto addPigment = [&](const QString& name, const QColor& color, scene::MeshPaintPigment pigment) {
        QPixmap swatch(16,16);
        swatch.fill(color);
        pigment_->addItem(QIcon(swatch),name,static_cast<int>(pigment));
    };
    addPigment(QStringLiteral("Dirt"),QColor(114,80,56),scene::MeshPaintPigment::Dirt);
    addPigment(QStringLiteral("Soot"),QColor(42,38,36),scene::MeshPaintPigment::Soot);
    addPigment(QStringLiteral("Wear"),QColor(185,167,144),scene::MeshPaintPigment::Wear);
    form->addRow(QStringLiteral("Finish"),pigment_);

    radius_ = new QDoubleSpinBox(this);
    radius_->setObjectName(QStringLiteral("MeshPaintRadius"));
    radius_->setRange(.05,5);
    radius_->setValue(.65);
    radius_->setSingleStep(.1);
    radius_->setSuffix(QStringLiteral(" m"));
    radius_->setKeyboardTracking(false);
    form->addRow(QStringLiteral("Radius"),radius_);

    strength_ = new QDoubleSpinBox(this);
    strength_->setObjectName(QStringLiteral("MeshPaintStrength"));
    strength_->setRange(1,100);
    strength_->setDecimals(0);
    strength_->setSingleStep(5);
    strength_->setValue(60);
    strength_->setSuffix(QStringLiteral("%"));
    strength_->setKeyboardTracking(false);
    form->addRow(QStringLiteral("Strength"),strength_);
    layout->addLayout(form);

    auto* hint = new QLabel(QStringLiteral("Drag across a mesh to paint. Hold Shift to erase. Escape cancels the stroke."),this);
    hint->setWordWrap(true);
    layout->addWidget(hint);
    layout->addStretch();

    const auto changed = [this] { if (onBrushChanged) onBrushChanged(); };
    connect(tool_, &QComboBox::currentIndexChanged, this, [this, changed](int index) {
        pigment_->setEnabled(index == 0);
        strength_->setEnabled(index == 0);
        changed();
    });
    connect(pigment_, &QComboBox::currentIndexChanged, this, changed);
    connect(radius_, &QDoubleSpinBox::valueChanged, this, changed);
    connect(strength_, &QDoubleSpinBox::valueChanged, this, changed);
}

EditorMeshPaintBrush MeshPaintPanel::brush(bool eraseModifier) const {
    return {static_cast<scene::MeshPaintPigment>(pigment_->currentData().toInt()),
        static_cast<float>(radius_->value()),static_cast<float>(strength_->value()/100),
        eraseModifier || tool_->currentIndex() != 0};
}

} // namespace engine::editor::qt
