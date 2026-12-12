#include "EditorAssetBrowser.h"

#include "engine/assets/ResourceBank.h"
#include "engine/assets/phlosion/PhlosionResourceContainer.h"
#include "engine/assets/phlosion/PhlosionCookedModelPackage.h"
#include "engine/assets/phlosion/PhlosionSceneArchive.h"
#include "engine/core/Paths.h"
#include "engine/models/PhlosionTextureDependencyStore.h"
#include "engine/models/PhlosionModelObject.h"
#include "EditorProjectPlugin.h"

#include <nlohmann/json.hpp>

#include <fstream>
#include <optional>
#include <set>
#include <sstream>
#include <stdexcept>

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
    if (extension == ".ktx2" || extension == ".png" || extension == ".jpg" || extension == ".jpeg") {
        return CookedAssetType{
            "Texture", "Textures", 6};
    }
    if (extension == ".json") {
        return CookedAssetType{
            "Metadata", "Metadata", 7};
    }
    if (extension == ".gltf" || extension == ".glb") {
        return CookedAssetType{"Model Source", "Model Sources", 8};
    }
    return std::nullopt;
}

struct PrefabMetadata {
    std::string kind;
    std::uint64_t contentHash;
    std::uint32_t dependencyCount;
    std::filesystem::path materialPath;
    std::string importId;
};

std::string materialSlotId(const WorkspaceAsset& model, std::string_view path, std::size_t index) {
    const bool imported = std::ranges::find(model.properties, "Import asset ID", &WorkspaceProperty::name)
        != model.properties.end();
    const auto stablePath = imported ? std::filesystem::path(model.path).replace_filename("model.phmat").generic_string()
                                     : std::string(path);
    return stablePath + "#slot/" + std::to_string(index + 1);
}

std::string cookedHashText(std::uint64_t contentHash) {
    std::ostringstream output;
    output << std::hex << contentHash;
    return output.str();
}

nlohmann::json describeDependencies(const std::vector<assets::phrc::Dependency>& dependencies) {
    auto records = nlohmann::json::array();
    for (const auto& dependency : dependencies) {
        records.push_back({{"id", dependency.assetId},
            {"expected_content_hash", cookedHashText(dependency.expectedContentHash)},
            {"required", (dependency.flags & assets::phrc::kDependencyRequired) != 0}});
    }
    return records;
}

nlohmann::json inspectMaterialReferences(const std::filesystem::path& projectRoot,
    const std::filesystem::path& directory, const std::vector<assets::phrc::Dependency>& dependencies) {
    auto records = describeDependencies(dependencies);
    std::set<std::string> seen;
    for (std::size_t index = 0; index < dependencies.size(); ++index) {
        const auto& dependency = dependencies[index];
        auto& record = records[index];
        models::ModelTextureDependency verified;
        std::string error;
        if (!seen.insert(dependency.assetId).second) {
            error = "PHMAT repeats texture dependency: " + dependency.assetId;
        } else if (models::texture_dependency_store::verifyDependency(directory, dependency, verified, &error)) {
            record["status"] = "verified";
            record["bytes"] = verified.byteCount;
            record["project_path"] = std::filesystem::path(verified.physicalPath)
                .lexically_relative(projectRoot.lexically_normal()).generic_string();
            continue;
        }
        record["status"] = "unavailable";
        record["diagnostic"] = std::move(error);
    }
    return records;
}

nlohmann::json describeModelParts(const WorkspaceAsset& asset, const assets::phlosion::CookedModelPackage& package,
                                  const nlohmann::json& resources, const nlohmann::json& references) {
    using nlohmann::json;
    auto parts = json::array();
    const auto directory = std::filesystem::path(asset.path).parent_path();
    const auto resourcePath = [&](const char* resource) {
        return (directory / resources.at(resource).get<std::string>()).lexically_normal().generic_string();
    };
    parts.push_back({{"name", asset.displayName}, {"type", package.skinCount ? "Skeletal Mesh" : "Static Mesh"},
        {"path", resourcePath("mesh")}, {"preview_path", asset.path},
        {"detail", std::to_string(package.vertexCount) + " vertices · " + std::to_string(package.submeshCount) + " mesh sections"}});
    if (package.skinCount) {
        auto detail = std::to_string(package.nodeCount) + " model nodes · " + std::to_string(package.skinCount) + " skins";
        std::vector<std::string> joints;
        const auto* skeleton = assets::phrc::findChunk(package.skeleton, "DATA");
        if (skeleton && models::inspectCookedJointNames(skeleton->bytes, package.skeleton.schemaVersion, joints)) {
            detail += "\n" + std::to_string(joints.size()) + " joints";
            for (const auto& joint : joints) detail += "\n" + joint;
        }
        parts.push_back({{"name", asset.displayName + " Skeleton"}, {"type", "Skeleton"},
            {"path", resourcePath("skeleton")}, {"detail", std::move(detail)}});
    }
    std::vector<models::CookedMaterialSlot> slots;
    const auto* materialData = assets::phrc::findChunk(package.materials, "DATA");
    std::string error;
    if (!materialData || !models::inspectCookedMaterialSlots(materialData->bytes, slots, &error)) {
        parts.push_back({{"name", "Material Set"}, {"type", "Material"}, {"path", resourcePath("materials")},
            {"detail", error.empty() ? "The material set has no data." : error}});
    }
    std::map<std::string, std::string> previewPaths;
    std::map<std::string, std::vector<std::string>> uses;
    for (const auto& reference : references) {
        previewPaths.emplace(reference.at("id").get<std::string>(), reference.value("project_path", std::string{}));
    }
    for (std::size_t index = 0; index < slots.size(); ++index) {
        const auto label = "Material " + std::to_string(index + 1);
        const auto materialPath = resourcePath("materials");
        auto part = json{{"name", label}, {"type", "Material"}, {"path", materialPath},
            {"asset_id", materialSlotId(asset, materialPath, index)}};
        std::string detail;
        for (const auto& binding : slots[index].textures) {
            uses[binding.assetId].push_back(label + " · " + binding.channel);
            if (!detail.empty()) detail += '\n';
            detail += binding.channel + "  " + std::to_string(binding.width) + " × " + std::to_string(binding.height);
            if (binding.channel == "Base color") part["preview_path"] = previewPaths[binding.assetId];
        }
        part["detail"] = detail.empty() ? "Scalar and color parameters" : std::move(detail);
        parts.push_back(std::move(part));
    }
    for (const auto& reference : references) {
        const auto id = reference.at("id").get<std::string>();
        const auto path = reference.value("project_path", std::string{});
        const auto& bindings = uses[id];
        auto name = bindings.empty() ? std::filesystem::path(id).stem().string() : bindings.front();
        std::string detail;
        for (const auto& binding : bindings) {
            if (!detail.empty()) detail += '\n';
            detail += binding;
        }
        if (path.empty()) detail += "\n" + reference.value("diagnostic", std::string("Texture unavailable"));
        parts.push_back({{"name", std::move(name)}, {"type", "Texture"}, {"path", path.empty() ? id : path},
            {"preview_path", path}, {"asset_id", path}, {"detail", std::move(detail)}});
    }
    for (const auto& clip : package.clips) {
        parts.push_back({{"name", clip.name}, {"type", "Animation"}, {"path", resourcePath("animations")},
            {"detail", std::to_string(clip.durationSeconds) + " seconds"}});
    }
    return parts;
}

assets::phlosion::CookedArchiveInfo readCookedArchive(const std::filesystem::path& projectRoot,
    std::string_view path, assets::phlosion::CookedArchiveKind kind) {
    assets::ResourceLoadContext context;
    assets::ResourceFileStore store(context, projectRoot);
    std::vector<std::uint8_t> bytes;
    std::string error;
    assets::phlosion::CookedArchiveInfo archive;
    if (!store.readBytes(std::string(path), bytes, &error) ||
        !assets::phlosion::inspectCookedArchive(bytes, kind, archive, &error)) {
        throw std::runtime_error(error);
    }
    return archive;
}

nlohmann::json describeCookedArchive(const std::filesystem::path& projectRoot, std::string_view path,
                                    assets::phlosion::CookedArchiveKind kind) {
    const auto archive = readCookedArchive(projectRoot, path, kind);
    auto files = nlohmann::json::array();
    for (const auto& file : archive.files) {
        files.push_back({{"path", file.virtualPath}, {"bytes", file.byteCount},
                         {"content_hash", cookedHashText(file.contentHash)}});
    }
    const bool prefab = kind == assets::phlosion::CookedArchiveKind::Prefab;
    nlohmann::json result{{"kind", prefab ? "prefab" : "scene"}, {"id", archive.id},
        {"schema_version", archive.schemaVersion}, {"content_hash", cookedHashText(archive.contentHash)},
        {"files", std::move(files)}, {"declared_dependencies", describeDependencies(archive.declaredDependencies)}};
    if (prefab) {
        result["prefab_kind"] = archive.prefabKind;
        result["metadata"] = nlohmann::json::parse(archive.metadataJson);
    }
    return result;
}

nlohmann::json readPrefabManifest(const std::filesystem::path& path) {
    assets::phrc::ManifestInspection header;
    std::string error;
    if (!assets::phrc::inspectFileManifest(path, header, &error)) {
        throw std::runtime_error(error);
    }
    return nlohmann::json::parse(header.manifestJson);
}

bool isPrefabArchive(const nlohmann::json& manifest) {
    return manifest.contains("files") && !manifest.contains("resources");
}

assets::phlosion::CookedModelPackage readCookedModel(const std::filesystem::path& path) {
    assets::phlosion::CookedModelPackage package;
    std::string error;
    if (!assets::phlosion::loadCookedModelPackage(path, package, &error)) {
        throw std::runtime_error(error);
    }
    return package;
}

std::optional<PrefabMetadata> inspectCookedPrefab(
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
        std::filesystem::path materials;
        if (const auto resources = manifest.find("resources"); resources != manifest.end() && resources->is_object()) {
            const std::filesystem::path candidate(resources->value("materials", std::string{}));
            if (!candidate.has_root_path() && candidate.extension() == ".phmat" &&
                std::ranges::none_of(candidate, [](const auto& component) { return component == ".."; })) {
                materials = (path.parent_path() / candidate).lexically_normal();
            }
        }
        std::string importId;
        if (manifest.contains("import_sources") && manifest.at("import_sources").is_array() &&
            manifest.value("source_model", std::string{}).starts_with("forge/static/")) {
            importId = manifest.value("object_id", std::string{});
        }
        return PrefabMetadata{manifest.value("prefab_kind", std::string{}), inspection.contentHash,
                              inspection.dependencyCount, std::move(materials), std::move(importId)};
    } catch (...) {
        return std::nullopt;
    }
}

CookedAssetType cookedPrefabAssetType(
    std::string_view kind) {
    if (kind == "Static Mesh") {
        return CookedAssetType{"Static Mesh", "Meshes", 2};
    }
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

// Read the small material tables during discovery. Image payloads are opened only when previewed.
void appendMaterialAssets(const std::filesystem::path& projectRoot, const std::filesystem::path& path,
                          const WorkspaceAsset& owner, std::map<std::string, WorkspaceAsset>& surfaces) {
    constexpr std::uintmax_t maxTableBytes = 4 * 1024 * 1024;
    std::error_code ec;
    const auto size = std::filesystem::file_size(path, ec);
    if (ec || size > maxTableBytes) return;
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(size));
    std::ifstream stream(path, std::ios::binary);
    assets::phrc::Document doc;
    if (!stream.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size())) ||
        !assets::phrc::decode(bytes, doc) || doc.magic != assets::phrc::magic("PHMT")) return;
    const auto* data = assets::phrc::findChunk(doc, "DATA");
    std::vector<models::CookedMaterialSlot> slots;
    if (!data || !models::inspectCookedMaterialSlots(data->bytes, slots)) return;

    const auto projectPath = path.lexically_relative(projectRoot).generic_string();
    const auto collection = owner.category + "/" + owner.displayName;
    std::map<std::string, std::string> texturePaths;
    for (const auto& dependency : doc.dependencies) {
        std::filesystem::path texture;
        if (!models::texture_dependency_store::resolveDependencyPath(path.parent_path(), dependency.assetId, texture)) continue;
        const auto relative = texture.lexically_relative(projectRoot);
        if (relative.empty() || relative.has_root_path() || *relative.begin() == ".." ||
            !std::filesystem::is_regular_file(texture, ec)) continue;
        texturePaths.emplace(dependency.assetId, relative.generic_string());
    }
    for (std::size_t index = 0; index < slots.size(); ++index) {
        const auto materialName = owner.displayName + " · Material " + std::to_string(index + 1);
        WorkspaceAsset material;
        material.id = materialSlotId(owner, projectPath, index);
        material.displayName = materialName;
        material.typeName = "Material";
        material.category = "Materials/" + collection;
        material.path = projectPath;
        material.contentFolder = owner.contentFolder;
        material.origin = owner.origin;
        material.sourceAssetIds.push_back(owner.id);
        material.properties = {{"Model", owner.displayName}, {"Project path", projectPath}};
        for (const auto& binding : slots[index].textures) {
            const auto dimensions = std::to_string(binding.width) + " × " + std::to_string(binding.height);
            const auto found = texturePaths.find(binding.assetId);
            if (found == texturePaths.end()) {
                material.properties.push_back({binding.channel, dimensions + " · unavailable"});
                continue;
            }
            const auto& texturePath = found->second;
            const auto use = materialName + " · " + binding.channel;
            material.properties.push_back({binding.channel, dimensions + "\n" + texturePath});
            if (binding.channel == "Base color") material.thumbnailPath = texturePath;
            auto [entry, inserted] = surfaces.try_emplace(texturePath);
            auto& texture = entry->second;
            if (inserted) {
                texture.id = texture.path = texturePath;
                texture.displayName = use;
                texture.typeName = "Texture";
                texture.category = "Textures/" + collection;
                texture.contentFolder = owner.contentFolder;
                texture.origin = owner.origin;
                texture.properties = {{"Dimensions", dimensions}, {"Project path", texturePath}};
            }
            if (texture.sourceAssetIds.empty() || texture.sourceAssetIds.back() != owner.id) {
                texture.sourceAssetIds.push_back(owner.id);
            }
            texture.searchTerms += "\n" + use;
        }
        surfaces.emplace(material.id, std::move(material));
    }
}

} // namespace

std::vector<WorkspaceAsset> discoverCookedAssets(
    const std::filesystem::path& projectRoot,
    const ProjectDescriptor& descriptor,
    const AssetBrowserSources& sources) {
    struct PendingAsset {
        engine::editor::WorkspaceAsset view;
        int sortOrder = 0;
    };
    std::vector<PendingAsset> pending;
    std::map<std::filesystem::path, std::size_t> materialOwners;
    std::set<std::string> listedPaths;
    using BrowserMount = std::pair<const ContentMount*, AssetOrigin>;
    std::vector<BrowserMount> mounts;
    const ContentMount drafts{.id = "workspace", .root = sources.workspace,
        .assetBrowserExcludePatterns = {}, .required = false};
    if (!drafts.root.empty()) mounts.emplace_back(&drafts, AssetOrigin::Workspace);
    for (const auto& mount : descriptor.contentMounts) {
        mounts.emplace_back(&mount, std::ranges::find(sources.libraryMounts, mount.id) != sources.libraryMounts.end()
            ? AssetOrigin::Library : AssetOrigin::Project);
    }
    // Prefer explicit draft and library sources when a broad project mount also includes them.
    std::ranges::stable_sort(mounts, std::ranges::greater{}, &BrowserMount::second);
    for (const auto& [mountPtr, origin] : mounts) {
        const auto& mount = *mountPtr;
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
            const auto localName = paths::toUtf8(entry.path().filename());
            const bool cookerTemporary = entry.path().parent_path().filename() == "objects" &&
                (localName.find(".partial.") != std::string::npos || localName.find(".backup.") != std::string::npos);
            if (localName == ".phlosion" || cookerTemporary) {
                iterator.disable_recursion_pending();
                iterator.increment(iteratorError);
                continue;
            }
            iterator.increment(iteratorError);
            std::error_code typeError;
            if (!entry.is_regular_file(typeError) ||
                typeError) {
                continue;
            }
            const auto extension = paths::toUtf8(entry.path().extension());
            const auto discoveredType = cookedAssetType(extension);
            if (!discoveredType) {
                continue;
            }
            const std::string_view typeName = discoveredType->typeName;
            const bool modelSource = typeName == "Model Source" && origin == AssetOrigin::Workspace;
            if (typeName != "Prefab" && typeName != "World Scene" && typeName != "Texture" && !modelSource) {
                continue;
            }
            const auto relativeToMount =
                entry.path().lexically_relative(mountRoot);
            if (typeName == "Texture" && std::ranges::any_of(relativeToMount.parent_path(),
                    [](const auto& part) { return part == "dependencies" || part == "thumbnails"; })) {
                continue;
            }
            const std::string mountRelativePath = modelSource ? paths::toUtf8(relativeToMount) : relativeToMount.generic_string();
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
            const std::string projectPath = modelSource ? paths::toUtf8(relativeToProject) : relativeToProject.generic_string();
            if (!listedPaths.insert(projectPath).second) {
                continue;
            }
            const bool prefab = discoveredType->typeName == std::string_view("Prefab");
            const auto metadata = prefab ? inspectCookedPrefab(entry.path()) : std::nullopt;
            const auto type = metadata && !metadata->kind.empty()
                ? cookedPrefabAssetType(metadata->kind) : *discoveredType;
            const auto name = modelSource ? localName : cookedAssetDisplayName(entry.path(), type);
            const auto folder = std::filesystem::path(mount.assetBrowserFolder) /
                (metadata && !metadata->importId.empty() ? std::filesystem::path("Imported")
                    : metadata && !metadata->materialPath.empty() && !mount.assetBrowserFolder.empty()
                        ? std::filesystem::path(name) : relativeToMount.parent_path());
            std::error_code sizeError;
            const std::uintmax_t bytes =
                entry.file_size(sizeError);
            pending.push_back(PendingAsset{
                .view =
                    engine::editor::WorkspaceAsset{
                        .id = projectPath,
                        .displayName = name,
                        .typeName = type.typeName,
                        .category = type.category,
                        .path = projectPath,
                        .previewable3d = entry.path().extension() == ".phlo",
                        .properties = {
                            {"Asset type", type.typeName},
                            {"Format", extension},
                            {"Content mount", mount.id},
                            {"Project path", projectPath},
                            {modelSource ? "Source size" : "Cooked size",
                             sizeError
                                 ? "Unavailable"
                                 : byteCountLabel(bytes)},
                        },
                        .contentFolder = modelSource ? paths::toUtf8(folder) : folder.generic_string(),
                        .origin = origin,
                        .modelSource = modelSource,
                        .staticImportMount = metadata && metadata->kind == "Static Mesh" &&
                            !metadata->importId.empty() && origin == AssetOrigin::Project ? mount.id : std::string{}},
                .sortOrder = type.sortOrder});
            auto& properties = pending.back().view.properties;
            if (metadata) {
                if (!metadata->materialPath.empty()) {
                    materialOwners.try_emplace(metadata->materialPath, pending.size() - 1);
                }
                properties.push_back({"Prefab kind", metadata->kind.empty() ? "Unspecified" : metadata->kind});
                if (!metadata->importId.empty()) properties.push_back({"Import asset ID", metadata->importId});
                properties.push_back({"Declared dependencies", std::to_string(metadata->dependencyCount)});
                properties.push_back({"Declared content hash", cookedHashText(metadata->contentHash)});
            } else if (prefab) {
                properties.push_back({"Prefab metadata", "Unavailable"});
            } else if (typeName == "World Scene") {
                properties.push_back({"Contains", "Cooked world hierarchy"});
            }
        }
    }
    std::map<std::string, WorkspaceAsset> surfaces;
    for (const auto& [path, index] : materialOwners) {
        appendMaterialAssets(projectRoot, path, pending[index].view, surfaces);
    }
    for (auto& asset : pending) {
        if (const auto found = surfaces.find(asset.view.id); found != surfaces.end()) {
            asset.view = std::move(found->second);
            surfaces.erase(found);
        }
    }
    for (auto& [id, asset] : surfaces) {
        const auto order = asset.typeName == "Material" ? 3 : 6;
        pending.push_back({std::move(asset), order});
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
            .projectRuntimeAsset = true,
            .searchTerms = description
        });
    }
    std::stable_sort(assets.begin(), assets.end(), [](const WorkspaceAsset& left, const WorkspaceAsset& right) {
        if (left.category != right.category) {
            return left.category < right.category;
        }
        if (left.displayName != right.displayName) {
            return left.displayName < right.displayName;
        }
        if (left.path != right.path) {
            return left.path < right.path;
        }
        return left.id < right.id;
    });
}

nlohmann::json describeWorkspaceAsset(const WorkspaceAsset& asset) {
    auto properties = nlohmann::json::object();
    for (const auto& property : asset.properties) {
        properties[property.name] = property.value;
    }
    return {{"id", asset.id}, {"display_name", asset.displayName}, {"type", asset.typeName},
            {"category", asset.category}, {"path", asset.path}, {"previewable", asset.previewable3d},
            {"scene_instantiable", asset.sceneInstantiable}, {"project_runtime", asset.projectRuntimeAsset},
            {"origin", assetOriginLabel(asset.origin)}, {"used_in_scene", asset.usedInScene},
            {"model_source", asset.modelSource}, {"properties", std::move(properties)}};
}

std::string_view assetOriginLabel(AssetOrigin origin) {
    switch (origin) {
    case AssetOrigin::Library: return "Libraries";
    case AssetOrigin::Workspace: return "Workspace";
    default: return "Project Content";
    }
}

void updateWorkspaceAssetContext(const IEditorProjectRuntime& runtime, DescribeEditorAssetBrowserFn describe,
                                 std::vector<WorkspaceAsset>& assets) {
    std::set<std::string, std::less<>> libraries, used, staticMounts;
    if (describe) {
        std::string records;
        describe(&runtime, &records);
        const auto context = nlohmann::json::parse(records, nullptr, false);
        if (context.is_object()) {
            const auto readIds = [&](const char* key, auto& ids) {
                const auto rows = context.find(key);
                if (rows == context.end() || !rows->is_array()) return;
                for (const auto& id : *rows) {
                    if (const auto value = id.get_ptr<const std::string*>(); value && !value->empty()) ids.insert(*value);
                }
            };
            readIds("library_ids", libraries);
            readIds("used_ids", used);
            readIds("placeable_static_mounts", staticMounts);
        }
    }
    for (std::size_t index = 0; index < runtime.layoutObjectCount(); ++index) {
        const auto object = runtime.layoutObject(index);
        if (object.prefabAssetId && *object.prefabAssetId && !object.suppressed) used.emplace(object.prefabAssetId);
    }
    for (auto& asset : assets) {
        if (!asset.staticImportMount.empty())
            asset.sceneInstantiable = staticMounts.contains(asset.staticImportMount);
        if (asset.projectRuntimeAsset) asset.origin = libraries.contains(asset.id) ? AssetOrigin::Library : AssetOrigin::Project;
        asset.usedInScene = asset.origin != AssetOrigin::Workspace && (used.contains(asset.id) ||
            std::ranges::any_of(asset.sourceAssetIds, [&](const auto& id) { return used.contains(id); }));
    }
}
std::string resolveAssetPreviewPath(const std::filesystem::path& projectRoot, const WorkspaceAsset& asset) {
    return asset.path.find("://") != std::string::npos
        ? asset.path : (projectRoot / asset.path).lexically_normal().string();
}

nlohmann::json inspectWorkspaceAsset(const std::filesystem::path& projectRoot, const WorkspaceAsset& asset) {
    auto result = describeWorkspaceAsset(asset);
    if (asset.projectRuntimeAsset) {
        return result;
    }
    const auto kind = cookedAssetType(std::filesystem::path(asset.path).extension().string());
    if (!kind) {
        return result;
    }
    using assets::phlosion::CookedArchiveKind;
    if (std::string_view(kind->typeName) == "World Scene") {
        result["cooked_archive"] = describeCookedArchive(projectRoot, asset.path, CookedArchiveKind::Scene);
        return result;
    }
    if (std::string_view(kind->typeName) != "Prefab") {
        return result;
    }
    const auto path = projectRoot / asset.path;
    const auto manifest = readPrefabManifest(path);
    if (isPrefabArchive(manifest)) {
        result["cooked_archive"] = describeCookedArchive(projectRoot, asset.path, CookedArchiveKind::Prefab);
        return result;
    }

    const auto package = readCookedModel(path);
    auto clips = nlohmann::json::array();
    for (const auto& clip : package.clips) {
        clips.push_back({{"name", clip.name}, {"duration_seconds", clip.durationSeconds}});
    }
    result["cooked_model"] = {
        {"object_id", package.objectId}, {"prefab_kind", package.prefabKind},
        {"schema_version", package.root.schemaVersion}, {"content_hash", cookedHashText(package.root.contentHash)},
        {"vertex_count", package.vertexCount}, {"index_count", package.indexCount},
        {"submesh_count", package.submeshCount}, {"node_count", package.nodeCount}, {"skin_count", package.skinCount},
        {"clips", std::move(clips)}, {"dependencies", describeDependencies(package.root.dependencies)},
        {"material_references", inspectMaterialReferences(projectRoot, path.parent_path(), package.materials.dependencies)}
    };
    if (const auto imported = manifest.find("import_sources"); imported != manifest.end() && imported->is_array()) {
        result["cooked_model"]["import_sources"] = *imported;
    }
    result["asset_parts"] = describeModelParts(asset, package, manifest.at("resources"),
        result["cooked_model"]["material_references"]);
    return result;
}

std::vector<CookedAssetIssue> validateCookedAssetMounts(const std::filesystem::path& projectRoot,
    const ProjectDescriptor& descriptor) {
    std::vector<CookedAssetIssue> issues;
    for (const auto& mount : descriptor.contentMounts) {
        if (!mount.required) continue;
        std::error_code error;
        if (!std::filesystem::is_directory(projectRoot / mount.root, error)) {
            issues.push_back({{}, mount.root.generic_string(), {}, "Required content mount '" + mount.id + "' is unavailable."});
        }
    }
    return issues;
}

CookedAssetValidation validateCookedAssets(const std::filesystem::path& projectRoot,
    const ProjectDescriptor& descriptor, const AssetBrowserSources& sources) {
    CookedAssetValidation validation;
    validation.issues = validateCookedAssetMounts(projectRoot, descriptor);
    using assets::phlosion::CookedArchiveKind;
    std::map<std::pair<std::filesystem::path, std::uint64_t>, std::string> textureErrors;
    for (const auto& asset : discoverCookedAssets(projectRoot, descriptor, sources)) {
        if (asset.origin == AssetOrigin::Workspace) continue;
        const auto kind = cookedAssetType(std::filesystem::path(asset.path).extension().string());
        if (!kind) continue;
        const std::string_view type = kind->typeName;
        if (type != "Prefab" && type != "World Scene") continue;

        ++validation.assetCount;
        try {
            const auto path = projectRoot / asset.path;
            if (type == "World Scene" || isPrefabArchive(readPrefabManifest(path))) {
                const auto archiveKind = type == "World Scene" ? CookedArchiveKind::Scene : CookedArchiveKind::Prefab;
                validation.externalArchiveDependencies += readCookedArchive(projectRoot, asset.path, archiveKind).declaredDependencies.size();
                continue;
            }
            const auto package = readCookedModel(path);
            std::set<std::string> seen;
            for (const auto& dependency : package.materials.dependencies) {
                std::filesystem::path texture;
                std::string error;
                if (!seen.insert(dependency.assetId).second) {
                    error = "PHMAT repeats texture dependency: " + dependency.assetId;
                } else if (models::texture_dependency_store::resolveDependencyPath(path.parent_path(), dependency.assetId, texture, &error)) {
                    auto [cached, inserted] = textureErrors.try_emplace({texture.lexically_normal(), dependency.expectedContentHash});
                    if (inserted) {
                        models::ModelTextureDependency verified;
                        models::texture_dependency_store::verifyDependency(path.parent_path(), dependency, verified, &cached->second);
                    }
                    error = cached->second;
                }
                if (!error.empty()) validation.issues.push_back({asset.id, asset.path, dependency.assetId, std::move(error)});
            }
        } catch (const std::exception& error) {
            validation.issues.push_back({asset.id, asset.path, {}, error.what()});
        }
    }
    return validation;
}

} // namespace engine::editor
