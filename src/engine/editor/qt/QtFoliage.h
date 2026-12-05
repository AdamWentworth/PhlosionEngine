#pragma once

#include "engine/editor/EditorFoliage.h"

#include <QWidget>

#include <functional>
#include <optional>

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QDragEnterEvent;
class QDropEvent;
class QLabel;
class QListWidget;

namespace engine::editor::qt {

class FoliagePanel final : public QWidget {
public:
    explicit FoliagePanel(QWidget* parent = nullptr);
    void refresh(const EditorFoliageInfo& info, bool editable);
    std::optional<EditorFoliageBrush> brush(bool eraseModifier = false) const;

    std::function<void()> onBrushChanged;

protected:
    void dragEnterEvent(QDragEnterEvent*) override;
    void dropEvent(QDropEvent*) override;

private:
    struct Type {
        QString id, name;
        std::size_t instances = 0;
        bool inPalette = true, enabled = true;
    };
    void buildPalette();
    void addType(const QString& id);

    std::vector<Type> types_;
    QComboBox* tool_ = nullptr;
    QComboBox* add_ = nullptr;
    QDoubleSpinBox *radius_ = nullptr, *density_ = nullptr, *minScale_ = nullptr, *maxScale_ = nullptr;
    QCheckBox *landscape_ = nullptr, *ground_ = nullptr, *yaw_ = nullptr;
    QListWidget* palette_ = nullptr;
    QLabel* status_ = nullptr;
};

} // namespace engine::editor::qt
