#pragma once

#include <functional>

class QDockWidget;
class QMainWindow;

namespace engine::editor {

class IEditorProjectRuntime;
struct WorkspaceAsset;

namespace qt {

QDockWidget* addAssetBrowser(QMainWindow& window, const IEditorProjectRuntime& runtime,
                             std::function<void(const WorkspaceAsset&)> preview,
                             std::function<void(const WorkspaceAsset&)> place);
void reloadAssetBrowser(QDockWidget& dock);
void setAssetPlacementEnabled(QDockWidget& dock, bool enabled);

} // namespace qt
} // namespace engine::editor
