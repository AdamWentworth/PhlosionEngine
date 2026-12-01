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
        {.stableId = "prop-lamp", .displayName = "Lamp", .typeName = "Mesh", .categoryPath = "Props/Lights"},
        {.stableId = "prop-torch", .displayName = "Torch", .typeName = "VFX", .categoryPath = "Props/Lights",
            .suppressed = true}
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
        || torch->text(0) != QStringLiteral("Torch (disabled)")) {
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
    if (hierarchy.refresh("prop-lamp") != "prop-lamp") {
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
    if (hierarchy.refresh("prop-lamp", true) != "prop-lamp") {
        return false;
    }
    lamp = objectRow(tree, QStringLiteral("prop-lamp"));
    if (!lamp || tree.currentItem() != lamp || lamp->text(0) != QStringLiteral("Garden Lamp")
        || lamp->parent()->text(0) != QStringLiteral("Outdoor")) {
        return false;
    }
    filter->setText(QStringLiteral("prop-lamp"));
    runtime.objects[1].displayName = "Garden Beacon";
    if (hierarchy.refresh("prop-lamp") != "prop-lamp" || lamp->isHidden()
        || lamp->text(0) != QStringLiteral("Garden Beacon")) {
        return false;
    }
    runtime.objects.erase(runtime.objects.begin() + 1);
    if (!hierarchy.refresh("prop-lamp").isEmpty() || tree.currentItem()
        || objectRow(tree, QStringLiteral("prop-lamp"))) {
        return false;
    }
    hierarchy.setScene(QStringLiteral("Alternate scene"));
    return tree.topLevelItemCount() == 1 && !tree.currentItem()
        && tree.topLevelItem(0)->text(0) == QStringLiteral("Alternate scene");
}

} // namespace

int main(int argc, char** argv) {
    QApplication app(argc, argv);
    if (!groupingAndFilter()) {
        std::cerr << "Qt scene hierarchy grouping, filtering, expansion, or selection failed.\n";
        return 1;
    }
    return 0;
}
