#pragma once

#include <QObject>

#include <functional>

class QAction;
class QDockWidget;
class QMainWindow;
class QMenu;
class QToolBar;
class QToolButton;

namespace engine::editor::qt {

enum class EditorMode { Selection, Landscape };

class EditorModes final : public QObject {
public:
    EditorModes(QMainWindow& window, QToolBar& toolbar, QMenu& modesMenu,
                QDockWidget* placeActors, QDockWidget& landscape);

    EditorMode activeMode() const { return activeMode_; }
    bool select(EditorMode mode);
    void setLandscapeAvailable(bool available);
    void restoreLayout();

    std::function<void()> onModeChanged;

protected:
    bool eventFilter(QObject* object, QEvent* event) override;

private:
    void updateModeButton();

    QMainWindow& window_;
    QDockWidget* placeActors_;
    QDockWidget& landscape_;
    QToolButton* modeButton_ = nullptr;
    QAction* selectionAction_ = nullptr;
    QAction* landscapeAction_ = nullptr;
    EditorMode activeMode_ = EditorMode::Selection;
};

} // namespace engine::editor::qt
