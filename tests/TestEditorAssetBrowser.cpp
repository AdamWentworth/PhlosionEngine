#include "engine/assets/phlosion/PhlosionSceneArchive.h"
#include "engine/editor/EditorAssetBrowser.h"
#include "engine/editor/ProjectDescriptor.h"
#include "engine/models/PhlosionModelObject.h"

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
                       .previewable3d=true, .sceneInstantiable=true, .origin=AssetOrigin::Library},
        WorkspaceAsset{.id="five", .displayName="Other", .typeName="Model", .category="Models/ArchiveExtra", .path="five",
                       .origin=AssetOrigin::Workspace},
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
    if (filterAssetBrowser(assets, "", R"(fox "animated model" archive)") != std::vector<std::size_t>{3} ||
        filterAssetBrowser(assets, "", R"(spark "visual effect")") != std::vector<std::size_t>{1, 2} ||
        !filterAssetBrowser(assets, "", R"(fox "model animated")").empty() ||
        filterAssetBrowser(assets, "", "  model  archive  ", 0, {.origin = AssetOrigin::Workspace}) !=
            std::vector<std::size_t>{4})
        return fail("Catalog searches must combine words, quoted phrases, and asset origins.");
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
    engine::models::MeshData model;
    model.vertices.resize(3);
    model.vertices[1].position.x = 1;
    model.vertices[2].position.y = 1;
    model.indices = {0, 1, 2};
    model.boundsMax = {1, 1, 0};
    model.submeshIndexOffset = {0};
    model.submeshIndexCount = {3};
    model.submeshBaseColors = {{1, 1, 1, 1}};
    model.submeshMeshIndex = {0};
    model.triangleSubmesh = {0};
    model.nodesDefault.resize(1);
    model.nodeNames = {"Root"};
    model.nodeChildren.resize(1);
    model.nodeParent = {-1};
    model.nodeMesh = {0};
    model.nodeSkin = {-1};
    model.sceneRoots = {0};
    model.meshIndexToNode = {0};
    engine::models::CachedTextureRgba pixel;
    pixel.width = pixel.height = 1;
    pixel.rgba = {140, 90, 60, 255};
    model.submeshBaseTextures = {pixel};
    engine::models::ModelCookStats stats;
    const auto modelsRoot = (temp / "cooked").string();
    using engine::models::cookModelObject;
    if (!cookModelObject("models/lamppost", model, modelsRoot, "Object", stats, &outFail) ||
        !cookModelObject("models/torch", model, modelsRoot, "Object", stats, &outFail) ||
        !cookModelObject("models/hidden", model, modelsRoot, "Object", stats, &outFail)) return false;
    const auto hidden = std::filesystem::path(engine::models::objectPathForModel("models/hidden", modelsRoot))
        .lexically_relative(temp);
    descriptor.contentMounts[0].assetBrowserExcludePatterns.push_back(hidden.lexically_relative("cooked").generic_string());
    descriptor.contentMounts[1].assetBrowserExcludePatterns.push_back(hidden.generic_string());
    const auto resources = discoverCookedAssets(temp, descriptor);
    const auto materials = filterAssetBrowser(resources, "Materials", "");
    const auto lamppostMaps = filterAssetBrowser(resources, "Textures", "lamppost");
    const auto torchMaps = filterAssetBrowser(resources, "Textures", "torch");
    if (materials.size() != 2 || lamppostMaps.size() != 1 || lamppostMaps != torchMaps ||
        !filterAssetBrowser(resources, "Textures", "hidden").empty()) {
        return fail("Visible models must publish material slots and share searchable texture entries.");
    }
    const auto prefab = std::ranges::find(resources, "lamppost", &WorkspaceAsset::displayName);
    if (prefab == resources.end()) return fail("The test model was not catalogued.");
    const auto parts = inspectWorkspaceAsset(temp, *prefab).at("asset_parts");
    for (const auto& part : parts) {
        if (part.at("type") != "Material" && part.at("type") != "Texture") continue;
        const auto id = part.value("asset_id", std::string{});
        if (id.empty() || std::ranges::find(resources, id, &WorkspaceAsset::id) == resources.end()) {
            return fail("Model parts must link to their published browser entries.");
        }
    }
    descriptor.contentMounts[0].assetBrowserFolder = "Environment/Fixtures";
    const auto organized = discoverCookedAssets(temp, descriptor);
    const auto folderAssets = filterAssetBrowser(organized, "Environment/Fixtures/lamppost", "", 0,
        {.grouping = AssetBrowserGrouping::ContentFolders, .recursive = false});
    if (folderAssets.size() != 3 || std::ranges::none_of(folderAssets, [&](const auto index) {
        return organized[index].typeName == "Texture";
    })) return fail("A content folder must hold its model, material and texture together.");

    std::filesystem::create_directory(temp / "drafts");
    std::ofstream(temp / "drafts/candidate.phlo") << "unfinished";
    const AssetBrowserSources sources{.workspace = "drafts"};
    const auto validation = validateCookedAssets(temp, descriptor, sources);
    if (validation.assetCount != 4 || validation.externalArchiveDependencies != 2 ||
        validation.issues.size() != 1 || validation.issues.front().assetId != "cooked/saved.phscene") {
        return fail("Validation must report corrupt archives, inspect real model packages, and skip drafts and loose browser entries.");
    }
    const auto inspection = inspectWorkspaceAsset(temp, *prefab);
    const auto& reference = inspection.at("cooked_model").at("material_references").at(0);
    const auto sharedPath = temp / reference.at("project_path").get<std::string>();
    const auto checkBrokenTexture = [&](std::string_view reason) {
        const auto report = validateCookedAssets(temp, descriptor, sources);
        return report.assetCount == validation.assetCount && report.issues.size() == 3 &&
            std::ranges::count_if(report.issues, [&](const CookedAssetIssue& issue) {
                return issue.dependency == reference.at("id").get<std::string>() &&
                    issue.diagnostic.find(reason) != std::string::npos;
            }) == 2;
    };
    std::ofstream(sharedPath, std::ios::binary | std::ios::app).put('x');
    if (!checkBrokenTexture("hash mismatch")) return fail("Validation must report a shared texture's hash mismatch against both models.");
    std::filesystem::remove(sharedPath);
    if (!checkBrokenTexture("Could not open")) return fail("Validation must report a shared texture missing from both models.");

    descriptor.environments.push_back({"test/missing-scene", "Missing Scene", "cooked", "example", "removed.phscene"});
    descriptor.contentMounts.push_back({.id = "required-mount", .root = "missing-content"});
    const auto missing = validateCookedAssets(temp, descriptor, sources);
    if (missing.assetCount != 4 || missing.issues.size() != 4 ||
        std::ranges::find(missing.issues, "missing-content", &CookedAssetIssue::path) == missing.issues.end()) {
        return fail("Validation must find missing required mounts and allow logical scene paths with no cooked file.");
    }
    return true;
}
