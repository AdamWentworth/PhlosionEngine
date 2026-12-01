#pragma once

#include <functional>

class QDockWidget;
class QMainWindow;

namespace engine::editor {

class IEditorProjectRuntime;
struct WorkspaceAsset;

namespace qt {

QDockWidget* addAssetBrowser(QMainWindow& window, const IEditorProjectRuntime& runtime,
                             std::function<void(const WorkspaceAsset&)> preview);

} // namespace qt
} // namespace engine::editor
