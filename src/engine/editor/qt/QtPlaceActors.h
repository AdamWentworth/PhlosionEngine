#pragma once

#include "engine/editor/EditorAssetPlacement.h"

#include <QStringList>
#include <QWidget>

#include <functional>
#include <vector>

class QLabel;
class QLineEdit;
class QListWidget;
class QTreeWidget;

namespace engine::editor::qt {

inline constexpr char kPlaceActorDragMime[] = "application/x-phlosion-place-actor";

struct PlaceActorHistory {
    QStringList favorites;
    QStringList recent;
};

class PlaceActors final : public QWidget {
public:
    PlaceActors(PlaceActorHistory history, bool viewportDrop, QWidget* parent);
    void setCatalog(EditorPlaceActorCatalog catalog);
    void setSceneEditing(bool enabled);
    void recordPlacement(const QString& id);

    std::function<void(const QString&)> onPlace;
    std::function<void(const PlaceActorHistory&)> onHistoryChanged;
    qsizetype classCount() const;

private:
    struct Entry {
        QString id, name, category;
        bool operator==(const Entry&) const = default;
    };

    void refreshCategories();
    void refreshClasses();
    void toggleFavorite(const QString& id);

    std::vector<Entry> catalog_;
    PlaceActorHistory history_;
    QString category_;
    QListWidget* categories_ = nullptr;
    QLineEdit* search_ = nullptr;
    QTreeWidget* classes_ = nullptr;
    QLabel* status_ = nullptr;
    bool sceneEditing_ = true;
    bool viewportDrop_ = false;
};

} // namespace engine::editor::qt
