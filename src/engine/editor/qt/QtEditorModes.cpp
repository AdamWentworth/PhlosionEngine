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
                         QDockWidget* placeActors, QDockWidget& landscape)
    : QObject(&window), window_(window), placeActors_(placeActors), landscape_(landscape) {
    auto* group = new QActionGroup(this);
    group->setExclusive(true);
    selectionAction_ = group->addAction(workspaceIcon(WorkspaceIcon::Actor), QStringLiteral("Selection Mode"));
    selectionAction_->setObjectName(QStringLiteral("SelectionModeAction"));
    selectionAction_->setCheckable(true);
    selectionAction_->setToolTip(QStringLiteral("Select, transform, and place scene objects"));
    landscapeAction_ = group->addAction(workspaceIcon(WorkspaceIcon::Terrain), QStringLiteral("Landscape Mode"));
    landscapeAction_->setObjectName(QStringLiteral("LandscapeModeAction"));
    landscapeAction_->setCheckable(true);
    landscapeAction_->setToolTip(QStringLiteral("Create, sculpt, and paint landscape terrain"));
    connect(selectionAction_, &QAction::triggered, this, [this] { select(EditorMode::Selection); });
    connect(landscapeAction_, &QAction::triggered, this, [this] { select(EditorMode::Landscape); });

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
    landscape_.setAllowedAreas(Qt::LeftDockWidgetArea);
    landscape_.installEventFilter(this);
    updateModeButton();
}

bool EditorModes::select(EditorMode mode) {
    if (mode == EditorMode::Landscape && !landscapeAction_->isEnabled()) return false;
    const bool changed = activeMode_ != mode;
    activeMode_ = mode;
    updateModeButton();
    if (mode == EditorMode::Landscape) {
        landscape_.show();
        landscape_.raise();
    } else {
        landscape_.hide();
        if (placeActors_) {
            placeActors_->show();
            placeActors_->raise();
        }
    }
    if (changed && onModeChanged) onModeChanged();
    return true;
}

void EditorModes::setLandscapeAvailable(bool available) {
    landscapeAction_->setEnabled(available);
    if (!available && activeMode_ == EditorMode::Landscape) select(EditorMode::Selection);
}

void EditorModes::restoreLayout() {
    const bool showPlacement = placeActors_ && (!placeActors_->isHidden() || !landscape_.isHidden());
    const auto moveLeft = [this](QDockWidget& dock) {
        if (dock.isFloating()) dock.setFloating(false);
        if (window_.dockWidgetArea(&dock) != Qt::LeftDockWidgetArea)
            window_.addDockWidget(Qt::LeftDockWidgetArea, &dock);
    };
    if (placeActors_) moveLeft(*placeActors_);
    moveLeft(landscape_);
    if (placeActors_ && !window_.tabifiedDockWidgets(placeActors_).contains(&landscape_))
        window_.tabifyDockWidget(placeActors_, &landscape_);
    if (activeMode_ == EditorMode::Landscape) {
        landscape_.show();
        landscape_.raise();
    } else {
        landscape_.hide();
        if (showPlacement) {
            placeActors_->show();
            placeActors_->raise();
        }
    }
}

bool EditorModes::eventFilter(QObject* object, QEvent* event) {
    if (object == &landscape_ && event->type() == QEvent::Close && activeMode_ == EditorMode::Landscape)
        select(EditorMode::Selection);
    return QObject::eventFilter(object, event);
}

void EditorModes::updateModeButton() {
    auto* action = activeMode_ == EditorMode::Landscape ? landscapeAction_ : selectionAction_;
    action->setChecked(true);
    modeButton_->setIcon(action->icon());
    modeButton_->setText(action->text());
}

} // namespace engine::editor::qt
