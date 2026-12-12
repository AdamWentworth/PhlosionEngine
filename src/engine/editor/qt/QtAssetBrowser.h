#pragma once

#include "engine/editor/EditorAssetParts.h"
#include "engine/editor/EditorAssetBrowser.h"

#include <functional>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>

class QDockWidget;

namespace engine::editor {

class IEditorProjectRuntime;
struct ProjectDescriptor;
struct WorkspaceAsset;

namespace qt {

class ProjectWindow;

enum class AssetCatalogStartup { Synchronous, Background };

struct AssetCatalogTimings {
    double discoveryMs = 0.0;
    double publishMs = 0.0;
    std::size_t cookedCount = 0;
    std::size_t totalCount = 0;
    bool background = false;
};

inline constexpr char kSceneAssetDragMime[] = "application/x-phlosion-scene-asset";

QDockWidget* addAssetBrowser(ProjectWindow& window, const IEditorProjectRuntime& runtime,
                             const ProjectDescriptor& descriptor, const std::filesystem::path& projectRoot,
                             std::function<void(const WorkspaceAsset&)> preview,
                             std::function<void(const WorkspaceAsset&)> place, bool viewportPlacement = false,
                             std::function<void(std::string_view)> selectInstances = {},
                             std::function<std::string(const WorkspaceAsset&)> projectParts = {},
                             std::function<EditorAssetPartImage(const char*, const char*)> projectPartImage = {},
                             DescribeEditorAssetBrowserFn describeCatalog = nullptr,
                             const AssetBrowserSources& sources = {},
                             AssetCatalogStartup startup = AssetCatalogStartup::Synchronous,
                             std::function<bool(const char*, std::string*)> refreshImport = {});
void reloadAssetBrowser(QDockWidget& dock, bool rescanMounted = false);
void refreshAssetBrowserUsage(QDockWidget& dock);
void setAssetPlacementEnabled(QDockWidget& dock, bool enabled);
std::span<const WorkspaceAsset> assetBrowserAssets(const QDockWidget& dock);
std::optional<AssetCatalogTimings> assetBrowserStartupTimings(const QDockWidget& dock);
bool revealAssetInBrowser(QDockWidget& dock, std::string_view id);
bool canInspectAssetParts(const QDockWidget& dock, std::string_view id);
bool inspectAssetParts(QDockWidget& dock, std::string_view id);

} // namespace qt
} // namespace engine::editor
