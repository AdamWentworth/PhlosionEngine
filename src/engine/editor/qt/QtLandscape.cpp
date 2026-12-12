#include "QtLandscape.h"

#include <algorithm>

#include <QColorDialog>
#include <QCheckBox>
#include <QComboBox>
#include <QInputDialog>
#include <QDoubleSpinBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QImageReader>
#include <QMessageBox>
#include <QLabel>
#include <QLineEdit>
#include <QSignalBlocker>
#include <QPixmap>
#include <QIcon>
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
    paintSetup_ = new QWidget(paint);
    auto* setup = new QFormLayout(paintSetup_);
    setup->setContentsMargins(0, 0, 0, 0);
    materialChoice_ = new QComboBox(paintSetup_);
    materialChoice_->setObjectName(QStringLiteral("LandscapePaintMaterial"));
    materialChoice_->addItems({QStringLiteral("None"), QStringLiteral("Sand and Gravel (sample)"),
                               QStringLiteral("Custom two-layer material")});
    setup->addRow(QStringLiteral("Material"), materialChoice_);
    importPalette_ = new QPushButton(QStringLiteral("Import Palette…"), paint);
    importPalette_->setObjectName(QStringLiteral("LandscapeImportPalette"));
    importSurface_ = new QPushButton(QStringLiteral("Import Surface…"), paint);
    importSurface_->setObjectName(QStringLiteral("LandscapeImportSurface"));
    connect(importPalette_, &QPushButton::clicked, this, [this] {
        const auto path=QFileDialog::getOpenFileName(this,QStringLiteral("Import Landscape Palette"),{},
            QStringLiteral("Phlosion Landscape Palette (*.phlandscape)")).toUtf8();
        if (!path.isEmpty() && onPaintEdit)
            onPaintEdit({.operation=EditorLandscapePaintOperation::ImportPalette,.name=path.constData()});
    });
    connect(importSurface_, &QPushButton::clicked, this, &LandscapePanel::importSurface);
    blendChoice_ = new QComboBox(paintSetup_);
    blendChoice_->setObjectName(QStringLiteral("LandscapePaintBlend"));
    blendChoice_->addItems({QStringLiteral("Weight"), QStringLiteral("Height")});
    blendChoice_->setToolTip(QStringLiteral("Height uses layer relief where painted weights overlap."));
    setup->addRow(QStringLiteral("Blend"), blendChoice_);
    roughness_ = measurement(paintSetup_, "LandscapePaintRoughness", .05, 1, .91, .01);
    setup->addRow(QStringLiteral("Roughness"), roughness_);
    paintForm->addRow(paintSetup_);
    paintForm->addRow(importPalette_, importSurface_);
    paintForm->addRow(QStringLiteral("Target Layer"), paint_);
    projectMaterial_ = new QComboBox(paint);
    projectMaterial_->setObjectName(QStringLiteral("LandscapeLayerProjectMaterial"));
    projectMaterial_->setToolTip(QStringLiteral("Change this surface while keeping its painted coverage."));
    paintForm->addRow(QStringLiteral("Layer Material"), projectMaterial_);
    projectMaterial_->hide();

    projectSettings_ = new QWidget(paint);
    auto* settings = new QFormLayout(projectSettings_);
    settings->setContentsMargins(0, 0, 0, 0);
    targetName_ = new QLineEdit(projectSettings_);
    targetName_->setObjectName(QStringLiteral("LandscapeTargetName"));
    targetName_->setMaxLength(64);
    settings->addRow(QStringLiteral("Target Name"), targetName_);
    targetScale_ = measurement(projectSettings_, "LandscapeTargetScale", .125, 8, 1, .125);
    targetScale_->setDecimals(3);
    settings->addRow(QStringLiteral("Texture Scale"), targetScale_);
    targetTint_ = new QPushButton(projectSettings_);
    targetTint_->setAccessibleName(QStringLiteral("Target tint"));
    settings->addRow(QStringLiteral("Tint"), targetTint_);
    targetOverlay_ = new QCheckBox(QStringLiteral("Independent overlay"), projectSettings_);
    targetOverlay_->setObjectName(QStringLiteral("LandscapeTargetOverlay"));
    targetOverlay_->setToolTip(QStringLiteral("Paint this layer over the ground without removing its underlying weights."));
    settings->addRow(targetOverlay_);
    addTarget_ = new QPushButton(QStringLiteral("Add Layer"), projectSettings_);
    addTarget_->setObjectName(QStringLiteral("LandscapeAddTarget"));
    removeTarget_ = new QPushButton(QStringLiteral("Remove Layer"), projectSettings_);
    moveUp_ = new QPushButton(QStringLiteral("Move Up"), projectSettings_);
    moveDown_ = new QPushButton(QStringLiteral("Move Down"), projectSettings_);
    settings->addRow(addTarget_, removeTarget_);
    settings->addRow(moveUp_, moveDown_);
    auto* saveRecipe = new QPushButton(QStringLiteral("Save as Landscape Material"), projectSettings_);
    settings->addRow(saveRecipe);
    exportPalette_=new QPushButton(QStringLiteral("Export Palette…"),projectSettings_);
    exportPalette_->setObjectName(QStringLiteral("LandscapeExportPalette"));
    exportPalette_->setToolTip(QStringLiteral("Save the layer settings and surface textures in one file."));
    settings->addRow(exportPalette_);
    connect(exportPalette_, &QPushButton::clicked, this, [this] {
        auto path=QFileDialog::getSaveFileName(this,QStringLiteral("Export Landscape Palette"),{},
            QStringLiteral("Phlosion Landscape Palette (*.phlandscape)"));
        if (path.isEmpty() || !onPaintEdit) return;
        if (!path.endsWith(QStringLiteral(".phlandscape"),Qt::CaseInsensitive))
            path += QStringLiteral(".phlandscape");
        const auto utf8=path.toUtf8();
        onPaintEdit({.operation=EditorLandscapePaintOperation::ExportPalette,.name=utf8.constData()});
    });
    paintForm->addRow(projectSettings_);

    paintTool_ = new QComboBox(paint);
    paintTool_->addItems({QStringLiteral("Paint"), QStringLiteral("Smooth Weights")});
    paintForm->addRow(QStringLiteral("Tool"), paintTool_);
    fill_ = new QPushButton(QStringLiteral("Fill Layer"), paint);
    clear_ = new QPushButton(QStringLiteral("Clear Layer"), paint);
    paintForm->addRow(fill_, clear_);

    layerSettings_ = new QWidget(paint);
    auto* layerForm = new QFormLayout(layerSettings_);
    layerForm->setContentsMargins(0, 0, 0, 0);
    layerName_ = new QLineEdit(layerSettings_);
    layerName_->setMaxLength(64);
    layerForm->addRow(QStringLiteral("Name"), layerName_);
    layerColor_ = new QPushButton(layerSettings_);
    layerColor_->setAccessibleName(QStringLiteral("Layer color"));
    layerForm->addRow(QStringLiteral("Color / Tint"), layerColor_);
    importAlbedo_ = new QPushButton(QStringLiteral("Import Color PNG…"), layerSettings_);
    importRelief_ = new QPushButton(QStringLiteral("Import Height PNG…"), layerSettings_);
    clearAlbedo_ = new QPushButton(QStringLiteral("Clear Color Tile"), layerSettings_);
    clearRelief_ = new QPushButton(QStringLiteral("Clear Height Tile"), layerSettings_);
    layerForm->addRow(importAlbedo_, clearAlbedo_);
    layerForm->addRow(importRelief_, clearRelief_);
    paintForm->addRow(layerSettings_);

    using Operation = EditorLandscapePaintOperation;
    connect(materialChoice_, &QComboBox::activated, this, [this](int index) {
        if (!onPaintEdit) return;
        if (index > static_cast<int>(EditorLandscapePaintMaterial::ProjectMaterials)) {
            const auto id = materialChoice_->itemData(index).toString().toUtf8();
            onPaintEdit({.operation=Operation::AssignRecipe, .name=id.constData()});
        } else {
            onPaintEdit({.operation=Operation::Material, .material=static_cast<EditorLandscapePaintMaterial>(index)});
        }
    });
    connect(blendChoice_, &QComboBox::activated, this, [this](int index) {
        if (onPaintEdit) onPaintEdit({.operation=Operation::Blend, .layer=selectedLayer(),
            .blend=static_cast<scene::LandscapeBlend>(index)});
    });
    connect(roughness_, &QDoubleSpinBox::editingFinished, this, [this] {
        const auto value = static_cast<float>(roughness_->value());
        if (onPaintEdit && value != paintInfo_.roughness)
            onPaintEdit({.operation=Operation::Roughness, .roughness=value});
    });
    connect(paint_, &QComboBox::currentIndexChanged, this, [this] {
        refreshPaintLayer();
        refreshControls();
        if (onModeChanged) onModeChanged();
    });
    connect(projectMaterial_, &QComboBox::activated, this, [this](int index) {
        const auto id = projectMaterial_->itemData(index).toString().toUtf8();
        if (onPaintEdit) onPaintEdit({.operation=Operation::ProjectMaterial, .layer=selectedLayer(), .name=id.constData()});
    });
    for (const auto& [button, operation] : std::array{
             std::pair{addTarget_,Operation::AddTarget}, std::pair{removeTarget_,Operation::RemoveTarget},
             std::pair{moveUp_,Operation::MoveTargetUp}, std::pair{moveDown_,Operation::MoveTargetDown}}) {
        connect(button, &QPushButton::clicked, this, [this,operation] {
            if (onPaintEdit) onPaintEdit({.operation=operation, .layer=selectedLayer()});
        });
    }
    connect(targetName_, &QLineEdit::editingFinished, this, [this] {
        const auto layer=selectedLayer();
        const auto changed=targetName_->text().trimmed();
        if (onPaintEdit&&layer<targets_.size()&&changed!=targets_[layer].name) {
            const auto name=changed.toUtf8();
            onPaintEdit({.operation=Operation::LayerName,.layer=layer,.name=name.constData()});
        }
    });
    connect(targetScale_, &QDoubleSpinBox::editingFinished, this, [this] {
        const auto layer=selectedLayer();
        const auto scale=static_cast<float>(targetScale_->value());
        if (onPaintEdit&&layer<targets_.size()&&scale!=targets_[layer].scale)
            onPaintEdit({.operation=Operation::TargetScale,.layer=layer,.scale=scale});
    });
    connect(targetOverlay_, &QCheckBox::clicked, this, [this](bool checked) {
        if (onPaintEdit) onPaintEdit({.operation=Operation::TargetOverlay,.layer=selectedLayer(),.overlay=checked});
    });
    connect(targetTint_, &QPushButton::clicked, this, [this] {
        const auto layer=selectedLayer();
        if (!onPaintEdit||layer>=targets_.size()) return;
        const auto& tint=targets_[layer].tint;
        const auto chosen=QColorDialog::getColor(QColor(tint[0],tint[1],tint[2]),this,QStringLiteral("Landscape Target Tint"));
        if (chosen.isValid()) onPaintEdit({.operation=Operation::LayerColor,.layer=layer,
            .color={chosen.red(),chosen.green(),chosen.blue()}});
    });
    connect(saveRecipe, &QPushButton::clicked, this, [this] {
        if (!onPaintEdit) return;
        bool confirmed=false;
        const auto name=QInputDialog::getText(this,QStringLiteral("Save Landscape Material"),
            QStringLiteral("Material name"),QLineEdit::Normal,{},&confirmed).trimmed().toUtf8();
        if (confirmed&&!name.isEmpty()) onPaintEdit({.operation=Operation::SaveRecipe,.name=name.constData()});
    });
    connect(paintTool_, &QComboBox::currentIndexChanged, this, [this] {
        if (onModeChanged) onModeChanged();
    });
    connect(fill_, &QPushButton::clicked, this,
            [this] { if (onPaintEdit) onPaintEdit({.operation=Operation::Fill, .layer=selectedLayer()}); });
    connect(clear_, &QPushButton::clicked, this,
            [this] { if (onPaintEdit) onPaintEdit({.operation=Operation::Clear, .layer=selectedLayer()}); });
    connect(layerName_, &QLineEdit::editingFinished, this, [this] {
        const auto layer = selectedLayer();
        const auto name = layerName_->text().trimmed().toUtf8();
        if (onPaintEdit && layer < layerLabels_.size() && name != layerLabels_[layer].toUtf8())
            onPaintEdit({.operation=Operation::LayerName, .layer=layer, .name=name.constData()});
    });
    connect(layerColor_, &QPushButton::clicked, this, [this] {
        const auto layer = selectedLayer();
        if (layer >= paintInfo_.layers.size()) return;
        const auto& rgb = paintInfo_.layers[layer].color;
        const auto color = QColorDialog::getColor(QColor(rgb[0], rgb[1], rgb[2]), this, QStringLiteral("Layer Color"));
        if (color.isValid() && onPaintEdit) onPaintEdit({.operation=Operation::LayerColor, .layer=layer,
            .color={color.red(), color.green(), color.blue()}});
    });
    connect(importAlbedo_, &QPushButton::clicked, this, [this] { importPaintTile(false); });
    connect(importRelief_, &QPushButton::clicked, this, [this] { importPaintTile(true); });
    connect(clearAlbedo_, &QPushButton::clicked, this,
            [this] { if (onPaintEdit) onPaintEdit({.operation=Operation::Albedo, .layer=selectedLayer()}); });
    connect(clearRelief_, &QPushButton::clicked, this,
            [this] { if (onPaintEdit) onPaintEdit({.operation=Operation::Relief, .layer=selectedLayer()}); });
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

std::size_t LandscapePanel::selectedLayer() const {
    return static_cast<std::size_t>(std::max(0, paint_->currentIndex()));
}

void LandscapePanel::refreshPaint(const EditorLandscapePaintInfo& info, const EditorLandscapeProjectMaterials& library,
                                  const EditorLandscapeMaterialStack& stack, bool portable) {
    const auto oldSelection=selectedLayer();
    const auto oldId=oldSelection<targets_.size()?targets_[oldSelection].id:QString{};
    const bool enteringProject=paintInfo_.material!=EditorLandscapePaintMaterial::ProjectMaterials&&
        info.material==EditorLandscapePaintMaterial::ProjectMaterials;
    paintInfo_=info;
    portable_=portable;
    expandedProject_=portable_||!stack.catalog.empty();
    const auto catalog=expandedProject_?stack.catalog:library.catalog;
    const bool project=info.material==EditorLandscapePaintMaterial::ProjectMaterials;
    const QSignalBlocker materialBlocker(materialChoice_), blendBlocker(blendChoice_), brushBlocker(paint_);
    while (materialChoice_->count()>3) materialChoice_->removeItem(3);
    if (portable_||!catalog.empty()||project)
        materialChoice_->addItem(portable_?QStringLiteral("Custom layered material"):QStringLiteral("Project Landscape Materials"));
    for (const auto& recipe:stack.recipes)
        materialChoice_->addItem(QString::fromUtf8(recipe.name),QString::fromUtf8(recipe.id));
    auto materialIndex=static_cast<int>(info.material);
    if (project&&stack.recipe&&*stack.recipe) {
        const int recipe=materialChoice_->findData(QString::fromUtf8(stack.recipe));
        if (recipe>0) materialIndex=recipe;
    }
    materialChoice_->setCurrentIndex(materialIndex);
    const QSignalBlocker projectBlocker(projectMaterial_);
    projectMaterial_->clear();
    projectMaterial_->addItem(QStringLiteral("None"), QString{});
    for (const auto& item:catalog)
        projectMaterial_->addItem(QString::fromUtf8(item.name),QString::fromUtf8(item.id));
    targets_.clear();
    if (expandedProject_) {
        for (const auto& layer:stack.targets)
            targets_.push_back({QString::fromUtf8(layer.id),QString::fromUtf8(layer.name),QString::fromUtf8(layer.material),
                layer.blend,layer.overlay,layer.scale,layer.tint});
    } else if (project) {
        for (int i=0;i<static_cast<int>(library.assigned.size());++i) {
            const auto name=i==0?QStringLiteral("Base"):QStringLiteral("Layer %1").arg(i);
            targets_.push_back({name,name,QString::fromUtf8(library.assigned[i]),info.blend});
        }
    }
    paint_->clear();
    if (project) {
        int selected=enteringProject?0:static_cast<int>(oldSelection);
        constexpr std::array legacy{scene::LandscapeTool::PaintBase,scene::LandscapeTool::PaintLayerOne,scene::LandscapeTool::PaintLayerTwo};
        for (std::size_t i=0;i<targets_.size();++i) {
            const auto& layer=targets_[i];
            const auto surface=projectMaterial_->findData(layer.material);
            auto label=layer.name;
            if (!expandedProject_)
                label+=QStringLiteral(" / ")+(surface>=0?projectMaterial_->itemText(surface):QStringLiteral("Unavailable"));
            else if (layer.material.isEmpty()) label+=QStringLiteral(" (unassigned)");
            addTool(*paint_,label,expandedProject_?scene::landscapeTargetTool(scene::LandscapeTool::ProjectPaint,i):legacy[i]);
            if (!oldId.isEmpty()&&layer.id==oldId) selected=static_cast<int>(i);
        }
        if (!targets_.empty()) paint_->setCurrentIndex(std::min(selected,paint_->count()-1));
    } else {
        constexpr std::array tools{scene::LandscapeTool::Sand,scene::LandscapeTool::Gravel};
        for (std::size_t i=0;i<layerLabels_.size();++i) {
            layerLabels_[i]=QString::fromUtf8(info.layers[i].name);
            addTool(*paint_,layerLabels_[i],tools[i]);
            const auto& rgb=info.layers[i].color;
            QPixmap swatch(14,14);
            swatch.fill(QColor(rgb[0],rgb[1],rgb[2]));
            paint_->setItemIcon(static_cast<int>(i),QIcon(swatch));
        }
        paint_->setCurrentIndex(static_cast<int>(std::min(oldSelection,layerLabels_.size()-1)));
    }
    blendChoice_->setItemText(1,project?QStringLiteral("Microblend"):QStringLiteral("Height"));
    blendChoice_->setToolTip(project?QStringLiteral("Microblend adds the material's fine detail where layers meet.")
                                   :QStringLiteral("Height uses layer relief where painted weights overlap."));
    blendChoice_->setCurrentIndex(static_cast<int>(info.blend));
    if (!roughness_->hasFocus()) roughness_->setValue(info.roughness);
    refreshPaintLayer();
    refreshControls();
}

void LandscapePanel::refreshPaintLayer() {
    const auto layer = selectedLayer();
    if (paintInfo_.material == EditorLandscapePaintMaterial::ProjectMaterials) {
        if (layer>=targets_.size()) return;
        const auto& target=targets_[layer];
        const QSignalBlocker blocker(projectMaterial_), blendBlocker(blendChoice_), overlayBlocker(targetOverlay_);
        projectMaterial_->setCurrentIndex(std::max(0,projectMaterial_->findData(target.material)));
        blendChoice_->setCurrentIndex(static_cast<int>(target.blend));
        if (!targetName_->hasFocus()) targetName_->setText(target.name);
        if (!targetScale_->hasFocus()) targetScale_->setValue(target.scale);
        targetOverlay_->setChecked(target.overlay);
        targetOverlay_->setEnabled(layer!=0);
        targetTint_->setText(QColor(target.tint[0],target.tint[1],target.tint[2]).name().toUpper());
        removeTarget_->setEnabled(layer>0);
        moveUp_->setEnabled(layer>1);
        moveDown_->setEnabled(layer>0&&layer+1<targets_.size());
        addTarget_->setEnabled(targets_.size()<scene::kLandscapeTargetLimit);
        return;
    }
    if (!layerName_->hasFocus()) layerName_->setText(layerLabels_[layer]);
    const auto& info = paintInfo_.layers[layer];
    const QColor color(info.color[0], info.color[1], info.color[2]);
    layerColor_->setText(color.name().toUpper());
    importAlbedo_->setText(info.hasAlbedo ? QStringLiteral("Replace Color PNG…") : QStringLiteral("Import Color PNG…"));
    importRelief_->setText(info.hasRelief ? QStringLiteral("Replace Height PNG…") : QStringLiteral("Import Height PNG…"));
    clearAlbedo_->setEnabled(info.hasAlbedo);
    clearRelief_->setEnabled(info.hasRelief);
}

void LandscapePanel::importPaintTile(bool relief) {
    if (!onPaintEdit || paintInfo_.material != EditorLandscapePaintMaterial::Custom) return;
    const auto file = QFileDialog::getOpenFileName(this, relief ? QStringLiteral("Import Layer Height PNG")
        : QStringLiteral("Import Layer Color PNG"), {}, QStringLiteral("PNG images (*.png)"));
    if (file.isEmpty()) return;
    QImageReader reader(file, "png");
    const auto size = reader.size();
    if (!size.isValid() || size.width() > 4096 || size.height() > 4096) {
        status_->setText(QStringLiteral("Choose a PNG up to 4096 pixels per side."));
        return;
    }
    constexpr int edge = scene::LandscapePaintLayer::tileSize;
    const int rowBytes = edge * (relief ? 1 : 3);
    const auto image = reader.read().scaled(edge, edge, Qt::IgnoreAspectRatio, Qt::SmoothTransformation)
        .convertToFormat(relief ? QImage::Format_Grayscale8 : QImage::Format_RGB888);
    if (image.isNull()) {
        status_->setText(QStringLiteral("Could not read the PNG tile."));
        return;
    }
    std::vector<std::uint8_t> pixels;
    pixels.reserve(static_cast<std::size_t>(rowBytes) * edge);
    for (int y = 0; y < edge; ++y) {
        const auto* row = image.constScanLine(y);
        pixels.insert(pixels.end(), row, row + rowBytes);
    }
    onPaintEdit({.operation=relief ? EditorLandscapePaintOperation::Relief : EditorLandscapePaintOperation::Albedo,
                 .layer=selectedLayer(), .pixels=pixels});
}

void LandscapePanel::importSurface() {
    if (!onPaintEdit) return;
    QDialog dialog(this);
    dialog.setWindowTitle(QStringLiteral("Import Landscape Surface"));
    auto* form=new QFormLayout(&dialog);
    auto* name=new QLineEdit(&dialog);
    name->setMaxLength(64);
    form->addRow(QStringLiteral("Name"),name);
    constexpr std::array labels{"Albedo","Normal (optional)","Roughness (optional)","Microblend (optional)"};
    std::array<QLineEdit*,4> paths{};
    for (std::size_t i=0;i<paths.size();++i) {
        auto* row=new QWidget(&dialog);
        auto* layout=new QHBoxLayout(row);
        layout->setContentsMargins(0,0,0,0);
        paths[i]=new QLineEdit(row);
        auto* browse=new QPushButton(QStringLiteral("Browse…"),row);
        layout->addWidget(paths[i]);
        layout->addWidget(browse);
        form->addRow(QString::fromLatin1(labels[i]),row);
        connect(browse,&QPushButton::clicked,&dialog,[&,i] {
            const auto path=QFileDialog::getOpenFileName(&dialog,QString::fromLatin1(labels[i]),{},
                QStringLiteral("Image files (*.png *.jpg *.jpeg *.tif *.tiff *.bmp)"));
            if (!path.isEmpty()) paths[i]->setText(path);
        });
    }
    auto* buttons=new QDialogButtonBox(QDialogButtonBox::Ok|QDialogButtonBox::Cancel,&dialog);
    form->addRow(buttons);
    const auto check=[&] {
        buttons->button(QDialogButtonBox::Ok)->setEnabled(
            !name->text().trimmed().isEmpty() && !paths.front()->text().isEmpty());
    };
    connect(name,&QLineEdit::textChanged,&dialog,check);
    connect(paths.front(),&QLineEdit::textChanged,&dialog,check);
    connect(buttons,&QDialogButtonBox::accepted,&dialog,&QDialog::accept);
    connect(buttons,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);
    check();
    if (dialog.exec()!=QDialog::Accepted) return;
    const auto label=name->text().trimmed().toUtf8();
    EditorLandscapePaintEdit edit{.operation=EditorLandscapePaintOperation::ImportSurface,.name=label.constData()};
    std::array<QImage,4> images;
    for (std::size_t i=0;i<paths.size();++i) {
        if (paths[i]->text().isEmpty()) continue;
        QImageReader reader(paths[i]->text());
        const auto extent=reader.size();
        if (extent.isValid() && extent.width()<=2048 && extent.height()<=2048)
            images[i]=reader.read().convertToFormat(QImage::Format_RGBA8888);
        if (images[i].isNull() || images[i].width()>2048 || images[i].height()>2048) {
            QMessageBox::warning(this,QStringLiteral("Landscape Surface"),
                QStringLiteral("Choose a readable image up to 2048 × 2048 pixels for %1.").arg(QString::fromLatin1(labels[i])));
            return;
        }
        edit.surfaceImages[i]={images[i].width(),images[i].height(),
            {images[i].constBits(),static_cast<std::size_t>(images[i].sizeInBytes())}};
    }
    onPaintEdit(edit);
}

void LandscapePanel::refreshControls() {
    const bool enabled = editing_ && info_.available;
    tabs_->setEnabled(enabled);
    sculpt_->setEnabled(info_.exists);
    const bool project = paintInfo_.material == EditorLandscapePaintMaterial::ProjectMaterials;
    const bool baseAssigned=!targets_.empty()&&!targets_.front().material.isEmpty();
    const bool canPaint=project?baseAssigned&&selectedLayer()<targets_.size()&&!targets_[selectedLayer()].material.isEmpty()
                               :!material_||!material_->isEmpty();
    paint_->setEnabled(info_.exists && (project || canPaint));
    paintSetup_->setVisible(bool(onPaintEdit) && info_.exists);
    importPalette_->setVisible(portable_ && bool(onPaintEdit));
    importSurface_->setVisible(portable_ && bool(onPaintEdit));
    exportPalette_->setVisible(portable_);
    exportPalette_->setEnabled(baseAssigned && std::ranges::all_of(targets_,[](const auto& target) {
        return !target.material.isEmpty();
    }));
    blendChoice_->setEnabled(project || canPaint);
    roughness_->setEnabled(canPaint);
    roughness_->setVisible(!project);
    static_cast<QFormLayout*>(roughness_->parentWidget()->layout())->labelForField(roughness_)->setVisible(!project);
    projectSettings_->setVisible(info_.exists&&project&&expandedProject_&&!targets_.empty());
    projectMaterial_->setVisible(info_.exists && project);
    static_cast<QFormLayout*>(projectMaterial_->parentWidget()->layout())->labelForField(projectMaterial_)->setVisible(info_.exists && project);
    paintTool_->setVisible(bool(onPaintEdit) && info_.exists && canPaint);
    fill_->setVisible(bool(onPaintEdit) && info_.exists && canPaint);
    clear_->setVisible(bool(onPaintEdit) && info_.exists && canPaint && (!project || selectedLayer() != 0));
    layerSettings_->setVisible(info_.exists && canPaint && paintInfo_.material == EditorLandscapePaintMaterial::Custom);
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
    else if (tabs_->currentIndex() == 2 && project && !canPaint)
        status_->setText(!baseAssigned ? QStringLiteral("Assign a material to the Base layer first.")
            : QStringLiteral("Assign a material to the selected layer."));
    else if (tabs_->currentIndex() == 2 && !canPaint)
        status_->setText(onPaintEdit ? QStringLiteral("Choose a material above to see its target layers.")
            : QStringLiteral("Choose a paint material in the Landscape Inspector."));
    else if (!tool) status_->setText(QStringLiteral("%1 × %2 samples at %3 m spacing")
        .arg(info_.columns).arg(info_.rows).arg(info_.spacing) + QStringLiteral("\nOrigin X %1, Y %2, Z %3 m")
        .arg(info_.origin[0]).arg(info_.origin[1]).arg(info_.origin[2]));
    else if (tool->tool == scene::LandscapeTool::Flatten)
        status_->setText(QStringLiteral("Drag to flatten toward the height where the stroke starts."));
    else if (tabs_->currentIndex() == 2 && paintInfo_.material == EditorLandscapePaintMaterial::Custom &&
             paintInfo_.blend == scene::LandscapeBlend::Height &&
             !paintInfo_.layers[0].hasRelief && !paintInfo_.layers[1].hasRelief)
        status_->setText(QStringLiteral("Import a Height PNG to add relief to the blend."));
    else if (tabs_->currentIndex() == 2 && paintTool_->currentIndex() == 0)
        status_->setText(QStringLiteral("Drag to paint the target layer. Shift-drag erases it."));
    else status_->setText(QStringLiteral("Drag on the landscape. Each stroke is one undo step."));
}

std::optional<scene::LandscapeBrush> LandscapePanel::brush(bool erase) const {
    if (!editing_ || !info_.available || !info_.exists || tabs_->currentIndex() == 0) return {};
    const bool project = paintInfo_.material == EditorLandscapePaintMaterial::ProjectMaterials;
    if (tabs_->currentIndex() == 2) {
        if (project&&(targets_.empty()||selectedLayer()>=targets_.size()||
            targets_.front().material.isEmpty()||targets_[selectedLayer()].material.isEmpty())) return {};
        if (!project && material_ && material_->isEmpty()) return {};
    }
    auto tool = static_cast<scene::LandscapeTool>((tabs_->currentIndex() == 1 ? sculpt_ : paint_)->currentData().toInt());
    if (tabs_->currentIndex() == 2) {
        if (project&&expandedProject_) {
            const auto action=paintTool_->currentIndex()==1?scene::LandscapeTool::ProjectSmooth
                :erase?scene::LandscapeTool::ProjectErase:scene::LandscapeTool::ProjectPaint;
            if (selectedLayer()==0&&action!=scene::LandscapeTool::ProjectPaint) return {};
            tool=scene::landscapeTargetTool(action,selectedLayer());
        } else if (paintTool_->currentIndex() == 1) tool = scene::LandscapeTool::SmoothWeights;
        else if (erase && project) {
            if (tool == scene::LandscapeTool::PaintBase) return {};
            tool = tool == scene::LandscapeTool::PaintLayerOne ? scene::LandscapeTool::EraseLayerOne : scene::LandscapeTool::EraseLayerTwo;
        } else if (erase) tool = tool == scene::LandscapeTool::Sand ? scene::LandscapeTool::Gravel : scene::LandscapeTool::Sand;
    }
    return scene::LandscapeBrush{tool,
        static_cast<float>(radius_->value()), static_cast<float>(strength_->value())};
}

} // namespace engine::editor::qt
