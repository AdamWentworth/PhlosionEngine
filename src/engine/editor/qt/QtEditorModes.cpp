#include "QtEditorModes.h"
#include "QtWorkspaceIcons.h"

#include <QAction>
#include <QActionGroup>
#include <QDockWidget>
#include <QEvent>
#include <QMainWindow>
#include <QMenu>
#include <QTabWidget>
#include <QToolBar>
#include <QToolButton>

namespace engine::editor::qt {

EditorModes::EditorModes(QMainWindow& window, QToolBar& toolbar, QMenu& modesMenu,
                         QDockWidget* placeActors, QDockWidget* landscape, QDockWidget* foliage,
                         QDockWidget* modeling, QDockWidget* meshPaint)
    : QObject(&window), window_(window), placeActors_(placeActors) {
    auto* group = new QActionGroup(this);
    const auto addMode = [&](EditorMode mode, QDockWidget* dock, WorkspaceIcon icon,
                             const char* label, const char* name, const char* tooltip) {
        if (mode != EditorMode::Selection && !dock) return;
        auto* action = group->addAction(workspaceIcon(icon), QString::fromLatin1(label));
        action->setObjectName(QString::fromLatin1(name));
        action->setToolTip(QString::fromLatin1(tooltip));
        action->setCheckable(true);
        connect(action, &QAction::triggered, this, [this, mode] { select(mode); });
        entries_[static_cast<std::size_t>(mode)] = {action, dock};
        if (dock) {
            dock->setAllowedAreas(Qt::LeftDockWidgetArea);
            dock->installEventFilter(this);
        }
    };
    addMode(EditorMode::Selection, nullptr, WorkspaceIcon::Actor, "Selection Mode",
            "SelectionModeAction", "Select, transform, and place scene objects");
    addMode(EditorMode::Landscape, landscape, WorkspaceIcon::Terrain, "Landscape Mode",
            "LandscapeModeAction", "Create, sculpt, and paint terrain");
    addMode(EditorMode::Foliage, foliage, WorkspaceIcon::Vegetation, "Foliage Mode",
            "FoliageModeAction", "Paint and erase foliage instances");
    addMode(EditorMode::Modeling, modeling, WorkspaceIcon::Shapes, "Modeling Mode",
            "ModelingModeAction", "Draw playable blockout geometry on a grid");
    addMode(EditorMode::MeshPaint, meshPaint, WorkspaceIcon::Material, "Mesh Paint Mode",
            "MeshPaintModeAction", "Paint color and wear on meshes");

    modeButton_ = new QToolButton(&toolbar);
    modeButton_->setObjectName(QStringLiteral("EditorModeSelector"));
    modeButton_->setAccessibleName(QStringLiteral("Editor mode"));
    modeButton_->setToolTip(QStringLiteral("Switch editor mode"));
    modeButton_->setAutoRaise(true);
    modeButton_->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    modeButton_->setPopupMode(QToolButton::InstantPopup);
    auto* menu = new QMenu(modeButton_);
    menu->addActions(group->actions());
    modesMenu.addActions(group->actions());
    modeButton_->setMenu(menu);
    toolbar.addWidget(modeButton_);

    window_.setTabPosition(Qt::LeftDockWidgetArea, QTabWidget::North);
    if (placeActors_) placeActors_->setAllowedAreas(Qt::LeftDockWidgetArea);
    updateModeButton();
}

bool EditorModes::select(EditorMode mode) {
    const auto& next = entry(mode);
    if (!next.action || !next.action->isEnabled()) return false;
    const bool changed = activeMode_ != mode;
    activeMode_ = mode;
    updateModeButton();
    showModeDock(true);
    if (changed && onModeChanged) onModeChanged();
    return true;
}

void EditorModes::setAvailable(EditorMode mode, bool available) {
    const auto& item = entry(mode);
    if (!item.dock) return;
    item.action->setEnabled(available);
    if (!available && activeMode_ == mode) select(EditorMode::Selection);
}

void EditorModes::restoreLayout() {
    bool showPlacement = placeActors_ && !placeActors_->isHidden();
    const auto moveLeft = [this](QDockWidget& dock) {
        if (dock.isFloating()) dock.setFloating(false);
        if (window_.dockWidgetArea(&dock) != Qt::LeftDockWidgetArea)
            window_.addDockWidget(Qt::LeftDockWidgetArea, &dock);
    };
    if (placeActors_) moveLeft(*placeActors_);
    for (const auto& item : entries_) {
        if (!item.dock) continue;
        showPlacement = showPlacement || !item.dock->isHidden();
        moveLeft(*item.dock);
    }
    showModeDock(showPlacement);
}

void EditorModes::showModeDock(bool showPlacement) {
    auto* active = entry(activeMode_).dock;
    for (const auto& item : entries_) if (item.dock && item.dock != active) item.dock->hide();
    if (showPlacement && placeActors_) placeActors_->show();
    if (active) {
        active->show();
        if (placeActors_ && !placeActors_->isHidden() && !window_.tabifiedDockWidgets(placeActors_).contains(active))
            window_.tabifyDockWidget(placeActors_, active);
        active->raise();
    } else if (showPlacement && placeActors_) {
        placeActors_->raise();
    }
}

bool EditorModes::eventFilter(QObject* object, QEvent* event) {
    if (object == entry(activeMode_).dock && event->type() == QEvent::Close)
        select(EditorMode::Selection);
    return QObject::eventFilter(object, event);
}

void EditorModes::updateModeButton() {
    auto* action = entry(activeMode_).action;
    action->setChecked(true);
    modeButton_->setIcon(action->icon());
    modeButton_->setText(action->text());
}

} // namespace engine::editor::qt
