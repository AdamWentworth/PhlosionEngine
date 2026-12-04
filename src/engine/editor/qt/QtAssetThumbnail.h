#pragma once

#include "engine/editor/EditorAssetBrowser.h"

#include <QImage>

namespace engine::editor::qt {

QImage loadAssetImage(const std::filesystem::path& projectRoot, const WorkspaceAsset& asset, int extent);
QImage loadAssetThumbnail(const std::filesystem::path& projectRoot, const WorkspaceAsset& asset);
QImage loadCachedAssetThumbnail(const std::filesystem::path& projectRoot, const WorkspaceAsset& asset,
                                const QString& cacheDirectory);

} // namespace engine::editor::qt
