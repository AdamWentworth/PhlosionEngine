#include "../src/engine/editor/qt/QtPlaceActors.h"

#include <QApplication>
#include <QImage>
#include <QLineEdit>
#include <QListWidget>
#include <QMimeData>
#include <QTreeWidget>

#include <algorithm>
#include <iostream>
#include <vector>
#include <memory>
#include <stdexcept>

using engine::editor::EditorPlaceActorEntry;
using engine::editor::kEditorPlaceActorAllClasses;
using engine::editor::qt::PlaceActorHistory;
using engine::editor::qt::PlaceActors;
using engine::editor::qt::kPlaceActorDragMime;

#define CHECK(condition) do { if (!(condition)) throw std::runtime_error(#condition); } while (false)

int main(int argc, char** argv) try {
    QApplication application(argc, argv);
    const EditorPlaceActorEntry catalog[]{
        {"player-start", "Player Start", "Basic"},
        {"point-light", "Point Light", "Basic"},
        {"point-light", "Point Light", "Lights"},
        {"prefab/city-door", "City Door", kEditorPlaceActorAllClasses},
        {"speaker", "Ambient Sound", kEditorPlaceActorAllClasses},
        {"audio-volume", "Audio Volume", "Volumes"},
        {"rail", "Rail Camera", "Cinematics"},
        {"primitive/cube", "Cube", "Shapes"},
        {"primitive/sphere", "Sphere", "Shapes"},
        {"primitive/cylinder", "Cylinder", "Shapes"},
        {"primitive/cone", "Cone", "Shapes"},
        {"primitive/plane", "Plane", "Shapes"},
        {"extension", "Project Actor", "Project Tools"}
    };
    PlaceActors panel({}, true, nullptr);
    panel.setCatalog({catalog, std::size(catalog)});
    auto* categories = panel.findChild<QListWidget*>(QStringLiteral("PlaceActorCategories"));
    auto* search = panel.findChild<QLineEdit*>(QStringLiteral("PlaceActorSearch"));
    auto* classes = panel.findChild<QTreeWidget*>(QStringLiteral("PlaceActorClasses"));
    CHECK(categories && search && classes);
    CHECK(categories->currentItem()->text() == QStringLiteral("Basic"));
    CHECK(panel.classCount() == 12 && classes->topLevelItemCount() == 2);
    for(int i=0;i<categories->count();++i) CHECK(!categories->item(i)->icon().isNull());
    CHECK(classes->topLevelItem(0)->text(0) == QStringLiteral("Player Start"));

    const auto changeCategory = [&](const QString& category) {
        const auto matches = categories->findItems(category, Qt::MatchExactly);
        CHECK(matches.size() == 1);
        categories->setCurrentItem(matches.front());
    };

    for (const auto* shelf : {"Audio", "Prefabs", "Props"}) {
        CHECK(categories->findItems(QString::fromLatin1(shelf), Qt::MatchExactly).isEmpty());
    }
    changeCategory(QStringLiteral("All Classes"));
    CHECK(classes->topLevelItemCount() == panel.classCount());
    search->setText(QStringLiteral("ambient sound"));
    CHECK(classes->topLevelItemCount() == 1 && classes->topLevelItem(0)->text(0) == QStringLiteral("Ambient Sound"));
    changeCategory(QStringLiteral("Volumes"));
    CHECK(classes->topLevelItemCount() == 1 && classes->topLevelItem(0)->text(0) == QStringLiteral("Audio Volume"));

    changeCategory(QStringLiteral("Cine"));
    CHECK(classes->topLevelItemCount() == 1 && classes->topLevelItem(0)->text(0) == QStringLiteral("Rail Camera"));
    changeCategory(QStringLiteral("Shapes"));
    CHECK(classes->topLevelItemCount() == 5);
    std::vector<QImage> shapeIcons;
    for (int index = 0; index < classes->topLevelItemCount(); ++index) {
        auto image = classes->topLevelItem(index)->icon(0).pixmap(18, 18).toImage();
        CHECK(!image.isNull() && std::ranges::find(shapeIcons, image) == shapeIcons.end());
        shapeIcons.push_back(std::move(image));
    }
    search->setText(QStringLiteral("cylinder"));
    CHECK(classes->topLevelItemCount() == 1);
    CHECK(classes->topLevelItem(0)->icon(0).pixmap(18, 18).toImage() == shapeIcons[2]);
    search->setText(QStringLiteral("point LIGHT"));
    CHECK(classes->topLevelItemCount() == 1);
    const std::unique_ptr<QMimeData> mime(classes->model()->mimeData({classes->model()->index(0, 0)}));
    CHECK(mime && mime->data(QString::fromLatin1(kPlaceActorDragMime)) == "point-light");
    PlaceActorHistory history;
    panel.onHistoryChanged = [&](const PlaceActorHistory& updated) { history = updated; };
    classes->itemClicked(classes->topLevelItem(0), 1);
    changeCategory(QStringLiteral("Favorites"));
    CHECK(search->text().isEmpty() && classes->topLevelItemCount() == 1);
    CHECK(history.favorites == QStringList{QStringLiteral("point-light")});

    QString placed;
    panel.onPlace = [&](const QString& id) { placed = id; };
    classes->itemActivated(classes->topLevelItem(0), 0);
    CHECK(placed == QStringLiteral("point-light") && history.recent.isEmpty());
    panel.recordPlacement(placed);
    panel.recordPlacement(QStringLiteral("prefab/city-door"));
    panel.recordPlacement(placed);
    CHECK(history.recent.size() == 2 && history.recent.front() == placed);
    changeCategory(QStringLiteral("Recent"));
    CHECK(classes->topLevelItemCount() == 2);
    CHECK(classes->topLevelItem(0)->text(0) == QStringLiteral("Point Light"));
    panel.setSceneEditing(false);
    placed.clear();
    classes->itemActivated(classes->topLevelItem(0), 0);
    CHECK(placed.isEmpty() && !classes->isEnabled());
    panel.setSceneEditing(true);
    search->setText(QStringLiteral("prefab door"));
    CHECK(classes->topLevelItemCount() == 1);
    classes->itemClicked(classes->topLevelItem(0), 1);
    changeCategory(QStringLiteral("Favorites"));
    CHECK(classes->topLevelItemCount() == 2 && history.favorites.contains(QStringLiteral("prefab/city-door")));

    PlaceActors restored(history, true, nullptr);
    restored.setCatalog({catalog, 1});
    CHECK(restored.classCount() == 1);
    auto* restoredCategories = restored.findChild<QListWidget*>(QStringLiteral("PlaceActorCategories"));
    auto* restoredClasses = restored.findChild<QTreeWidget*>(QStringLiteral("PlaceActorClasses"));
    restoredCategories->setCurrentItem(restoredCategories->findItems(QStringLiteral("Recent"), Qt::MatchExactly).front());
    CHECK(restoredClasses->topLevelItemCount() == 0);
    restored.setCatalog({catalog, std::size(catalog)});
    CHECK(restoredClasses->topLevelItemCount() == 2);
    std::cout << "Place Actors search, drag payload, favorites, recent, and scene availability passed\n";
    return 0;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
