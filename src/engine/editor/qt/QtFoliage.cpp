#include "QtFoliage.h"
#include "QtAssetBrowser.h"
#include "QtWorkspaceIcons.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFormLayout>
#include <QLabel>
#include <QListWidget>
#include <QMimeData>
#include <QSignalBlocker>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>

namespace engine::editor::qt {
namespace {

QDoubleSpinBox* field(QWidget* parent, const char* name, double minimum, double maximum, double value) {
    auto* spin = new QDoubleSpinBox(parent);
    spin->setObjectName(QString::fromLatin1(name));
    spin->setRange(minimum, maximum);
    spin->setValue(value);
    spin->setSingleStep(.1);
    spin->setKeyboardTracking(false);
    return spin;
}

} // namespace

FoliagePanel::FoliagePanel(QWidget* parent) : QWidget(parent) {
    setObjectName(QStringLiteral("FoliagePanel"));
    setAcceptDrops(true);
    setMinimumWidth(285);
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(8, 8, 8, 8);
    layout->setSpacing(7);
    tool_ = new QComboBox(this);
    tool_->setObjectName(QStringLiteral("FoliageTool"));
    tool_->setAccessibleName(QStringLiteral("Foliage tool"));
    tool_->addItem(QStringLiteral("Paint"), static_cast<int>(EditorFoliageTool::Paint));
    tool_->addItem(QStringLiteral("Erase"), static_cast<int>(EditorFoliageTool::Erase));
    tool_->addItem(QStringLiteral("Single Instance"), static_cast<int>(EditorFoliageTool::Single));
    tool_->setToolTip(QStringLiteral("Hold Shift in the viewport to erase the checked foliage types."));
    layout->addWidget(tool_);

    auto* settings = new QFormLayout;
    radius_ = field(this, "FoliageRadius", .5, 24, 4);
    radius_->setSuffix(QStringLiteral(" m"));
    density_ = field(this, "FoliageDensity", .05, 4, .6);
    minScale_ = field(this, "FoliageMinimumScale", .25, 4, .75);
    maxScale_ = field(this, "FoliageMaximumScale", .25, 4, 1.25);
    settings->addRow(QStringLiteral("Brush radius"), radius_);
    settings->addRow(QStringLiteral("Paint density"), density_);
    auto* scale = new QHBoxLayout;
    scale->addWidget(minScale_);
    scale->addWidget(new QLabel(QStringLiteral("to"), this));
    scale->addWidget(maxScale_);
    settings->addRow(QStringLiteral("Scale range"), scale);
    yaw_ = new QCheckBox(QStringLiteral("Random rotation"), this);
    yaw_->setChecked(true);
    settings->addRow(yaw_);
    auto* surfaces = new QHBoxLayout;
    landscape_ = new QCheckBox(QStringLiteral("Landscape"), this);
    ground_ = new QCheckBox(QStringLiteral("Ground"), this);
    landscape_->setChecked(true);
    ground_->setChecked(true);
    surfaces->addWidget(landscape_);
    surfaces->addWidget(ground_);
    settings->addRow(QStringLiteral("Surfaces"), surfaces);
    layout->addLayout(settings);

    auto* paletteTools = new QHBoxLayout;
    add_ = new QComboBox(this);
    add_->setObjectName(QStringLiteral("FoliageAddType"));
    add_->setAccessibleName(QStringLiteral("Add foliage type"));
    paletteTools->addWidget(add_, 1);
    auto* remove = new QToolButton(this);
    remove->setText(QStringLiteral("Remove"));
    remove->setToolTip(QStringLiteral("Remove the selected type from the palette."));
    paletteTools->addWidget(remove);
    layout->addLayout(paletteTools);
    palette_ = new QListWidget(this);
    palette_->setObjectName(QStringLiteral("FoliagePalette"));
    palette_->setAccessibleName(QStringLiteral("Foliage types"));
    layout->addWidget(palette_, 1);
    status_ = new QLabel(this);
    status_->setWordWrap(true);
    layout->addWidget(status_);

    const auto changed = [this] { if (onBrushChanged) onBrushChanged(); };
    connect(tool_, &QComboBox::currentIndexChanged, this, [this, changed] {
        auto tool = static_cast<EditorFoliageTool>(tool_->currentData().toInt());
        radius_->setEnabled(tool != EditorFoliageTool::Single);
        density_->setEnabled(tool == EditorFoliageTool::Paint);
        minScale_->setEnabled(tool != EditorFoliageTool::Erase);
        maxScale_->setEnabled(tool != EditorFoliageTool::Erase);
        yaw_->setEnabled(tool != EditorFoliageTool::Erase);
        changed();
    });
    for (auto* spin : {radius_, density_, minScale_, maxScale_})
        connect(spin, &QDoubleSpinBox::valueChanged, this, changed);
    for (auto* box : {landscape_, ground_, yaw_}) connect(box, &QCheckBox::toggled, this, changed);
    connect(add_, &QComboBox::activated, this, [this](int index) { addType(add_->itemData(index).toString()); });
    connect(remove, &QToolButton::clicked, this, [this, changed] {
        if (!palette_->currentItem()) return;
        const auto id = palette_->currentItem()->data(Qt::UserRole).toString();
        const auto found = std::ranges::find(types_, id, &Type::id);
        if (found == types_.end()) return;
        found->inPalette = false;
        buildPalette();
        changed();
    });
    connect(palette_, &QListWidget::itemChanged, this, [this, changed](QListWidgetItem* item) {
        const auto type = std::ranges::find(types_, item->data(Qt::UserRole).toString(), &Type::id);
        if (type != types_.end()) type->enabled = item->checkState() == Qt::Checked;
        changed();
    });
}

void FoliagePanel::refresh(const EditorFoliageInfo& info, bool editable) {
    setEnabled(editable && info.available);
    if (!info.available) return;

    std::vector<Type> next;
    for (const auto& item : info.types) {
        auto id = QString::fromUtf8(item.assetId);
        const auto saved = std::ranges::find(types_, id, &Type::id);
        next.push_back({std::move(id), QString::fromUtf8(item.name), item.instances,
            saved == types_.end() || saved->inPalette, saved == types_.end() || saved->enabled});
    }
    const auto changed = !std::ranges::equal(next, types_, [](const auto& a, const auto& b) {
        return a.id == b.id && a.name == b.name && a.instances == b.instances;
    });
    types_ = std::move(next);
    if (changed) buildPalette();
}

void FoliagePanel::buildPalette() {
    const auto selected = palette_->currentItem() ? palette_->currentItem()->data(Qt::UserRole).toString() : QString{};
    const QSignalBlocker paletteSignals(palette_);
    const QSignalBlocker addSignals(add_);
    palette_->clear();
    add_->clear();
    add_->addItem(QStringLiteral("Add foliage type..."));
    for (const auto& type : types_) {
        if (!type.inPalette) {
            add_->addItem(type.name, type.id);
            continue;
        }
        auto* item = new QListWidgetItem(workspaceIcon(WorkspaceIcon::Vegetation),
            QStringLiteral("%1  (%2)").arg(type.name).arg(type.instances), palette_);
        item->setData(Qt::UserRole, type.id);
        item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
        item->setCheckState(type.enabled ? Qt::Checked : Qt::Unchecked);
        if (type.id == selected) palette_->setCurrentItem(item);
    }
    status_->setText(QStringLiteral("Check types to paint. Shift erases. Drag a supported asset here to add it."));
}

void FoliagePanel::addType(const QString& id) {
    const auto found = std::ranges::find(types_, id, &Type::id);
    if (found == types_.end()) return;
    found->inPalette = found->enabled = true;
    buildPalette();
    for (int row = 0; row < palette_->count(); ++row) {
        if (palette_->item(row)->data(Qt::UserRole).toString() == id) palette_->setCurrentRow(row);
    }
    if (onBrushChanged) onBrushChanged();
}

void FoliagePanel::dragEnterEvent(QDragEnterEvent* event) {
    const auto id = QString::fromUtf8(event->mimeData()->data(kSceneAssetDragMime));
    if (!id.isEmpty() && std::ranges::find(types_, id, &Type::id) != types_.end()) event->acceptProposedAction();
}

void FoliagePanel::dropEvent(QDropEvent* event) {
    const auto id = QString::fromUtf8(event->mimeData()->data(kSceneAssetDragMime));
    if (id.isEmpty() || std::ranges::find(types_, id, &Type::id) == types_.end()) return;
    addType(id);
    event->acceptProposedAction();
}

std::optional<EditorFoliageBrush> FoliagePanel::brush(bool eraseModifier) const {
    if (!isEnabled() || (!ground_->isChecked() && !landscape_->isChecked())) return {};
    EditorFoliageBrush brush;
    brush.tool = eraseModifier ? EditorFoliageTool::Erase : static_cast<EditorFoliageTool>(tool_->currentData().toInt());
    for (const auto& type : types_) if (type.inPalette && type.enabled) brush.assets.push_back(type.id.toStdString());
    if (brush.assets.empty()) return {};
    brush.radius = static_cast<float>(radius_->value());
    brush.density = static_cast<float>(density_->value());
    brush.minimumScale = static_cast<float>(std::min(minScale_->value(), maxScale_->value()));
    brush.maximumScale = static_cast<float>(std::max(minScale_->value(), maxScale_->value()));
    brush.landscape = landscape_->isChecked();
    brush.ground = ground_->isChecked();
    brush.randomYaw = yaw_->isChecked();
    return brush;
}

} // namespace engine::editor::qt
