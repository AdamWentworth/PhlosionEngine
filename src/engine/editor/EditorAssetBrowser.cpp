#include "EditorAssetBrowser.h"

#include "engine/assets/phlosion/PhlosionResourceContainer.h"
#include "EditorProjectPlugin.h"

#include <nlohmann/json.hpp>

#include <optional>

namespace engine::editor {
namespace {

struct CookedAssetType {
    const char* typeName;
    const char* category;
    int sortOrder;
};

std::string friendlyAssetToken(std::string value) {
    std::replace(
        value.begin(),
        value.end(),
        '_',
        ' ');
    return value;
}

std::string cookedObjectOwner(
    const std::filesystem::path& path) {
    std::filesystem::path ownerPath =
        path.parent_path();
    if (ownerPath.filename() == "textures") {
        ownerPath = ownerPath.parent_path();
    }
    std::string owner =
        ownerPath.filename().string();
    const std::size_t hashSeparator =
        owner.rfind('-');
    if (hashSeparator != std::string::npos) {
        const std::string_view suffix(
            owner.data() + hashSeparator + 1u,
            owner.size() - hashSeparator - 1u);
        const bool looksLikeHash =
            suffix.size() >= 8u &&
            std::all_of(
                suffix.begin(),
                suffix.end(),
                [](unsigned char character) {
                    return std::isxdigit(character) != 0;
                });
        if (looksLikeHash) {
            owner.erase(hashSeparator);
        }
    }
    return friendlyAssetToken(std::move(owner));
}

std::string cookedAssetDisplayName(
    const std::filesystem::path& path,
    const CookedAssetType& type) {
    const std::string extension =
        path.extension().string();
    if (extension == ".phlo") {
        return friendlyAssetToken(
            path.stem().string());
    }
    const std::string owner =
        cookedObjectOwner(path);
    if ((extension == ".phmesh" ||
         extension == ".phmat" ||
         extension == ".phanim" ||
         extension == ".phskel") &&
        !owner.empty()) {
        return owner + " / " + type.typeName;
    }
    if (extension == ".ktx2" && !owner.empty()) {
        return owner + " / " +
               path.filename().string();
    }
    return path.filename().string();
}

std::string prefabDependencySummary(
    const std::filesystem::path& prefabPath) {
    std::size_t meshes = 0u;
    std::size_t materials = 0u;
    std::size_t animations = 0u;
    std::size_t skeletons = 0u;
    std::size_t textures = 0u;
    std::error_code iteratorError;
    std::filesystem::recursive_directory_iterator iterator(
        prefabPath.parent_path(),
        std::filesystem::directory_options::
            skip_permission_denied,
        iteratorError);
    const std::filesystem::recursive_directory_iterator end;
    while (!iteratorError && iterator != end) {
        const auto entry = *iterator;
        iterator.increment(iteratorError);
        std::error_code typeError;
        if (!entry.is_regular_file(typeError) || typeError) {
            continue;
        }
        std::string extension =
            entry.path().extension().string();
        std::transform(
            extension.begin(),
            extension.end(),
            extension.begin(),
            [](unsigned char character) {
                return static_cast<char>(
                    std::tolower(character));
            });
        meshes += extension == ".phmesh" ? 1u : 0u;
        materials += extension == ".phmat" ? 1u : 0u;
        animations += extension == ".phanim" ? 1u : 0u;
        skeletons += extension == ".phskel" ? 1u : 0u;
        textures += extension == ".ktx2" ? 1u : 0u;
    }
    return std::to_string(meshes) + " mesh, " +
           std::to_string(materials) + " material, " +
           std::to_string(animations) + " animation set, " +
           std::to_string(skeletons) + " skeleton, " +
           std::to_string(textures) + " textures";
}

std::optional<CookedAssetType> cookedAssetType(
    std::string extension) {
    std::transform(
        extension.begin(),
        extension.end(),
        extension.begin(),
        [](unsigned char character) {
            return static_cast<char>(
                std::tolower(character));
        });
    if (extension == ".phscene") {
        return CookedAssetType{
            "World Scene", "Scenes", 0};
    }
    if (extension == ".phlo") {
        return CookedAssetType{
            "Prefab", "Prefabs", 1};
    }
    if (extension == ".phmesh") {
        return CookedAssetType{
            "Mesh", "Meshes", 2};
    }
    if (extension == ".phmat") {
        return CookedAssetType{
            "Material", "Materials", 3};
    }
    if (extension == ".phanim") {
        return CookedAssetType{
            "Animation Set", "Animations", 4};
    }
    if (extension == ".phskel") {
        return CookedAssetType{
            "Skeleton", "Skeletons", 5};
    }
    if (extension == ".ktx2") {
        return CookedAssetType{
            "Texture", "Textures", 6};
    }
    if (extension == ".json") {
        return CookedAssetType{
            "Metadata", "Metadata", 7};
    }
    return std::nullopt;
}

std::optional<std::string> cookedPrefabKind(
    const std::filesystem::path& path) {
    engine::assets::phrc::ManifestInspection inspection;
    if (!engine::assets::phrc::inspectFileManifest(
            path,
            inspection,
            nullptr) ||
        inspection.magic != engine::assets::phrc::magic("PHLO")) {
        return std::nullopt;
    }
    try {
        const nlohmann::json manifest =
            nlohmann::json::parse(inspection.manifestJson);
        if (manifest.value("root_type", std::string{}) !=
            "Prefab") {
            return std::nullopt;
        }
        const std::string kind =
            manifest.value("prefab_kind", std::string{});
        return kind.empty()
            ? std::nullopt
            : std::optional<std::string>(kind);
    } catch (...) {
        return std::nullopt;
    }
}

CookedAssetType cookedPrefabAssetType(
    std::string_view kind) {
    if (kind == "Character" ||
        kind == "CharacterPrefab") {
        return CookedAssetType{
            "Character Prefab", "Character Prefabs", 1};
    }
    if (kind == "Object" ||
        kind == "ObjectPrefab" ||
        kind == "RuntimeObject") {
        return CookedAssetType{
            "Object Prefab", "Object Prefabs", 2};
    }
    if (kind == "Environment" ||
        kind == "EnvironmentPrefab") {
        return CookedAssetType{
            "Environment Prefab", "Environment Prefabs", 3};
    }
    return CookedAssetType{
        "Prefab", "Prefabs", 4};
}

std::string byteCountLabel(std::uintmax_t bytes) {
    constexpr std::uintmax_t kib = 1024u;
    constexpr std::uintmax_t mib = kib * 1024u;
    if (bytes >= mib) {
        const std::uintmax_t tenths =
            (bytes * 10u) / mib;
        return std::to_string(tenths / 10u) +
               "." +
               std::to_string(tenths % 10u) +
               " MiB";
    }
    if (bytes >= kib) {
        const std::uintmax_t tenths =
            (bytes * 10u) / kib;
        return std::to_string(tenths / 10u) +
               "." +
               std::to_string(tenths % 10u) +
               " KiB";
    }
    return std::to_string(bytes) + " bytes";
}

bool wildcardPathMatch(
    std::string_view pattern,
    std::string_view path) {
    std::size_t patternIndex = 0u;
    std::size_t pathIndex = 0u;
    std::size_t starIndex =
        std::string_view::npos;
    std::size_t starPathIndex = 0u;
    while (pathIndex < path.size()) {
        if (patternIndex < pattern.size() &&
            (pattern[patternIndex] == '?' ||
             pattern[patternIndex] ==
                 path[pathIndex])) {
            ++patternIndex;
            ++pathIndex;
            continue;
        }
        if (patternIndex < pattern.size() &&
            pattern[patternIndex] == '*') {
            starIndex = patternIndex++;
            starPathIndex = pathIndex;
            continue;
        }
        if (starIndex != std::string_view::npos) {
            patternIndex = starIndex + 1u;
            pathIndex = ++starPathIndex;
            continue;
        }
        return false;
    }
    while (patternIndex < pattern.size() &&
           pattern[patternIndex] == '*') {
        ++patternIndex;
    }
    return patternIndex == pattern.size();
}

bool hiddenFromAssetBrowser(
    const engine::editor::ContentMount& mount,
    std::string_view mountRelativePath) {
    return std::any_of(
        mount.assetBrowserExcludePatterns.begin(),
        mount.assetBrowserExcludePatterns.end(),
        [&](const std::string& pattern) {
            return wildcardPathMatch(
                pattern,
                mountRelativePath);
        });
}

} // namespace

std::vector<WorkspaceAsset> discoverCookedAssets(
    const std::filesystem::path& projectRoot,
    const engine::editor::ProjectDescriptor& descriptor) {
    struct PendingAsset {
        engine::editor::WorkspaceAsset view;
        int sortOrder = 0;
    };
    std::vector<PendingAsset> pending;
    for (const auto& mount : descriptor.contentMounts) {
        const std::filesystem::path mountRoot =
            (projectRoot / mount.root)
                .lexically_normal();
        std::error_code iteratorError;
        std::filesystem::recursive_directory_iterator
            iterator(
                mountRoot,
                std::filesystem::
                    directory_options::skip_permission_denied,
                iteratorError);
        const std::filesystem::
            recursive_directory_iterator end;
        while (!iteratorError && iterator != end) {
            const auto entry = *iterator;
            iterator.increment(iteratorError);
            std::error_code typeError;
            if (!entry.is_regular_file(typeError) ||
                typeError) {
                continue;
            }
            const auto discoveredType =
                cookedAssetType(
                    entry.path().extension().string());
            if (!discoveredType) {
                continue;
            }
            if (discoveredType->typeName !=
                    std::string_view("Prefab") &&
                discoveredType->typeName !=
                    std::string_view("World Scene")) {
                continue;
            }
            const auto prefabKind =
                entry.path().extension() == ".phlo"
                ? cookedPrefabKind(entry.path())
                : std::nullopt;
            const CookedAssetType type =
                prefabKind
                ? cookedPrefabAssetType(*prefabKind)
                : *discoveredType;
            const auto relativeToMount =
                entry.path().lexically_relative(mountRoot);
            const std::string mountRelativePath =
                relativeToMount.generic_string();
            if (relativeToMount.empty() ||
                relativeToMount.is_absolute() ||
                *relativeToMount.begin() == ".." ||
                hiddenFromAssetBrowser(
                    mount,
                    mountRelativePath)) {
                continue;
            }
            const auto relativeToProject =
                entry.path().lexically_relative(projectRoot);
            if (relativeToProject.empty() ||
                relativeToProject.is_absolute() ||
                *relativeToProject.begin() == "..") {
                continue;
            }
            std::error_code sizeError;
            const std::uintmax_t bytes =
                entry.file_size(sizeError);
            const std::string projectPath =
                relativeToProject.generic_string();
            pending.push_back(PendingAsset{
                .view =
                    engine::editor::WorkspaceAsset{
                        .id = projectPath,
                        .displayName =
                            cookedAssetDisplayName(
                                entry.path(),
                                type),
                        .typeName = type.typeName,
                        .category = type.category,
                        .path = projectPath,
                        .previewable3d =
                            entry.path().extension() ==
                            ".phlo",
                        .properties = {
                            {"Asset type", type.typeName},
                            {"Prefab kind",
                             prefabKind
                                 ? *prefabKind
                                 : "Not applicable"},
                            {"Contains",
                             entry.path().extension() ==
                                     ".phlo"
                                 ? prefabDependencySummary(
                                       entry.path())
                                 : "Cooked world hierarchy"},
                            {"Format",
                             entry.path()
                                 .extension()
                                 .string()},
                            {"Content mount", mount.id},
                            {"Project path", projectPath},
                            {"Cooked size",
                             sizeError
                                 ? "Unavailable"
                                 : byteCountLabel(bytes)},
                        }},
                .sortOrder = type.sortOrder});
        }
    }
    std::sort(
        pending.begin(),
        pending.end(),
        [](const PendingAsset& left,
           const PendingAsset& right) {
            if (left.sortOrder != right.sortOrder) {
                return left.sortOrder < right.sortOrder;
            }
            if (left.view.displayName !=
                right.view.displayName) {
                return left.view.displayName <
                       right.view.displayName;
            }
            return left.view.path < right.view.path;
        });
    std::vector<engine::editor::WorkspaceAsset>
        assets;
    assets.reserve(pending.size());
    for (auto& asset : pending) {
        assets.push_back(std::move(asset.view));
    }
    return assets;
}

void appendProjectAssets(const IEditorProjectRuntime& runtime, std::vector<WorkspaceAsset>& assets) {
    const auto count = runtime.assetCount();
    assets.reserve(assets.size() + count);
    for (std::size_t index = 0; index < count; ++index) {
        const auto asset = runtime.asset(index);
        if (!asset.id || !asset.displayName || !asset.typeName || !asset.path) {
            continue;
        }
        const std::string description = asset.description ? asset.description : "";
        assets.push_back({
            .id = asset.id,
            .displayName = asset.displayName,
            .typeName = asset.typeName,
            .category = asset.category ? asset.category : "Project Assets",
            .path = asset.path,
            .previewable3d = asset.previewable,
            .sceneInstantiable = asset.sceneInstantiable,
            .properties = {
                {"Asset type", asset.typeName},
                {"Contains", description.empty() ? "Project-defined runtime asset" : description},
                {"Format", "Project runtime"},
                {"Project path", asset.path}
            },
            .projectRuntimeAsset = true
        });
    }
    std::stable_sort(assets.begin(), assets.end(), [](const WorkspaceAsset& left, const WorkspaceAsset& right) {
        if (left.category != right.category) {
            return left.category < right.category;
        }
        if (left.displayName != right.displayName) {
            return left.displayName < right.displayName;
        }
        return left.path < right.path;
    });
}

std::string resolveAssetPreviewPath(const std::filesystem::path& projectRoot, const WorkspaceAsset& asset) {
    return asset.path.find("://") != std::string::npos
        ? asset.path : (projectRoot / asset.path).lexically_normal().string();
}

} // namespace engine::editor
