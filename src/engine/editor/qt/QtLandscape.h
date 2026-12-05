#pragma once

#include "engine/editor/EditorLandscape.h"

#include <QWidget>

#include <array>
#include <functional>

class QComboBox;
class QDoubleSpinBox;
class QLabel;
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
    std::optional<scene::LandscapeBrush> brush() const;

    std::function<void(const EditorLandscapeCreate&)> onCreate;
    std::function<void()> onRemove, onFrame, onModeChanged;

private:
    EditorLandscapeCreate request() const;
    void importHeightmap();
    void refreshControls();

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
};

} // namespace engine::editor::qt
