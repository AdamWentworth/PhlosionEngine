#include "../src/engine/editor/qt/QtEditorModes.h"
#include "../src/engine/editor/qt/QtFoliage.h"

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
    auto* modesMenu = window.menuBar()->addMenu(QStringLiteral("Editor Mode"));
    EditorModes modes(window, *toolbar, *modesMenu, placement, landscape, foliage);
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

    std::cout << "Editor mode toolbar, left tabs, independent placement, Landscape and Foliage brush contracts passed\n";
    return 0;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
