#pragma once

#include <functional>
#include <filesystem>
#include <span>

class QDockWidget;

namespace engine::editor {

class IEditorProjectRuntime;
struct ProjectDescriptor;
struct WorkspaceAsset;

namespace qt {

class ProjectWindow;

QDockWidget* addAssetBrowser(ProjectWindow& window, const IEditorProjectRuntime& runtime,
                             const ProjectDescriptor& descriptor, const std::filesystem::path& projectRoot,
                             std::function<void(const WorkspaceAsset&)> preview,
                             std::function<void(const WorkspaceAsset&)> place);
void reloadAssetBrowser(QDockWidget& dock, bool rescanMounted = false);
void setAssetPlacementEnabled(QDockWidget& dock, bool enabled);
std::span<const WorkspaceAsset> assetBrowserAssets(const QDockWidget& dock);

} // namespace qt
} // namespace engine::editor
