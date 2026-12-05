#pragma once

#include <QObject>

#include <array>
#include <functional>

class QAction;
class QDockWidget;
class QMainWindow;
class QMenu;
class QToolBar;
class QToolButton;

namespace engine::editor::qt {

enum class EditorMode { Selection, Landscape, Foliage, Modeling, MeshPaint };

class EditorModes final : public QObject {
public:
    EditorModes(QMainWindow& window, QToolBar& toolbar, QMenu& modesMenu,
                QDockWidget* placeActors, QDockWidget* landscape, QDockWidget* foliage = nullptr,
                QDockWidget* modeling = nullptr, QDockWidget* meshPaint = nullptr);

    EditorMode activeMode() const { return activeMode_; }
    bool select(EditorMode mode);
    void setAvailable(EditorMode mode, bool available);
    void restoreLayout();

    std::function<void()> onModeChanged;

protected:
    bool eventFilter(QObject* object, QEvent* event) override;

private:
    struct ModeEntry {
        QAction* action = nullptr;
        QDockWidget* dock = nullptr;
    };
    const ModeEntry& entry(EditorMode mode) const { return entries_[static_cast<std::size_t>(mode)]; }
    void updateModeButton();
    void showModeDock(bool showPlacement);

    QMainWindow& window_;
    QDockWidget* placeActors_;
    QToolButton* modeButton_ = nullptr;
    std::array<ModeEntry,5> entries_{};
    EditorMode activeMode_ = EditorMode::Selection;
};

} // namespace engine::editor::qt
