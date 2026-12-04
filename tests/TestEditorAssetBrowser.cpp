#include "engine/assets/phlosion/PhlosionSceneArchive.h"
#include "engine/editor/EditorAssetBrowser.h"
#include "engine/editor/ProjectDescriptor.h"

#include <nlohmann/json.hpp>

#include <array>
#include <chrono>
#include <fstream>

bool test_editor_asset_browser_contract(std::string& outFail) {
    using namespace engine::editor;
    const std::array assets{
        WorkspaceAsset{.id="one", .displayName="0197_Unicorn", .typeName="Prefab", .category="Characters", .path="one.phlo"},
        WorkspaceAsset{.id="two", .displayName="Spark - Attack", .typeName="Visual Effect", .category="Battle VFX/Spark", .path="two"},
        WorkspaceAsset{.id="three", .displayName="Spark - Damage", .typeName="Visual Effect", .category="Battle VFX/Spark", .path="three",
                       .previewable3d=true, .projectRuntimeAsset=true},
        WorkspaceAsset{.id="four", .displayName="Fox", .typeName="Animated Model", .category="Models/Archive/Animals", .path="four",
                       .previewable3d=true, .sceneInstantiable=true},
        WorkspaceAsset{.id="five", .displayName="Other", .typeName="Model", .category="Models/ArchiveExtra", .path="five"},
        WorkspaceAsset{.id="six", .displayName="123", .path="misc"},
    };
    const auto fail = [&](const char* reason) { outFail = reason; return false; };
    if (filterAssetBrowser(assets, "Battle VFX", "") != std::vector<std::size_t>{1,2} ||
        filterAssetBrowser(assets, "Battle VFX/Spark", "damage") != std::vector<std::size_t>{2} ||
        filterAssetBrowser(assets, "Models/Archive", "") != std::vector<std::size_t>{3})
        return fail("Category descendants and filtered indices must retain exact source asset identities.");
    if (filterAssetBrowser(assets, "", "PREFAB", 'U') != std::vector<std::size_t>{0} ||
        filterAssetBrowser(assets, "", "FOUR") != std::vector<std::size_t>{3} ||
        filterAssetBrowser(assets, "", "SIX") != std::vector<std::size_t>{5} ||
        filterAssetBrowser(assets, "Other", "", '#') != std::vector<std::size_t>{5})
        return fail("Search must be case insensitive and alphabet browsing must skip numeric prefixes.");
    if (!filterAssetBrowser(assets, "missing", "").empty() ||
        !filterAssetBrowser({}, "", "").empty() || !assetBrowserCategories({}).empty())
        return fail("Missing/empty collections must stay empty.");
    const auto categories = assetBrowserCategories(assets);
    const auto models = std::find_if(categories.begin(), categories.end(),
        [](const auto& row) { return row.path == "Models"; });
    const auto animals = std::find_if(categories.begin(), categories.end(),
        [](const auto& row) { return row.path == "Models/Archive/Animals"; });
    if (models == categories.end() || models->count != 2 || animals == categories.end() ||
        animals->parent != "Models/Archive" || animals->label != "Animals" || animals->count != 1)
        return fail("Category tree must contain ancestors, readable labels and descendant counts.");
    if (filterAssetBrowser(assets, "", "").size() != assets.size())
        return fail("Clearing filters must restore the complete catalog.");
    if (filterAssetBrowser(assets, "Battle VFX", "", 0, {.recursive = false}).size() != 0 ||
        filterAssetBrowser(assets, "Battle VFX/Spark", "", 0, {.recursive = false}) != std::vector<std::size_t>{1, 2})
        return fail("Direct browsing must show only the contents of the selected folder.");
    if (filterAssetBrowser(assets, "", "", 0, {.use=AssetBrowserUse::Previewable}) != std::vector<std::size_t>{2, 3} ||
        filterAssetBrowser(assets, "Models", "ANIMATED", 0, {.source=AssetBrowserSource::Cooked, .use=AssetBrowserUse::Placeable}) !=
            std::vector<std::size_t>{3} ||
        filterAssetBrowser(assets, "Battle VFX", "spark", 0, {.source=AssetBrowserSource::Project}) != std::vector<std::size_t>{2})
        return fail("Asset source and use filters must combine with category and search without changing result order.");
    const std::filesystem::path root("project");
    if (std::filesystem::path(resolveAssetPreviewPath(root, assets.front())) != root / "one.phlo" ||
        resolveAssetPreviewPath(root, WorkspaceAsset{.path = "fixture://mesh/one"}) != "fixture://mesh/one")
        return fail("Preview paths must resolve against the project root and preserve virtual paths.");
    const auto temp = std::filesystem::canonical(std::filesystem::temp_directory_path()) /
        ("phlosion-asset-catalog-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    if (!std::filesystem::create_directory(temp)) {
        return fail("Could not create a scratch asset catalog.");
    }
    struct Cleanup {
        const std::filesystem::path& path;
        ~Cleanup() {
            std::error_code error;
            if (const auto resolved = std::filesystem::weakly_canonical(path, error); !error && resolved == path) {
                std::filesystem::remove_all(resolved, error);
            }
        }
    } cleanup{temp};
    std::filesystem::create_directory(temp / "cooked");
    std::filesystem::create_directory(temp / "cooked/dependencies");
    std::filesystem::create_directory(temp / "cooked/thumbnails");
    for (const auto* path : {"cooked/saved.phscene", "cooked/hidden.phlo", "cooked/loose.phmesh",
                             "cooked/another_asset.ktx2", "cooked/unrelated.phmat",
                             "cooked/dependencies/palette.ktx2", "cooked/thumbnails/post.png"}) {
        std::ofstream(temp / path) << "catalog artifact";
    }
    std::vector<std::uint8_t> prefabBytes;
    if (!engine::assets::phlosion::encodePrefabArchive("sample/prop", "Object", R"({"source":"sample"})",
            {}, {{"body.phmesh", 134u}, {"textures/palette.ktx2", 287u}}, prefabBytes)) {
        return fail("Could not encode the mounted prefab.");
    }
    {
        std::ofstream output(temp / "cooked/prop_model.phlo", std::ios::binary);
        output.write(reinterpret_cast<const char*>(prefabBytes.data()), static_cast<std::streamsize>(prefabBytes.size()));
    }
    ProjectDescriptor descriptor;
    descriptor.contentMounts.push_back({.id = "example", .root = "cooked", .assetBrowserExcludePatterns = {"hidden.*"}});
    descriptor.contentMounts.push_back({.id = "overlap", .root = ".", .assetBrowserExcludePatterns = {"cooked/hidden.*"}});
    const auto mounted = discoverCookedAssets(temp, descriptor);
    if (mounted.size() != 3 || mounted[0].id != "cooked/saved.phscene" || mounted[0].previewable3d
        || mounted[1].id != "cooked/prop_model.phlo" || !mounted[1].previewable3d
        || mounted[1].displayName != "prop model" || mounted[1].projectRuntimeAsset
        || mounted[1].typeName != "Object Prefab" || mounted[2].id != "cooked/another_asset.ktx2"
        || mounted[2].typeName != "Texture" || mounted[2].previewable3d) {
        return fail("The mounted catalog must include loose textures, hide package internals and honor exclusions and overlapping mounts.");
    }
    const auto pathFolders = assetBrowserCategories(mounted, AssetBrowserGrouping::ContentPaths);
    if (pathFolders.size() != 1 || pathFolders.front().path != "cooked" || pathFolders.front().count != 3 ||
        filterAssetBrowser(mounted, "cooked", "", 0, {.grouping = AssetBrowserGrouping::ContentPaths,
            .recursive = false}) != std::vector<std::size_t>{0, 1, 2})
        return fail("Mounted files must be browsable using their project-relative paths.");
    const auto report = describeWorkspaceAsset(mounted[1]);
    if (report.at("properties").at("Declared dependencies") != "2" ||
        report.at("properties").at("Content mount") != "example" ||
        report.at("properties").at("Declared content hash").get<std::string>().empty()) {
        return fail("The mounted catalog must report metadata from the prefab header.");
    }
    const auto inspected = inspectWorkspaceAsset(temp, mounted[1]);
    const auto& archive = inspected.at("cooked_archive");
    if (archive.at("id") != "sample/prop" || archive.at("kind") != "prefab" ||
        archive.at("metadata").at("source") != "sample" || !archive.at("files").empty() ||
        archive.at("declared_dependencies").size() != 2u ||
        archive.at("declared_dependencies")[0].at("expected_content_hash") != "86") {
        return fail("Inspection must distinguish a dependency-backed prefab archive from a cooked model.");
    }
    return true;
}
