#pragma once

#include "engine/editor/EditorLandscape.h"

#include <QWidget>

#include <array>
#include <functional>

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QSpinBox;
class QTabWidget;

namespace engine::editor::qt {

struct LandscapeHeightmap {
    int columns = 0, rows = 0;
    std::vector<float> heights;
};
std::optional<LandscapeHeightmap> loadLandscapeHeightmap(const QString& path, float relief, QString& error);

class LandscapePanel final : public QWidget {
public:
    explicit LandscapePanel(QWidget* parent);
    void refresh(const EditorLandscapeInfo&, bool sceneEditing, std::optional<QString> material = {});
    void refreshPaint(const EditorLandscapePaintInfo&, const EditorLandscapeProjectMaterials& = {},
                      const EditorLandscapeMaterialStack& = {}, bool portable = false);
    std::optional<scene::LandscapeBrush> brush(bool erase = false) const;

    std::function<void(const EditorLandscapeCreate&)> onCreate;
    std::function<void(const EditorLandscapePaintEdit&)> onPaintEdit;
    std::function<void()> onRemove, onFrame, onModeChanged;

private:
    EditorLandscapeCreate request() const;
    void importHeightmap();
    void refreshControls();
    void refreshPaintLayer();
    void importPaintTile(bool relief);
    void importSurface();

    EditorLandscapeInfo info_;
    std::optional<QString> material_;
    bool editing_ = false;
    bool defaultsSet_ = false;
    QTabWidget* tabs_ = nullptr;
    QLabel* status_ = nullptr;
    QLabel* materialLabel_ = nullptr;
    QWidget* newTerrain_ = nullptr;
    QWidget* brushSettings_ = nullptr;
    QPushButton *remove_ = nullptr, *frame_ = nullptr;
    std::array<QPushButton*, 2> openManage_{};
    QSpinBox *columns_ = nullptr, *rows_ = nullptr;
    QDoubleSpinBox *spacing_ = nullptr, *relief_ = nullptr, *radius_ = nullptr, *strength_ = nullptr;
    std::array<QDoubleSpinBox*, 3> origin_{};
    QComboBox *sculpt_ = nullptr, *paint_ = nullptr;
    QComboBox *materialChoice_ = nullptr, *blendChoice_ = nullptr, *paintTool_ = nullptr;
    QWidget *paintSetup_ = nullptr, *layerSettings_ = nullptr;
    QLineEdit* layerName_ = nullptr;
    QDoubleSpinBox* roughness_ = nullptr;
    QPushButton *fill_ = nullptr, *clear_ = nullptr, *layerColor_ = nullptr;
    QPushButton *importAlbedo_ = nullptr, *importRelief_ = nullptr, *clearAlbedo_ = nullptr, *clearRelief_ = nullptr;
    EditorLandscapePaintInfo paintInfo_;
    QComboBox* projectMaterial_ = nullptr;
    QWidget* projectSettings_ = nullptr;
    QPushButton *importPalette_ = nullptr, *exportPalette_ = nullptr, *importSurface_ = nullptr;
    QLineEdit* targetName_ = nullptr;
    QDoubleSpinBox* targetScale_ = nullptr;
    QCheckBox* targetOverlay_ = nullptr;
    QPushButton *targetTint_ = nullptr, *addTarget_ = nullptr, *removeTarget_ = nullptr;
    QPushButton *moveUp_ = nullptr, *moveDown_ = nullptr;
    struct ProjectTarget {
        QString id, name, material;
        scene::LandscapeBlend blend = scene::LandscapeBlend::Weight;
        bool overlay = false;
        float scale = 1;
        std::array<int, 3> tint{};
    };
    std::vector<ProjectTarget> targets_;
    bool expandedProject_ = false;
    bool portable_ = false;
    std::array<QString, 2> layerLabels_;
    std::size_t selectedLayer() const;
};

} // namespace engine::editor::qt
