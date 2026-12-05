#include "../src/engine/editor/qt/QtEditorModes.h"

#include <QAction>
#include <QApplication>
#include <QDockWidget>
#include <QMainWindow>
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
    auto* modesMenu = window.menuBar()->addMenu(QStringLiteral("Editor Mode"));
    EditorModes modes(window, *toolbar, *modesMenu, placement, *landscape);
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
    modes.setLandscapeAvailable(false);
    CHECK(modes.activeMode() == EditorMode::Selection && changed == 4);
    CHECK(!landscapeAction->isEnabled() && !modes.select(EditorMode::Landscape));
    modes.setLandscapeAvailable(true);
    CHECK(modes.select(EditorMode::Landscape) && changed == 5);
    selectionAction->trigger();
    CHECK(modes.activeMode() == EditorMode::Selection && selector->text() == QStringLiteral("Selection Mode"));

    std::cout << "Editor mode toolbar, left tabs, independent placement and Landscape mode transitions passed\n";
    return 0;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
