#include "QtLandscape.h"

#include <algorithm>

#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QImageReader>
#include <QLabel>
#include <QPushButton>
#include <QSpinBox>
#include <QTabWidget>
#include <QVBoxLayout>

#include <vector>

namespace engine::editor::qt {
namespace {

QDoubleSpinBox* measurement(QWidget* parent, const char* id, double low, double high, double value, double step) {
    auto* field = new QDoubleSpinBox(parent);
    field->setObjectName(QString::fromLatin1(id));
    field->setRange(low, high);
    field->setDecimals(2);
    field->setValue(value);
    field->setSingleStep(step);
    field->setKeyboardTracking(false);
    return field;
}

void addTool(QComboBox& tools, const QString& label, scene::LandscapeTool tool) {
    tools.addItem(label, static_cast<int>(tool));
}

} // namespace

LandscapePanel::LandscapePanel(QWidget* parent) : QWidget(parent) {
    setObjectName(QStringLiteral("LandscapePanel"));
    setMinimumWidth(285);
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(8, 8, 8, 8);
    layout->setSpacing(8);
    tabs_ = new QTabWidget(this);
    tabs_->setObjectName(QStringLiteral("LandscapeTabs"));
    layout->addWidget(tabs_);
    status_ = new QLabel(this);
    status_->setObjectName(QStringLiteral("LandscapeStatus"));
    status_->setWordWrap(true);
    layout->addWidget(status_);

    auto* manage = new QWidget(tabs_);
    auto* manageLayout = new QVBoxLayout(manage);
    newTerrain_ = new QWidget(manage);
    auto* fields = new QFormLayout(newTerrain_);
    fields->setContentsMargins(0, 0, 0, 0);
    const auto sampleField = [this](const char* id) {
        auto* field = new QSpinBox(newTerrain_);
        field->setObjectName(QString::fromLatin1(id));
        field->setRange(2, scene::LandscapeTerrain::maxSamples);
        field->setValue(33);
        field->setKeyboardTracking(false);
        return field;
    };
    columns_ = sampleField("LandscapeColumns");
    rows_ = sampleField("LandscapeRows");
    spacing_ = measurement(newTerrain_, "LandscapeSpacing", .25, 16, 1, .25);
    const char* originIds[]{"LandscapeOriginX", "LandscapeOriginY", "LandscapeOriginZ"};
    for (std::size_t axis = 0; axis < origin_.size(); ++axis)
        origin_[axis] = measurement(newTerrain_, originIds[axis], -4096, 4096, 0, .25);

    fields->addRow(QStringLiteral("Samples across"), columns_);
    fields->addRow(QStringLiteral("Samples deep"), rows_);
    fields->addRow(QStringLiteral("Sample spacing (m)"), spacing_);
    fields->addRow(QStringLiteral("Origin X"), origin_[0]);
    fields->addRow(QStringLiteral("Base height"), origin_[1]);
    fields->addRow(QStringLiteral("Origin Z"), origin_[2]);
    auto* create = new QPushButton(QStringLiteral("Create Flat Terrain"), newTerrain_);
    create->setObjectName(QStringLiteral("CreateLandscape"));
    fields->addRow(create);
    relief_ = measurement(newTerrain_, "LandscapeImportRelief", 0, 256, 12, 1);
    relief_->setToolTip(QStringLiteral("Height in metres from black to white in the imported image."));
    fields->addRow(QStringLiteral("Heightmap relief (m)"), relief_);
    auto* import = new QPushButton(QStringLiteral("Import Heightmap…"), newTerrain_);
    import->setObjectName(QStringLiteral("ImportLandscape"));
    fields->addRow(import);
    materialLabel_ = new QLabel(manage);
    materialLabel_->setObjectName(QStringLiteral("LandscapeMaterial"));
    manageLayout->addWidget(materialLabel_);
    manageLayout->addWidget(newTerrain_);
    frame_ = new QPushButton(QStringLiteral("Frame Landscape"), manage);
    remove_ = new QPushButton(QStringLiteral("Remove Landscape"), manage);
    remove_->setToolTip(QStringLiteral("Remove the editable terrain. Undo restores it."));
    manageLayout->addWidget(frame_);
    manageLayout->addWidget(remove_);
    manageLayout->addStretch();
    tabs_->addTab(manage, QStringLiteral("Manage"));

    const auto manageButton = [this](QFormLayout& form, const char* name) {
        auto* button = new QPushButton(QStringLiteral("Open Manage"), form.parentWidget());
        button->setObjectName(QString::fromLatin1(name));
        form.addRow(button);
        connect(button, &QPushButton::clicked, this, [this] { tabs_->setCurrentIndex(0); });
        return button;
    };

    auto* sculpt = new QWidget(tabs_);
    auto* sculptForm = new QFormLayout(sculpt);
    sculpt_ = new QComboBox(sculpt);
    sculpt_->setObjectName(QStringLiteral("LandscapeSculptBrush"));
    addTool(*sculpt_, QStringLiteral("Raise"), scene::LandscapeTool::Raise);
    addTool(*sculpt_, QStringLiteral("Lower"), scene::LandscapeTool::Lower);
    addTool(*sculpt_, QStringLiteral("Smooth"), scene::LandscapeTool::Smooth);
    addTool(*sculpt_, QStringLiteral("Flatten"), scene::LandscapeTool::Flatten);
    sculptForm->addRow(QStringLiteral("Brush"), sculpt_);
    openManage_[0] = manageButton(*sculptForm, "LandscapeSculptManage");
    tabs_->addTab(sculpt, QStringLiteral("Sculpt"));

    auto* paint = new QWidget(tabs_);
    auto* paintForm = new QFormLayout(paint);
    paint_ = new QComboBox(paint);
    paint_->setObjectName(QStringLiteral("LandscapePaintLayer"));
    addTool(*paint_, QStringLiteral("Sand"), scene::LandscapeTool::Sand);
    addTool(*paint_, QStringLiteral("Gravel"), scene::LandscapeTool::Gravel);
    paintForm->addRow(QStringLiteral("Layer"), paint_);
    openManage_[1] = manageButton(*paintForm, "LandscapePaintManage");
    tabs_->addTab(paint, QStringLiteral("Paint"));

    brushSettings_ = new QWidget(this);
    auto* brushFields = new QFormLayout(brushSettings_);
    brushFields->setContentsMargins(0, 0, 0, 0);
    radius_ = measurement(brushSettings_, "LandscapeBrushRadius", .25, 64, 2, .25);
    strength_ = measurement(brushSettings_, "LandscapeBrushStrength", .01, 2, .3, .05);
    brushFields->addRow(QStringLiteral("Radius (m)"), radius_);
    brushFields->addRow(QStringLiteral("Strength"), strength_);
    layout->addWidget(brushSettings_);
    layout->addStretch();

    connect(create, &QPushButton::clicked, this, [this] { if (onCreate) onCreate(request()); });
    connect(import, &QPushButton::clicked, this, &LandscapePanel::importHeightmap);
    connect(remove_, &QPushButton::clicked, this, [this] { if (onRemove) onRemove(); });
    connect(frame_, &QPushButton::clicked, this, [this] { if (onFrame) onFrame(); });
    connect(tabs_, &QTabWidget::currentChanged, this, [this] {
        refreshControls();
        if (onModeChanged) onModeChanged();
    });
    connect(sculpt_, &QComboBox::currentIndexChanged, this, [this] { refreshControls(); });
    refreshControls();
}

EditorLandscapeCreate LandscapePanel::request() const {
    EditorLandscapeCreate request{.columns=columns_->value(), .rows=rows_->value(),
                                  .spacing=static_cast<float>(spacing_->value())};
    for (std::size_t axis = 0; axis < origin_.size(); ++axis)
        request.origin[axis] = static_cast<float>(origin_[axis]->value());
    return request;
}

std::optional<LandscapeHeightmap> loadLandscapeHeightmap(const QString& path, float relief, QString& error) {
    QImageReader reader(path, "png");
    const auto size = reader.size();
    const auto max = scene::LandscapeTerrain::maxSamples;
    if (size.width() < 2 || size.height() < 2 || size.width() > max || size.height() > max) {
        error = QStringLiteral("Use a PNG with 2 to %1 samples per side.").arg(max);
        return {};
    }
    const auto image = reader.read().convertToFormat(QImage::Format_Grayscale16);
    if (image.isNull()) {
        error = QStringLiteral("Could not read the heightmap. %1").arg(reader.errorString());
        return {};
    }
    LandscapeHeightmap heightmap{image.width(), image.height(), {}};
    heightmap.heights.reserve(static_cast<std::size_t>(heightmap.columns) * heightmap.rows);
    for (int z = 0; z < heightmap.rows; ++z) {
        const auto* row = reinterpret_cast<const quint16*>(image.constScanLine(z));
        for (int x = 0; x < heightmap.columns; ++x) heightmap.heights.push_back(row[x] * (relief / 65535.f));
    }
    error.clear();
    return heightmap;
}

void LandscapePanel::importHeightmap() {
    if (!onCreate || !editing_ || !info_.available || info_.exists) return;
    const auto file = QFileDialog::getOpenFileName(this, QStringLiteral("Import Landscape Heightmap"), {},
        QStringLiteral("PNG heightmaps (*.png)"));
    if (file.isEmpty()) return;
    QString error;
    const auto heightmap = loadLandscapeHeightmap(file, static_cast<float>(relief_->value()), error);
    if (!heightmap) {
        status_->setText(error);
        return;
    }
    auto params = request();
    params.columns = heightmap->columns;
    params.rows = heightmap->rows;
    params.heights = heightmap->heights.data();
    params.heightCount = heightmap->heights.size();
    onCreate(params);
}

void LandscapePanel::refresh(const EditorLandscapeInfo& info, bool sceneEditing, std::optional<QString> material) {
    const bool changed = info_.available != info.available || info_.exists != info.exists ||
        info_.columns != info.columns || info_.rows != info.rows || info_.spacing != info.spacing ||
        !std::ranges::equal(info_.origin, info.origin) || editing_ != sceneEditing || material_ != material;
    info_ = info;
    material_ = std::move(material);
    editing_ = sceneEditing;
    if (!defaultsSet_ && info.available && !info.exists && info.columns >= 2 && info.rows >= 2) {
        columns_->setValue(info.columns);
        rows_->setValue(info.rows);
        spacing_->setValue(info.spacing);
        for (std::size_t axis = 0; axis < origin_.size(); ++axis) origin_[axis]->setValue(info.origin[axis]);
        defaultsSet_ = true;
    }
    if (changed) refreshControls();
}

void LandscapePanel::refreshControls() {
    const bool enabled = editing_ && info_.available;
    tabs_->setEnabled(enabled);
    sculpt_->setEnabled(info_.exists);
    const bool canPaint = !material_ || !material_->isEmpty();
    paint_->setEnabled(info_.exists && canPaint);
    materialLabel_->setVisible(material_.has_value());
    if (material_) {
        materialLabel_->setText(QStringLiteral("Material: %1")
            .arg(material_->isEmpty() ? QStringLiteral("None") : *material_));
    }
    for (auto* button : openManage_) button->setVisible(enabled && !info_.exists);
    newTerrain_->setVisible(!info_.exists);
    frame_->setVisible(info_.exists);
    remove_->setVisible(info_.exists);
    const auto tool = brush();
    brushSettings_->setVisible(tool.has_value());
    if (!editing_) status_->setText(QStringLiteral("Return to Scene to edit the landscape."));
    else if (!info_.available) status_->setText(QStringLiteral("This scene has no landscape workspace."));
    else if (!info_.exists) status_->setText(QStringLiteral("Create or import a Landscape in Manage to use Sculpt and Paint."));
    else if (tabs_->currentIndex() == 2 && !canPaint)
        status_->setText(QStringLiteral("Choose a paint material in the selected Landscape's Inspector."));
    else if (!tool) status_->setText(QStringLiteral("%1 × %2 samples at %3 m spacing")
        .arg(info_.columns).arg(info_.rows).arg(info_.spacing) + QStringLiteral("\nOrigin X %1, Y %2, Z %3 m")
        .arg(info_.origin[0]).arg(info_.origin[1]).arg(info_.origin[2]));
    else if (tool->tool == scene::LandscapeTool::Flatten)
        status_->setText(QStringLiteral("Drag to flatten toward the height where the stroke starts."));
    else status_->setText(QStringLiteral("Drag on the landscape. Each stroke is one undo step."));
}

std::optional<scene::LandscapeBrush> LandscapePanel::brush() const {
    if (!editing_ || !info_.available || !info_.exists || tabs_->currentIndex() == 0) return {};
    if (tabs_->currentIndex() == 2 && material_ && material_->isEmpty()) return {};
    const auto* selected = tabs_->currentIndex() == 1 ? sculpt_ : paint_;
    return scene::LandscapeBrush{static_cast<scene::LandscapeTool>(selected->currentData().toInt()),
        static_cast<float>(radius_->value()), static_cast<float>(strength_->value())};
}

} // namespace engine::editor::qt
