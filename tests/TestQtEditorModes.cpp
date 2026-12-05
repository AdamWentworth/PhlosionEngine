#include "../src/engine/editor/qt/QtEditorModes.h"
#include "../src/engine/editor/qt/QtFoliage.h"
#include "../src/engine/editor/qt/QtModeling.h"
#include "../src/engine/editor/qt/QtMeshPaint.h"
#include <QCheckBox>

#include <QAction>
#include <QApplication>
#include <QDockWidget>
#include <QMainWindow>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QListWidget>
#include <QMenu>
#include <QMenuBar>
#include <QToolBar>
#include <QToolButton>

#include <iostream>
#include <stdexcept>

#define CHECK(condition) do { if (!(condition)) throw std::runtime_error(#condition); } while (false)

int main(int argc, char** argv) try {
    QApplication app(argc, argv);
    using engine::editor::qt::EditorMode;
    using engine::editor::qt::EditorModes;

    QMainWindow window;
    window.setAttribute(Qt::WA_DontShowOnScreen);
    window.setCentralWidget(new QWidget(&window));
    window.resize(900, 600);
    auto* toolbar = new QToolBar(QStringLiteral("Workspace"), &window);
    window.addToolBar(Qt::TopToolBarArea, toolbar);
    auto* placement = new QDockWidget(QStringLiteral("Place Actors"), &window);
    auto* landscape = new QDockWidget(QStringLiteral("Landscape"), &window);
    window.addDockWidget(Qt::RightDockWidgetArea, placement);
    window.addDockWidget(Qt::RightDockWidgetArea, landscape);
    auto* foliage = new QDockWidget(QStringLiteral("Foliage"), &window);
    auto* panel = new engine::editor::qt::FoliagePanel(foliage);
    foliage->setWidget(panel);
    window.addDockWidget(Qt::BottomDockWidgetArea, foliage);
    auto* modeling = new QDockWidget(QStringLiteral("Modeling"), &window);
    auto* modelingPanel = new engine::editor::qt::ModelingPanel(modeling);
    modeling->setWidget(modelingPanel);
    window.addDockWidget(Qt::RightDockWidgetArea, modeling);
    auto* modesMenu = window.menuBar()->addMenu(QStringLiteral("Editor Mode"));
    auto* paintDock = new QDockWidget(QStringLiteral("Mesh Paint"), &window);
    auto* paintPanel = new engine::editor::qt::MeshPaintPanel(paintDock);
    paintDock->setWidget(paintPanel);
    window.addDockWidget(Qt::RightDockWidgetArea, paintDock);
    EditorModes modes(window, *toolbar, *modesMenu, placement, landscape, foliage, modeling, paintDock);
    int changed = 0;
    modes.onModeChanged = [&] { ++changed; };
    modes.restoreLayout();
    window.show();
    QApplication::processEvents();

    auto* selector = toolbar->findChild<QToolButton*>(QStringLiteral("EditorModeSelector"));
    auto* landscapeAction = modes.findChild<QAction*>(QStringLiteral("LandscapeModeAction"));
    auto* selectionAction = modes.findChild<QAction*>(QStringLiteral("SelectionModeAction"));
    CHECK(selector && landscapeAction && selectionAction);
    CHECK(selector->parentWidget() == toolbar && window.toolBarArea(toolbar) == Qt::TopToolBarArea);
    CHECK(modes.activeMode() == EditorMode::Selection && selectionAction->isChecked());
    CHECK(landscape->isHidden());
    CHECK(window.dockWidgetArea(placement) == Qt::LeftDockWidgetArea);
    CHECK(window.dockWidgetArea(landscape) == Qt::LeftDockWidgetArea);

    landscapeAction->trigger();
    QApplication::processEvents();
    CHECK(window.tabifiedDockWidgets(placement).contains(landscape));
    CHECK(modes.activeMode() == EditorMode::Landscape && landscapeAction->isChecked() && changed == 1);
    CHECK(!landscape->isHidden() && selector->text() == QStringLiteral("Landscape Mode"));
    placement->show();
    placement->raise();
    CHECK(modes.activeMode() == EditorMode::Landscape && changed == 1);
    landscape->close();
    CHECK(modes.activeMode() == EditorMode::Selection && changed == 2);
    CHECK(!placement->isHidden() && landscape->isHidden());

    CHECK(modes.select(EditorMode::Landscape));
    modes.setAvailable(EditorMode::Landscape, false);
    CHECK(modes.activeMode() == EditorMode::Selection && changed == 4);
    CHECK(!landscapeAction->isEnabled() && !modes.select(EditorMode::Landscape));
    modes.setAvailable(EditorMode::Landscape, true);
    CHECK(modes.select(EditorMode::Landscape) && changed == 5);
    selectionAction->trigger();
    CHECK(modes.activeMode() == EditorMode::Selection && selector->text() == QStringLiteral("Selection Mode"));

    auto* foliageAction = modes.findChild<QAction*>(QStringLiteral("FoliageModeAction"));
    CHECK(foliageAction && window.dockWidgetArea(foliage) == Qt::LeftDockWidgetArea);
    foliageAction->trigger();
    QApplication::processEvents();
    CHECK(modes.activeMode() == EditorMode::Foliage && foliageAction->isChecked());
    CHECK(!foliage->isHidden() && landscape->isHidden() && window.tabifiedDockWidgets(placement).contains(foliage));
    const engine::editor::EditorFoliageType entries[]{{"test/scrub","Scrub",3},{"test/stone","Stone",7}};
    panel->refresh({entries,true},true);
    CHECK(panel->brush() && panel->brush()->assets.size() == 2);
    auto* palette = panel->findChild<QListWidget*>(QStringLiteral("FoliagePalette"));
    CHECK(palette && palette->item(1)->text().endsWith(QStringLiteral("(7)")));
    palette->item(1)->setCheckState(Qt::Unchecked);
    CHECK(panel->brush()->assets == std::vector<std::string>{"test/scrub"});
    CHECK(panel->brush(true)->tool == engine::editor::EditorFoliageTool::Erase);
    auto* tool = panel->findChild<QComboBox*>(QStringLiteral("FoliageTool"));
    auto* radius = panel->findChild<QDoubleSpinBox*>(QStringLiteral("FoliageRadius"));
    CHECK(tool && radius && radius->isEnabled());
    tool->setCurrentIndex(2);
    CHECK(!radius->isEnabled() && panel->brush()->tool == engine::editor::EditorFoliageTool::Single);
    palette->item(0)->setCheckState(Qt::Unchecked);
    CHECK(!panel->brush());
    landscapeAction->trigger();
    CHECK(modes.activeMode() == EditorMode::Landscape && foliage->isHidden());
    foliageAction->trigger();
    modes.setAvailable(EditorMode::Foliage, false);
    CHECK(modes.activeMode() == EditorMode::Selection && !foliageAction->isEnabled());

    using engine::editor::EditorModelingShape;
    auto* modelingAction = modes.findChild<QAction*>(QStringLiteral("ModelingModeAction"));
    CHECK(modelingAction && modeling->isHidden());
    modelingAction->trigger();
    QApplication::processEvents();
    CHECK(modes.activeMode() == EditorMode::Modeling && modelingAction->isChecked());
    CHECK(window.dockWidgetArea(modeling) == Qt::LeftDockWidgetArea);
    CHECK(window.tabifiedDockWidgets(placement).contains(modeling));
    auto* shape = modelingPanel->findChild<QComboBox*>(QStringLiteral("ModelingShape"));
    auto* grid = modelingPanel->findChild<QComboBox*>(QStringLiteral("ModelingGrid"));
    auto* solid = modelingPanel->findChild<QCheckBox*>(QStringLiteral("ModelingSolid"));
    CHECK(shape && shape->count() == 5 && grid && solid && modelingPanel->brush().solid);
    shape->setCurrentIndex(3);
    grid->setCurrentIndex(2);
    const auto wall = engine::editor::modelingFootprint({-2.9f,-1.3f},{3.1f,1.4f},modelingPanel->brush());
    CHECK(wall && wall->dimensions == glm::vec3(7.f,2.5f,1.f));
    CHECK(wall->minimum == glm::vec2(-3,-2) && wall->maximum == glm::vec2(4,-1));
    shape->setCurrentIndex(4);
    solid->setChecked(false);
    const auto ramp = engine::editor::modelingFootprint({4.2f,0.3f},{.1f,1.3f},modelingPanel->brush());
    CHECK(ramp && ramp->dimensions == glm::vec3(2,1.2f,5) && ramp->yaw == -90);
    CHECK(modelingPanel->brush().shape == EditorModelingShape::Ramp && !modelingPanel->brush().solid);
    CHECK(!engine::editor::modelingFootprint({0,0},{61,0},modelingPanel->brush()));
    modeling->close();
    CHECK(modes.activeMode() == EditorMode::Selection && modeling->isHidden());

    auto* paint = modes.findChild<QAction*>(QStringLiteral("MeshPaintModeAction"));
    CHECK(paint && paintDock->isHidden());
    paint->trigger();
    QApplication::processEvents();
    CHECK(modes.activeMode() == EditorMode::MeshPaint && paintPanel->isVisible());
    CHECK(window.dockWidgetArea(paintDock) == Qt::LeftDockWidgetArea);
    CHECK(window.tabifiedDockWidgets(placement).contains(paintDock));
    auto* pigment = paintPanel->findChild<QComboBox*>(QStringLiteral("MeshPaintPigment"));
    auto* strength = paintPanel->findChild<QDoubleSpinBox*>(QStringLiteral("MeshPaintStrength"));
    auto* paintTool = paintPanel->findChild<QComboBox*>(QStringLiteral("MeshPaintTool"));
    CHECK(pigment && strength && paintTool && pigment->count() == 3);
    pigment->setCurrentIndex(2);
    strength->setValue(83);
    CHECK(paintPanel->brush().pigment == engine::scene::MeshPaintPigment::Wear);
    CHECK(paintPanel->brush().opacity == .83f && paintPanel->brush(true).erase);
    paintTool->setCurrentIndex(1);
    CHECK(!pigment->isEnabled() && !strength->isEnabled() && paintPanel->brush().erase);
    modes.setAvailable(EditorMode::MeshPaint,false);
    CHECK(modes.activeMode() == EditorMode::Selection && paintDock->isHidden());

    std::cout << "Editor modes, Modeling grid and Mesh Paint brush contracts passed\n";
    return 0;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
