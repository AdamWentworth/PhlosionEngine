#include "engine/editor/EditorProjectPlugin.h"
#include "engine/editor/qt/QtSceneHierarchy.h"

#include <QApplication>
#include <QLineEdit>
#include <QTreeWidget>
#include <QTreeWidgetItemIterator>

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
        || lamp->parent()->child(0) != torch) {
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
    if (!multiSelection()) {
        std::cerr << "Qt scene hierarchy lost a multi-selection across filtering or refresh.\n";
        return 1;
    }
    if (!actorAttachments()) {
        std::cerr << "Qt Outliner actor attachments lost a parent, expansion state or selection.\n";
        return 1;
    }
    return 0;
}
