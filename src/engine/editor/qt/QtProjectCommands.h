#pragma once

#include <functional>
#include <span>

class QByteArray;
class QDockWidget;
class QMainWindow;

namespace engine::editor {

class IEditorProjectRuntime;
struct EditorProjectCommandValue;

namespace qt {

using ExecuteProjectCommand = std::function<void(const QByteArray&, std::span<const EditorProjectCommandValue>)>;

QDockWidget* addProjectCommands(QMainWindow& window, const IEditorProjectRuntime& runtime, ExecuteProjectCommand execute);
void reloadProjectCommands(QDockWidget& dock);

} // namespace qt
} // namespace engine::editor
