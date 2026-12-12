#pragma once

#include "ProjectDescriptor.h"
#include <nlohmann/json_fwd.hpp>

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace engine::editor {

class IEditorProjectRuntime;
inline constexpr char kDescribeEditorAssetBrowserSymbol[] = "phlosionDescribeEditorAssetBrowserV1";
using DescribeEditorAssetBrowserFn = void (*)(const IEditorProjectRuntime*, std::string*);
inline constexpr char kRefreshStaticImportSymbol[] = "phlosionRefreshStaticImportV1";
using RefreshStaticImportFn = bool (*)(IEditorProjectRuntime*, const char*, std::string*);

struct WorkspaceProperty {
    std::string name;
    std::string value;
};

struct WorkspaceAsset {
    std::string id;
    std::string displayName;
    std::string typeName;
    std::string category;
    std::string path;
    bool previewable3d = false;
    bool sceneInstantiable = false;
    std::vector<WorkspaceProperty> properties;
    bool projectRuntimeAsset = false;
    std::string thumbnailPath{};
    std::string searchTerms{};
    std::optional<std::string> contentFolder{};
    AssetOrigin origin = AssetOrigin::Project;
    bool usedInScene = false;
    std::vector<std::string> sourceAssetIds{};
    bool modelSource = false;
    std::string staticImportMount{};
};

void appendProjectAssets(const IEditorProjectRuntime& runtime, std::vector<WorkspaceAsset>& assets);
void updateWorkspaceAssetContext(const IEditorProjectRuntime& runtime, DescribeEditorAssetBrowserFn describe,
                                 std::vector<WorkspaceAsset>& assets);
std::string_view assetOriginLabel(AssetOrigin origin);
nlohmann::json describeWorkspaceAsset(const WorkspaceAsset& asset);
nlohmann::json inspectWorkspaceAsset(const std::filesystem::path& projectRoot, const WorkspaceAsset& asset);

struct CookedAssetIssue {
    std::string assetId;
    std::string path;
    std::string dependency;
    std::string diagnostic;
};

struct CookedAssetValidation {
    std::size_t assetCount = 0;
    std::size_t externalArchiveDependencies = 0;
    std::vector<CookedAssetIssue> issues;
};

std::vector<CookedAssetIssue> validateCookedAssetMounts(const std::filesystem::path& projectRoot,
    const ProjectDescriptor& descriptor);
CookedAssetValidation validateCookedAssets(const std::filesystem::path& projectRoot,
    const ProjectDescriptor& descriptor, const AssetBrowserSources& sources = {});
std::vector<WorkspaceAsset> discoverCookedAssets(const std::filesystem::path& projectRoot,
                                                 const ProjectDescriptor& descriptor,
                                                 const AssetBrowserSources& sources = {});
std::string resolveAssetPreviewPath(const std::filesystem::path& projectRoot, const WorkspaceAsset& asset);

struct AssetBrowserCategory {
    std::string path;
    std::string parent;
    std::string label;
    std::size_t count = 0;
};

enum class AssetBrowserSource { All, Cooked, Project };
enum class AssetBrowserUse { All, Previewable, Placeable };
enum class AssetBrowserGrouping { Collections, ContentPaths, ContentFolders };

struct AssetBrowserFilters {
    AssetBrowserSource source = AssetBrowserSource::All;
    AssetBrowserUse use = AssetBrowserUse::All;
    AssetBrowserGrouping grouping = AssetBrowserGrouping::Collections;
    bool recursive = true;
    std::optional<AssetOrigin> origin{};
};

inline std::string_view assetCategory(const WorkspaceAsset& asset) {
    return asset.category.empty() ? std::string_view("Other") : asset.category;
}

inline std::string_view assetBrowserFolder(const WorkspaceAsset& asset, AssetBrowserGrouping grouping) {
    if (grouping == AssetBrowserGrouping::Collections || asset.projectRuntimeAsset) return assetCategory(asset);
    if (grouping == AssetBrowserGrouping::ContentFolders && asset.contentFolder) return *asset.contentFolder;
    const std::string_view path = asset.path;
    const auto slash = path.rfind('/');
    return slash == std::string_view::npos ? std::string_view{} : path.substr(0, slash);
}

inline bool assetInCategory(const WorkspaceAsset& asset, std::string_view category, AssetBrowserFilters filters = {}) {
    const auto path = assetBrowserFolder(asset, filters.grouping);
    return path == category || (filters.recursive && (category.empty() ||
        (path.starts_with(category) && path.size() > category.size() && path[category.size()] == '/')));
}

inline char assetNameLetter(std::string_view name) {
    for (const unsigned char ch : name) {
        if (std::isalpha(ch)) return static_cast<char>(std::toupper(ch));
    }
    return '#';
}

inline bool assetSearchContains(std::string_view text, std::string_view query) {
    return std::search(text.begin(), text.end(), query.begin(), query.end(),
        [](unsigned char left, unsigned char right) { return std::tolower(left) == std::tolower(right); }) != text.end()
        || query.empty();
}

inline std::vector<AssetBrowserCategory> assetBrowserCategories(std::span<const WorkspaceAsset> assets,
    AssetBrowserGrouping grouping = AssetBrowserGrouping::Collections, std::optional<AssetOrigin> origin = {}) {
    std::map<std::string, std::size_t> counts;
    for (const auto& asset : assets) {
        if (origin && asset.origin != *origin) continue;
        const auto path = assetBrowserFolder(asset, grouping);
        if (path.empty()) continue;
        for (std::size_t end = path.find('/');; end = path.find('/', end + 1)) {
            ++counts[std::string(path.substr(0, end))];
            if (end == std::string_view::npos) break;
        }
    }
    std::vector<AssetBrowserCategory> result;
    for (const auto& [path, count] : counts) {
        const auto slash = path.rfind('/');
        result.push_back({path, slash == std::string::npos ? "" : path.substr(0, slash),
            slash == std::string::npos ? path : path.substr(slash + 1), count});
    }
    return result;
}

inline std::vector<std::string_view> assetSearchTerms(std::string_view query) {
    constexpr std::string_view whitespace = " \t\n\r";
    std::vector<std::string_view> terms;
    while (!query.empty()) {
        const auto start = query.find_first_not_of(whitespace);
        if (start == std::string_view::npos) break;
        query.remove_prefix(start);
        const bool quoted = query.front() == '"';
        if (quoted) query.remove_prefix(1);
        const auto end = quoted ? query.find('"') : query.find_first_of(whitespace);
        const auto term = query.substr(0, end);
        if (!term.empty()) terms.push_back(term);
        if (end == std::string_view::npos) break;
        query.remove_prefix(end + 1);
    }
    return terms;
}

inline std::vector<std::size_t> filterAssetBrowser(std::span<const WorkspaceAsset> assets,
    std::string_view category, std::string_view query, char letter = 0, AssetBrowserFilters filters = {}) {
    const auto terms = assetSearchTerms(query);
    std::vector<std::size_t> indices;
    for (std::size_t i = 0; i < assets.size(); ++i) {
        const auto& asset = assets[i];
        if ((filters.origin && asset.origin != *filters.origin) ||
            (filters.source == AssetBrowserSource::Cooked && (asset.projectRuntimeAsset || asset.modelSource)) ||
            (filters.source == AssetBrowserSource::Project && !asset.projectRuntimeAsset) ||
            (filters.use == AssetBrowserUse::Previewable && !asset.previewable3d) ||
            (filters.use == AssetBrowserUse::Placeable && !asset.sceneInstantiable)) continue;
        if (!assetInCategory(asset, category, filters) || (letter && assetNameLetter(asset.displayName) != letter)) continue;
        const auto matches = [&](std::string_view term) {
            return assetSearchContains(asset.displayName, term) || assetSearchContains(asset.id, term) ||
                assetSearchContains(asset.typeName, term) || assetSearchContains(asset.category, term) ||
                assetSearchContains(asset.path, term) || assetSearchContains(asset.searchTerms, term) ||
                assetSearchContains(assetBrowserFolder(asset, filters.grouping), term);
        };
        if (std::ranges::all_of(terms, matches)) indices.push_back(i);
    }
    return indices;
}

} // namespace engine::editor
