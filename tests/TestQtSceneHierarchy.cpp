#include "engine/editor/EditorProjectPlugin.h"
#include "engine/editor/qt/QtSceneHierarchy.h"

#include <QApplication>
#include <QLineEdit>
#include <QMenu>
#include <QToolButton>
#include <QTreeWidget>
#include <QTreeWidgetItemIterator>

#include <algorithm>
#include <iostream>
#include <utility>
#include <vector>

namespace {

using namespace engine::editor;

class SceneRuntime final : public IEditorProjectRuntime {
public:
    bool open(const EditorProjectOpenContext&, std::string*) override { return true; }
    void prewarm(IRenderBackend&, const EditorProjectCameraContext&) override {}
    void update(float) override {}
    void render(const EditorProjectRenderContext&) override {}
    EditorProjectStats stats() const override { return {}; }
    const char* status() const noexcept override { return ""; }
    std::size_t layoutObjectCount() const noexcept override { return objects.size(); }
    EditorProjectLayoutObject layoutObject(std::size_t index) const noexcept override { return objects[index]; }

    std::vector<EditorProjectLayoutObject> objects{
        {.stableId = "yard", .displayName = "Courtyard", .typeName = "World"},
        {.stableId = "prop-lamp", .displayName = "Lamp", .typeName = "Mesh",
            .categoryPath = "Props/Lights", .capabilities = EditorProjectLayoutReparent},
        {.stableId = "prop-torch", .displayName = "Torch", .typeName = "VFX", .categoryPath = "Props/Lights",
            .capabilities = 0, .suppressed = true}
    };
};

QTreeWidgetItem* objectRow(QTreeWidget& tree, const QString& stableId) {
    for (QTreeWidgetItemIterator it(&tree); *it; ++it) {
        if ((*it)->data(0, Qt::UserRole).toString() == stableId) {
            return *it;
        }
    }
    return nullptr;
}

bool groupingAndFilter() {
    SceneRuntime runtime;
    qt::SceneHierarchy hierarchy(runtime);
    hierarchy.setScene(QStringLiteral("Test scene"));
    auto& tree = hierarchy.tree();
    auto* filter = hierarchy.findChild<QLineEdit*>();
    auto* lamp = objectRow(tree, QStringLiteral("prop-lamp"));
    auto* torch = objectRow(tree, QStringLiteral("prop-torch"));
    auto* yard = objectRow(tree, QStringLiteral("yard"));
    if (!filter || !lamp || !torch || !yard) {
        return false;
    }
    auto* lights = lamp->parent();
    auto* props = lights->parent();
    if (lights != torch->parent() || lights->text(0) != QStringLiteral("Lights")
        || props->text(0) != QStringLiteral("Props") || yard->parent() != tree.topLevelItem(0)
        || torch->text(0) != QStringLiteral("Torch (disabled)")
        || !lamp->flags().testFlag(Qt::ItemIsDragEnabled) || torch->flags().testFlag(Qt::ItemIsDragEnabled)
        || lights->icon(0).isNull() || lamp->icon(0).isNull() || torch->icon(0).isNull()
        || lamp->icon(0).pixmap(20, 20).toImage() == lights->icon(0).pixmap(20, 20).toImage()
        || lamp->icon(0).pixmap(20, 20).toImage() == torch->icon(0).pixmap(20, 20).toImage()) {
        return false;
    }
    hierarchy.selectObject("prop-lamp");
    lights->setExpanded(false);
    filter->setText(QStringLiteral("VFX"));
    if (!lamp->isHidden() || torch->isHidden() || !yard->isHidden() || !lights->isExpanded()
        || tree.currentItem() != lamp) {
        return false;
    }
    filter->clear();
    if (lamp->isHidden() || torch->isHidden() || yard->isHidden() || lights->isExpanded()) {
        return false;
    }
    filter->setText(QStringLiteral("pROPs"));
    if (lamp->isHidden() || torch->isHidden() || !yard->isHidden()) {
        return false;
    }
    hierarchy.selectObject("yard");
    if (!filter->text().isEmpty() || tree.currentItem() != yard || yard->isHidden()) {
        return false;
    }

    std::swap(runtime.objects[1], runtime.objects[2]);
    if (hierarchy.refresh({"prop-lamp"}) != QList<QByteArray>{"prop-lamp"}) {
        return false;
    }
    lamp = objectRow(tree, QStringLiteral("prop-lamp"));
    torch = objectRow(tree, QStringLiteral("prop-torch"));
    if (!lamp || !torch || tree.currentItem() != lamp || lamp->parent()->isExpanded()
        || lamp->parent()->child(0) != lamp) {
        return false;
    }
    std::swap(runtime.objects[1], runtime.objects[2]);
    runtime.objects[1].categoryPath = "Props/Outdoor";
    runtime.objects[1].displayName = "Garden Lamp";
    if (hierarchy.refresh({"prop-lamp"}, true) != QList<QByteArray>{"prop-lamp"}) {
        return false;
    }
    lamp = objectRow(tree, QStringLiteral("prop-lamp"));
    if (!lamp || tree.currentItem() != lamp || lamp->text(0) != QStringLiteral("Garden Lamp")
        || lamp->parent()->text(0) != QStringLiteral("Outdoor")) {
        return false;
    }
    filter->setText(QStringLiteral("prop-lamp"));
    runtime.objects[1].displayName = "Garden Beacon";
    if (hierarchy.refresh({"prop-lamp"}) != QList<QByteArray>{"prop-lamp"} || lamp->isHidden()
        || lamp->text(0) != QStringLiteral("Garden Beacon")) {
        return false;
    }
    runtime.objects.erase(runtime.objects.begin() + 1);
    if (!hierarchy.refresh({"prop-lamp"}).isEmpty() || tree.currentItem()
        || objectRow(tree, QStringLiteral("prop-lamp"))) {
        return false;
    }
    hierarchy.setScene(QStringLiteral("Alternate scene"));
    return tree.topLevelItemCount() == 1 && !tree.currentItem()
        && tree.topLevelItem(0)->text(0) == QStringLiteral("Alternate scene");
}

bool actorIconsAndTypeFilter() {
    SceneRuntime runtime;
    runtime.objects = {
        {.stableId = "start", .displayName = "Scout", .typeName = "Player Start", .categoryPath = "Gameplay/Starts"},
        {.stableId = "character", .displayName = "Guide", .typeName = "Skeletal Mesh"},
        {.stableId = "mesh", .displayName = "Stand", .typeName = "Static Mesh"},
        {.stableId = "sun", .displayName = "Sun", .typeName = "Directional Light"},
        {.stableId = "point", .displayName = "Bulb", .typeName = "Point Light"},
        {.stableId = "spot", .displayName = "Spot", .typeName = "Spot Light"},
        {.stableId = "area", .displayName = "Player Start Light", .typeName = "Area Light"},
        {.stableId = "sky", .displayName = "Fill", .typeName = "Sky Light"},
        {.stableId = "camera", .displayName = "View", .typeName = "Camera"},
        {.stableId = "zone", .displayName = "Interior View", .typeName = "Camera Zone"},
        {.stableId = "volume", .displayName = "Grade", .typeName = "Post Process Volume"},
        {.stableId = "trigger", .displayName = "Entry", .typeName = "Box Trigger"},
        {.stableId = "weather", .displayName = "Outdoor Rain", .typeName = "World Environment"},
        {.stableId = "audio", .displayName = "Ambience", .typeName = "Ambient Sound"},
        {.stableId = "effect", .displayName = "Smoke", .typeName = "VFX"},
        {.stableId = "door", .displayName = "Entrance", .typeName = "Hinged Door"},
        {.stableId = "plant", .displayName = "Scrub", .typeName = "Vegetation"},
        {.stableId = "unknown", .displayName = "Custom", .typeName = "Game Script"},
        {.stableId = "scout", .displayName = "Scout", .typeName = "Character", .targetKind = "player-character"},
        {.stableId = "guide", .displayName = "Guide", .typeName = "Character"},
        {.stableId = "guide-start", .displayName = "Guide Start", .typeName = "Character Start"},
        {.stableId = "approach", .displayName = "Field approach", .typeName = "Overworld spawns"},
        {.stableId = "battlefield", .displayName = "Battle arena", .typeName = "Battle area"},
        {.stableId = "anchor", .displayName = "Player Trainer", .typeName = "Battle Marker"},
        {.stableId = "cast", .displayName = "Companion", .typeName = "Battle Character"},
        {.stableId = "manager", .displayName = "Battle Manager", .typeName = "Battle Controller"},
        {.stableId = "exit", .displayName = "East Road North", .typeName = "Boundary point"},
        {.stableId = "marker", .displayName = "Station Marker Post", .typeName = "Marker post"},
        {.stableId = "puddle", .displayName = "Puddle Basin 2", .typeName = "Surface Volume"},
        {.stableId = "collision", .displayName = "Stand Collision", .typeName = "Collision Volume"},
        {.stableId = "exposure", .displayName = "Exposure", .typeName = "Exposure Settings"},
        {.stableId = "rain", .displayName = "Rain", .typeName = "Weather Controller"},
        {.stableId = "moon", .displayName = "Moon", .typeName = "Sky", .targetKind = "moon"},
        {.stableId = "moonlight", .displayName = "Moonlight", .typeName = "Directional Light", .targetKind = "moonlight"},
        {.stableId = "atmosphere", .displayName = "Sky", .typeName = "Sky Atmosphere"},
        {.stableId = "clock", .displayName = "Day and Night", .typeName = "Day/Night Controller"},
        {.stableId = "rock", .displayName = "Terrain Rock 2", .typeName = "Static Mesh", .targetKind = "rock"},
        {.stableId = "ground", .displayName = "Forecourt Ground", .typeName = "Static Mesh", .targetKind = "terrain"},
        {.stableId = "road", .displayName = "Worn Asphalt Road", .typeName = "Static Mesh", .targetKind = "road"},
        {.stableId = "building", .displayName = "Market Square", .typeName = "Static Mesh", .targetKind = "building"},
        {.stableId = "pump", .displayName = "Fuel Pump 2", .typeName = "Static Mesh", .targetKind = "fuel-pump"},
        {.stableId = "sign", .displayName = "Open Sign", .typeName = "Static Mesh", .targetKind = "sign"},
        {.stableId = "window", .displayName = "Sealed Window 2", .typeName = "Static Mesh", .targetKind = "window"},
        {.stableId = "fixture", .displayName = "Porch Fixture", .typeName = "Static Mesh", .targetKind = "light-fixture"}
    };
    qt::SceneHierarchy hierarchy(runtime);
    hierarchy.setParentLookup([](const char* id) { return QByteArrayView(id) == "character" ? QByteArray("start") : QByteArray{}; });
    hierarchy.setScene(QStringLiteral("Sample actor roles"));
    auto& tree = hierarchy.tree();
    QList<QImage> glyphs;
    for (const auto& actor : runtime.objects) {
        auto* row = objectRow(tree, QString::fromUtf8(actor.stableId));
        if (!row || row->icon(0).isNull()) return false;
        const auto image = row->icon(0).pixmap(18, 18).toImage();
        if (glyphs.contains(image)) {
            std::cerr << "Actor type has a duplicate glyph: " << actor.typeName << '\n';
            return false;
        }
        glyphs.append(image);
    }
    auto* pump = objectRow(tree, QStringLiteral("pump"));
    if (!pump) return false;
    const auto pumpGlyph = pump->icon(0).pixmap(18, 18).toImage();
    auto& pumpObject = *std::ranges::find_if(runtime.objects, [](const auto& row) {
        return QByteArrayView(row.stableId) == "pump";
    });
    pumpObject.displayName = "Reclaimed Dispenser";
    hierarchy.refresh({"pump"});
    if (pump->icon(0).pixmap(18, 18).toImage() != pumpGlyph || pump->text(1) != QStringLiteral("Static Mesh")) return false;
    pumpObject.suppressed = true;
    hierarchy.refresh({"pump"});
    if (pump->icon(0).pixmap(18, 18).toImage() == pumpGlyph) return false;
    auto* start = objectRow(tree, QStringLiteral("start"));
    auto* child = objectRow(tree, QStringLiteral("character"));
    auto* area = objectRow(tree, QStringLiteral("area"));
    auto* filter = hierarchy.findChild<QLineEdit*>();
    if (!start || !child || !area || !filter || child->parent() != start) return false;
    filter->setText(QStringLiteral("TYPE: Player Start"));
    if (start->isHidden() || !start->parent()->isExpanded() || !child->isHidden() || !area->isHidden()) return false;
    hierarchy.selectObject("character");
    if (!filter->text().isEmpty() || child->isHidden() || !child->isSelected()) return false;
    auto* folder = start->parent();
    folder->setExpanded(false);
    const auto closedGlyph = folder->icon(0).pixmap(18, 18).toImage();
    folder->setExpanded(true);
    if (folder->icon(0).pixmap(18, 18).toImage() == closedGlyph) return false;
    Q_EMIT tree.itemDoubleClicked(folder, 0);
    return !folder->isExpanded() && folder->icon(0).pixmap(18, 18).toImage() == closedGlyph;
}

bool naturalBranchOrdering() {
    SceneRuntime runtime;
    runtime.objects = {
        {.stableId = "pump-10", .displayName = "Pump 10", .typeName = "Mesh", .categoryPath = "Fuel Station"},
        {.stableId = "group-10", .displayName = "Panel", .typeName = "Mesh", .categoryPath = "Fuel Station/Set 10"},
        {.stableId = "pump-2b", .displayName = "pump 2", .typeName = "Mesh", .categoryPath = "Fuel Station"},
        {.stableId = "group-2", .displayName = "Panel", .typeName = "Mesh", .categoryPath = "Fuel Station/Set 2"},
        {.stableId = "pump-2a", .displayName = "PUMP 02", .typeName = "Mesh", .categoryPath = "Fuel Station"},
        {.stableId = "part-10", .displayName = "Valve 10", .typeName = "Mesh"},
        {.stableId = "part-2", .displayName = "valve 2", .typeName = "Mesh"},
        {.stableId = "part-large", .displayName = "Valve 100000000000000000000", .typeName = "Mesh"}
    };
    qt::SceneHierarchy hierarchy(runtime);
    hierarchy.setParentLookup([](const char* id) { return QByteArrayView(id).startsWith("part-") ? QByteArray("pump-10") : QByteArray{}; });
    hierarchy.setScene(QStringLiteral("Ordering"));
    auto& tree = hierarchy.tree();
    auto* pump = objectRow(tree, QStringLiteral("pump-10"));
    auto* branch = pump ? pump->parent() : nullptr;
    if (!branch || branch->childCount() != 5 || pump->childCount() != 3 ||
        branch->child(0)->text(0) != QStringLiteral("Set 2") ||
        branch->child(1)->text(0) != QStringLiteral("Set 10") ||
        branch->child(2)->data(0, Qt::UserRole).toByteArray() != "pump-2a" ||
        branch->child(3)->data(0, Qt::UserRole).toByteArray() != "pump-2b" ||
        branch->child(4) != pump ||
        pump->child(0)->data(0, Qt::UserRole).toByteArray() != "part-2" ||
        pump->child(1)->data(0, Qt::UserRole).toByteArray() != "part-10" ||
        pump->child(2)->data(0, Qt::UserRole).toByteArray() != "part-large") return false;
    QMenu down;
    hierarchy.addAttachmentSelectionActions(down, *pump);
    if (down.actions().size() != 1 || !down.actions().front()->text().contains("(3)")) return false;
    down.actions().front()->trigger();
    if (hierarchy.selectedObjectIds() != QList<QByteArray>{"part-10", "part-2", "part-large"}) return false;
    QMenu up;
    hierarchy.addAttachmentSelectionActions(up, *pump->child(1));
    if (up.actions().size() != 1) return false;
    up.actions().front()->trigger();
    if (hierarchy.selectedObjectIds() != QList<QByteArray>{"pump-10"}) return false;
    hierarchy.selectObject("pump-10");
    runtime.objects.front().displayName = "Pump 1";
    hierarchy.refresh({"pump-10"});
    if (branch->child(2) != pump || tree.currentItem() != pump || !pump->isSelected()) return false;
    runtime.objects.front().suppressed = true;
    hierarchy.refresh({"pump-10"});
    return branch->child(2) == pump && hierarchy.selectedObjectIds() == QList<QByteArray>{"pump-10"};
}

bool collapsedSceneOverview() {
    SceneRuntime runtime;
    runtime.objects = {
        {.stableId = "scout", .displayName = "Scout", .typeName = "Character"},
        {.stableId = "trigger", .displayName = "Trigger", .typeName = "Trigger", .categoryPath = "Weather"},
        {.stableId = "court", .displayName = "Forecourt Ground", .typeName = "Static Mesh"},
        {.stableId = "guide", .displayName = "Guide", .typeName = "Character", .categoryPath = "Characters"},
        {.stableId = "start", .displayName = "Player Start", .typeName = "Player Start"}
    };
    qt::SceneHierarchy hierarchy(runtime);
    hierarchy.setScene(QStringLiteral("Market Square"));
    auto* root = hierarchy.tree().topLevelItem(0);
    auto* actions = hierarchy.findChild<QToolButton*>();
    if (!actions || !actions->menu() || root->childCount() != 5 || root->text(1) != QStringLiteral("World")) return false;
    const QStringList expected{QStringLiteral("Characters"), QStringLiteral("Weather"),
        QStringLiteral("Forecourt Ground"), QStringLiteral("Player Start"), QStringLiteral("Scout")};
    for (int i = 0; i < expected.size(); ++i) {
        if (root->child(i)->text(0) != expected[i]) return false;
    }
    if (!root->isExpanded() || root->child(0)->isExpanded() || root->child(1)->isExpanded()) return false;
    actions->menu()->actions().first()->trigger();
    if (!root->child(0)->isExpanded() || !root->child(1)->isExpanded()) return false;
    actions->menu()->actions().last()->trigger();
    if (!root->isExpanded() || root->child(0)->isExpanded() || root->child(1)->isExpanded()
        || root->child(0)->text(1) != QStringLiteral("Folder")) return false;
    hierarchy.selectObject("guide");
    if (!root->child(0)->isExpanded() || root->child(1)->isExpanded()) return false;
    actions->menu()->actions().first()->trigger();
    return root->child(1)->isExpanded() && hierarchy.selectedObjectIds() == QList<QByteArray>{"guide"};
}

bool multiSelection() {
    SceneRuntime runtime;
    qt::SceneHierarchy hierarchy(runtime);
    hierarchy.setScene(QStringLiteral("Selection test"));
    hierarchy.selectObject("prop-lamp");
    hierarchy.selectObject("prop-torch", true);
    const QList<QByteArray> both{"prop-lamp", "prop-torch"};
    if (hierarchy.selectedObjectIds() != both) {
        std::cerr << "Toggling a second object must extend the selection.\n";
        return false;
    }
    auto* filter = hierarchy.findChild<QLineEdit*>();
    if (!filter) {
        return false;
    }
    filter->setText(QStringLiteral("lamp"));
    runtime.objects[2].categoryPath = "Props/Outdoor";
    if (hierarchy.refresh(both) != both || hierarchy.selectedObjectIds() != both) {
        std::cerr << "Refreshing a filtered hierarchy must preserve both selected IDs.\n";
        return false;
    }
    auto* torch = objectRow(hierarchy.tree(), QStringLiteral("prop-torch"));
    if (!torch || !torch->isHidden() || !torch->isSelected()) {
        std::cerr << "The filtered object must stay selected while hidden.\n";
        return false;
    }
    hierarchy.selectObject("prop-torch", true);
    if (!filter->text().isEmpty() || hierarchy.selectedObjectIds() != QList<QByteArray>{"prop-lamp"}) {
        std::cerr << "Toggling a hidden object must reveal and deselect it. Filter is "
                  << filter->text().toStdString() << ", selected:";
        for (const auto& id : hierarchy.selectedObjectIds()) {
            std::cerr << ' ' << id.constData();
        }
        std::cerr << '\n';
        return false;
    }
    hierarchy.selectObject("prop-torch", true);
    hierarchy.selectObject("prop-lamp");
    filter->setText(QStringLiteral("lamp"));
    if (hierarchy.refresh(both, true) != both || !filter->text().isEmpty()
        || torch->isHidden() || !torch->parent()->isExpanded() || hierarchy.selectedObjectIds() != both) {
        std::cerr << "Revealing instances must show every selected row, including those outside the current filter.\n";
        return false;
    }
    runtime.objects.erase(runtime.objects.begin() + 1);
    const QList<QByteArray> survivor{"prop-torch"};
    if (hierarchy.refresh(both) != survivor || hierarchy.selectedObjectIds() != survivor) {
        std::cerr << "Refreshing must keep only the surviving selected object.\n";
        return false;
    }
    hierarchy.selectObject({}, true);
    if (hierarchy.selectedObjectIds() != survivor) {
        std::cerr << "A Ctrl-click on empty space must leave selection intact.\n";
        return false;
    }
    hierarchy.selectObject({});
    if (!hierarchy.selectedObjectIds().isEmpty() || hierarchy.tree().currentItem()) {
        std::cerr << "Clicking empty space must clear selection and the current item.\n";
        return false;
    }
    return true;
}

bool selectBranchAndFilterResults() {
    SceneRuntime runtime;
    runtime.objects.push_back({.stableId = "post", .displayName = "Post", .typeName = "Mesh",
                               .categoryPath = "Props"});
    qt::SceneHierarchy hierarchy(runtime);
    hierarchy.setParentLookup([](const char* id) {
        return QByteArrayView(id) == "prop-torch" ? QByteArray("prop-lamp") : QByteArray{};
    });
    hierarchy.setScene(QStringLiteral("Courtyard"));
    auto& tree = hierarchy.tree();
    auto* post = objectRow(tree, QStringLiteral("post"));
    auto* filter = hierarchy.findChild<QLineEdit*>();
    if (!post || !filter || post->parent()->isExpanded()) return false;
    hierarchy.selectObject("yard");
    int changes = 0;
    QObject::connect(&tree, &QTreeWidget::itemSelectionChanged, &tree, [&] { ++changes; });
    QMenu all;
    hierarchy.addBranchSelectionAction(all, *post->parent());
    if (all.actions().size() != 1 || !all.actions().first()->text().contains(QStringLiteral("(3)"))) return false;
    all.actions().first()->trigger();
    if (changes != 1 || hierarchy.selectedObjectIds() != QList<QByteArray>{"post", "prop-lamp", "prop-torch"}) return false;

    filter->setText(QStringLiteral("type:VFX"));
    QMenu filtered;
    hierarchy.addBranchSelectionAction(filtered, *post->parent());
    filtered.actions().first()->trigger();
    if (changes != 2 || hierarchy.selectedObjectIds() != QList<QByteArray>{"prop-torch"}) return false;
    filter->setText(QStringLiteral("type:Mesh"));
    Q_EMIT filter->returnPressed();
    if (changes != 3 || hierarchy.selectedObjectIds() != QList<QByteArray>{"post", "prop-lamp"}) return false;
    filter->setText(QStringLiteral("missing"));
    Q_EMIT filter->returnPressed();
    if (changes != 3) return false;
    filter->clear();
    return !post->parent()->isExpanded() && hierarchy.selectedObjectIds() == QList<QByteArray>{"post", "prop-lamp"};
}

bool actorAttachments() {
    SceneRuntime runtime;
    std::swap(runtime.objects.front(), runtime.objects.back());
    qt::SceneHierarchy hierarchy(runtime);
    QHash<QByteArray, QByteArray> parents{{"prop-torch", "prop-lamp"}, {"prop-lamp", "yard"}};
    hierarchy.setParentLookup([&parents](const char* id) { return parents.value(id); });
    hierarchy.setScene(QStringLiteral("Attached actors"));
    auto& tree = hierarchy.tree();
    auto* filter = hierarchy.findChild<QLineEdit*>();
    auto* lamp = objectRow(tree, QStringLiteral("prop-lamp"));
    auto* torch = objectRow(tree, QStringLiteral("prop-torch"));
    auto* yard = objectRow(tree, QStringLiteral("yard"));
    if (!torch || !lamp || !yard || !filter || torch->parent() != lamp || lamp->parent() != yard
        || lamp->text(1) != QStringLiteral("Mesh")) return false;
    yard->setExpanded(false);
    filter->setText(QStringLiteral("torch"));
    if (yard->isHidden() || lamp->isHidden() || !yard->isExpanded()) return false;
    filter->clear();
    if (yard->isExpanded()) return false;
    hierarchy.selectObject("prop-torch");
    if (!yard->isExpanded() || hierarchy.selectedObjectIds() != QList<QByteArray>{"prop-torch"}) return false;
    parents["yard"] = "prop-torch";
    hierarchy.refresh({"prop-torch"}, true);
    torch = objectRow(tree, QStringLiteral("prop-torch"));
    lamp = objectRow(tree, QStringLiteral("prop-lamp"));
    if (!torch || !lamp || torch->parent() != lamp->parent() || torch->parent()->text(0) != QStringLiteral("Lights")) {
        return false;
    }
    parents["yard"] = "missing";
    hierarchy.refresh({"prop-torch"});
    torch = objectRow(tree, QStringLiteral("prop-torch"));
    lamp = objectRow(tree, QStringLiteral("prop-lamp"));
    return torch && lamp && torch->parent() == lamp && lamp->parent() == objectRow(tree, QStringLiteral("yard"))
        && hierarchy.selectedObjectIds() == QList<QByteArray>{"prop-torch"};
}

} // namespace

int main(int argc, char** argv) {
    QApplication app(argc, argv);
    if (!groupingAndFilter()) {
        std::cerr << "Qt scene hierarchy grouping, filtering, expansion, or selection failed.\n";
        return 1;
    }
    if (!actorIconsAndTypeFilter()) {
        std::cerr << "Qt Outliner actor icon, type filter or folder activation failed.\n";
        return 1;
    }
    if (!naturalBranchOrdering()) {
        std::cerr << "Qt Outliner failed to order nested folders, actors or attached children.\n";
        return 1;
    }
    if (!collapsedSceneOverview()) {
        std::cerr << "Qt Outliner overview lost its root actors, folder order or branch actions.\n";
        return 1;
    }
    if (!multiSelection()) {
        std::cerr << "Qt scene hierarchy lost a multi-selection across filtering or refresh.\n";
        return 1;
    }
    if (!selectBranchAndFilterResults()) {
        std::cerr << "Qt Outliner branch or filter selection failed.\n";
        return 1;
    }
    if (!actorAttachments()) {
        std::cerr << "Qt Outliner actor attachments lost a parent, expansion state or selection.\n";
        return 1;
    }
    return 0;
}
