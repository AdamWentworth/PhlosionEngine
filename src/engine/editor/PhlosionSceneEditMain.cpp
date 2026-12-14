#include "engine/editor/EditorAssetBrowser.h"
#include "engine/editor/EditorAssetPlacement.h"
#include "engine/editor/EditorDynamicLibrary.h"
#include "engine/editor/EditorLandscape.h"
#include "engine/editor/EditorProjectCommands.h"
#include "engine/editor/EditorProjectPluginContract.h"
#include "engine/editor/EditorSceneTransformScript.h"
#include "engine/editor/ProjectDescriptor.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <limits>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_set>
#include <utility>
#include <vector>

namespace {

using namespace engine::editor;
using nlohmann::json;

constexpr auto kUsage = "Usage: PhlosionSceneEdit --project=<descriptor> [--scene=<id>] "
                        "[--assets [--asset-query=<text>] [--asset-category=<path>] "
                        "[--asset-origin=project|library|workspace] [--asset-source=cooked|project] [--asset-use=previewable|placeable]] "
                        "[--asset=<id-or-path>] [--game-previews] [--project-commands] [--actor-details=<id>] [--measure-mesh=<id> ...] "
                        "[--landscape] [--script=<path> | --plan=<path> | --placement-plan=<path> "
                        "| --actor-field-plan=<path> | --landscape-plan=<path>\n"
                        " | --import-landscape-palette=<path> | --export-landscape-palette=<path>] [--write]\n"
                        "       PhlosionSceneEdit --project=<descriptor> --cooked-asset=<id-or-path> [...]\n"
                        "       PhlosionSceneEdit --project=<descriptor> --validate-cooked-assets";

struct Options {
    std::filesystem::path project;
    std::filesystem::path script;
    std::filesystem::path plan;
    std::filesystem::path placementPlan;
    std::filesystem::path actorFieldPlan;
    std::filesystem::path landscapePlan;
    std::filesystem::path importPalette, exportPalette;
    std::string scene;
    std::string actorDetails;
    std::string asset;
    std::string assetQuery;
    std::string assetCategory;
    std::unordered_set<std::string> measureMeshes;
    std::vector<std::string> cookedAssets;
    AssetBrowserFilters assetFilters;
    bool write = false;
    bool assets = false;
    bool landscape = false;
    bool gamePreviews = false;
    bool projectCommands = false;
    bool validateCookedAssets = false;
};

Options parseOptions(int argc, char** argv) {
    Options options;
    for (int index = 1; index < argc; ++index) {
        const std::string_view arg(argv[index]);
        const auto separator = arg.find('=');
        if (arg == "--write" && !options.write) {
            options.write = true;
            continue;
        }
        if (arg == "--landscape" && !options.landscape) {
            options.landscape = true;
            continue;
        }
        if (arg == "--assets" && !options.assets) {
            options.assets = true;
            continue;
        }
        if (arg == "--game-previews" && !options.gamePreviews) {
            options.gamePreviews = true;
            continue;
        }
        if (arg == "--project-commands" && !options.projectCommands) {
            options.projectCommands = true;
            continue;
        }
        if (arg == "--validate-cooked-assets" && !options.validateCookedAssets) {
            options.validateCookedAssets = true;
            continue;
        }
        if (separator == std::string_view::npos || separator + 1 == arg.size()) {
            throw std::runtime_error("Invalid scene edit option " + std::string(arg));
        }
        const auto name = arg.substr(0, separator);
        const auto value = arg.substr(separator + 1);
        if (name == "--project" && options.project.empty()) {
            options.project = value;
        } else if (name == "--script" && options.script.empty()) {
            options.script = value;
        } else if (name == "--plan" && options.plan.empty()) {
            options.plan = value;
        } else if (name == "--measure-mesh") {
            if (options.measureMeshes.size() >= 128 || !options.measureMeshes.emplace(value).second)
                throw std::runtime_error("Choose at most 128 distinct object IDs for mesh measurement.");
        } else if (name == "--actor-field-plan" && options.actorFieldPlan.empty()) {
            options.actorFieldPlan = value;
        } else if (name == "--import-landscape-palette" && options.importPalette.empty()) {
            options.importPalette = std::filesystem::path(std::u8string(value.begin(),value.end()));
        } else if (name == "--export-landscape-palette" && options.exportPalette.empty()) {
            options.exportPalette = std::filesystem::path(std::u8string(value.begin(),value.end()));
        } else if (name == "--landscape-plan" && options.landscapePlan.empty()) {
            options.landscapePlan = value;
        } else if (name == "--placement-plan" && options.placementPlan.empty()) {
            options.placementPlan = value;
        } else if (name == "--scene" && options.scene.empty()) {
            options.scene = value;
        } else if (name == "--actor-details" && options.actorDetails.empty()) {
            options.actorDetails = value;
        } else if (name == "--asset" && options.asset.empty()) {
            options.asset = value;
        } else if (name == "--cooked-asset") {
            options.cookedAssets.emplace_back(value);
        } else if (name == "--asset-query" && options.assetQuery.empty()) {
            options.assetQuery = value;
        } else if (name == "--asset-category" && options.assetCategory.empty()) {
            options.assetCategory = value;
        } else if (name == "--asset-origin" && !options.assetFilters.origin) {
            constexpr std::array<std::pair<std::string_view, AssetOrigin>, 3> origins{{
                {"project", AssetOrigin::Project}, {"library", AssetOrigin::Library}, {"workspace", AssetOrigin::Workspace}}};
            const auto found = std::ranges::find_if(origins, [&](const auto& origin) { return origin.first == value; });
            if (found == origins.end()) throw std::runtime_error("Choose --asset-origin=project, library, or workspace.");
            options.assetFilters.origin = found->second;
        } else if (name == "--asset-source" && options.assetFilters.source == AssetBrowserSource::All) {
            if (value != "cooked" && value != "project") {
                throw std::runtime_error("Choose --asset-source=cooked or --asset-source=project.");
            }
            options.assetFilters.source = value == "cooked" ? AssetBrowserSource::Cooked : AssetBrowserSource::Project;
        } else if (name == "--asset-use" && options.assetFilters.use == AssetBrowserUse::All) {
            if (value != "previewable" && value != "placeable") {
                throw std::runtime_error("Choose --asset-use=previewable or --asset-use=placeable.");
            }
            options.assetFilters.use = value == "previewable" ? AssetBrowserUse::Previewable : AssetBrowserUse::Placeable;
        } else {
            throw std::runtime_error("Unknown or repeated scene edit option " + std::string(name));
        }
    }
    const auto editCount = std::ranges::count(std::array{
        options.script.empty(), options.plan.empty(), options.placementPlan.empty(),
        options.actorFieldPlan.empty(), options.landscapePlan.empty(),
        options.importPalette.empty(),options.exportPalette.empty()}, false);
    if (options.project.empty() || editCount > 1 ||
        (options.write && editCount == 0)) {
        throw std::runtime_error(kUsage);
    }
    if ((!options.importPalette.empty()||!options.exportPalette.empty())&&!options.write)
        throw std::runtime_error("Landscape palette transfers require --write.");
    if ((options.write && !options.actorDetails.empty()) ||
        (!options.actorFieldPlan.empty() && (options.assets || !options.asset.empty() || options.projectCommands ||
            options.gamePreviews || !options.actorDetails.empty()))) {
        throw std::runtime_error("Actor detail inspection and edits require separate commands.");
    }
    if (!options.assets && (!options.assetQuery.empty() || !options.assetCategory.empty() ||
        options.assetFilters.origin || options.assetFilters.source != AssetBrowserSource::All ||
        options.assetFilters.use != AssetBrowserUse::All)) {
        throw std::runtime_error("Asset catalog filters require --assets.");
    }
    if (!options.measureMeshes.empty() && (editCount || options.validateCookedAssets || !options.cookedAssets.empty())) {
        throw std::runtime_error("Request mesh measurements separately from edits or cooked asset inspection.");
    }
    if (options.validateCookedAssets && !options.cookedAssets.empty()) {
        throw std::runtime_error("Cooked asset validation cannot be combined with individual asset inspection.");
    }
    if ((options.validateCookedAssets || !options.cookedAssets.empty()) &&
        (!options.scene.empty() || options.write || options.assets ||
        !options.asset.empty() || !options.script.empty() || !options.plan.empty() ||
        !options.placementPlan.empty() || !options.actorFieldPlan.empty() || !options.landscapePlan.empty() ||
        options.landscape || options.gamePreviews || options.projectCommands || !options.actorDetails.empty())) {
        throw std::runtime_error("Cooked asset inspection cannot be combined with scene operations.");
    }
    return options;
}

json layoutObjects(const IEditorProjectRuntime& runtime) {
    auto objects = json::array();
    std::unordered_set<std::string> ids;
    const auto count = runtime.layoutObjectCount();
    for (std::size_t index = 0; index < count; ++index) {
        const auto object = runtime.layoutObject(index);
        if (!object.stableId || !*object.stableId) {
            continue;
        }
        if (!ids.emplace(object.stableId).second) {
            throw std::runtime_error("Duplicate scene object ID " + std::string(object.stableId));
        }
        auto entry = describeSceneTransform({object.stableId,
            {object.translation, object.rotationDegrees, object.scale, object.suppressed}, object.capabilities});
        entry["name"] = object.displayName ? object.displayName : "";
        entry["type"] = object.typeName ? object.typeName : "";
        entry["category"] = object.categoryPath ? object.categoryPath : "";
        entry["coordinate_system"] = object.coordinateSystem ? object.coordinateSystem : "";
        if (object.targetKind && *object.targetKind) entry["target_kind"] = object.targetKind;
        if (object.capabilities & EditorProjectLayoutReadOnlyDetails) entry["read_only_details"] = true;
        if (object.prefabAssetId && *object.prefabAssetId) entry["prefab_asset_id"] = object.prefabAssetId;
        const std::array translationAxes{
            editorProjectLayoutCanTranslateAxis(object.capabilities, 0),
            editorProjectLayoutCanTranslateAxis(object.capabilities, 1),
            editorProjectLayoutCanTranslateAxis(object.capabilities, 2)};
        entry["editable"] = {
            {"translation", std::ranges::any_of(translationAxes, [](bool writable) { return writable; })},
            {"translation_axes", translationAxes},
            {"rotation_degrees", (object.capabilities & EditorProjectLayoutRotate) != 0},
            {"scale", (object.capabilities & EditorProjectLayoutScale) != 0},
            {"suppressed", (object.capabilities & EditorProjectLayoutSuppress) != 0}
        };
        objects.push_back(std::move(entry));
    }
    return objects;
}

json gamePreviews(const IEditorProjectRuntime& runtime, std::string_view sceneId) {
    auto scenarios = json::array();
    const auto count = runtime.gamePreviewCount();
    for (std::size_t index = 0; index < count; ++index) {
        const auto preview = runtime.gamePreview(index);
        if (!preview.id || !*preview.id || (preview.sceneId && *preview.sceneId && preview.sceneId != sceneId)) {
            continue;
        }
        scenarios.push_back({{"id", preview.id}, {"display_name", preview.displayName ? preview.displayName : preview.id},
            {"group", preview.group ? preview.group : ""}, {"description", preview.description ? preview.description : ""},
            {"scene_id", preview.sceneId ? preview.sceneId : ""}});
    }
    return scenarios;
}

json describeCommandField(const ProjectCommandField& field, const char* valueKey, bool editable = true) {
    json value{{"id", field.id}, {"display_name", field.name}, {"description", field.description}};
    if (field.kind == EditorProjectCommandFieldKind::Boolean) {
        value["type"] = "boolean";
        value[valueKey] = field.defaultBoolean;
    } else {
        value["type"] = "number";
        value[valueKey] = field.defaultFloat;
        if (editable) {
            value["minimum"] = field.minimum;
            value["maximum"] = field.maximum;
            value["step"] = field.step;
        }
    }
    return value;
}

json describeProjectCommands(const IEditorProjectRuntime& runtime) {
    auto result = json::array();
    for (const auto& command : projectCommandCatalog(runtime)) {
        auto fields = json::array();
        for (const auto& field : command.fields) {
            fields.push_back(describeCommandField(field, "default"));
        }
        result.push_back({{"id", command.id}, {"display_name", command.name}, {"category", command.category},
            {"description", command.description}, {"button_label", command.button},
            {"confirmation_required", command.confirmationRequired}, {"confirmation_text", command.confirmation},
            {"fields", std::move(fields)}});
    }
    return result;
}

const json& requireSceneObject(const json& objects, const std::string& actorId) {
    const auto match = std::ranges::find_if(objects, [&](const auto& object) { return object.at("id") == actorId; });
    if (match == objects.end()) throw std::runtime_error("Unknown scene object " + actorId + ".");
    return *match;
}

const EditorSceneActorTools* actorTools(const DynamicLibrary& module) {
    const auto provider = module.function<EditorSceneActorToolsFn>(kEditorSceneActorToolsSymbol);
    return provider ? provider() : nullptr;
}

EditorSceneActorPrefab actorPrefab(const DynamicLibrary& module, const IEditorProjectRuntime& runtime,
    const std::string& actorId) {
    const auto provider = module.function<EditorSceneActorPrefabFn>(kEditorSceneActorPrefabSymbol);
    return provider ? provider(&runtime, actorId.c_str()) : EditorSceneActorPrefab{};
}

json describeActorFields(const ActorDetails& details, bool editable) {
    auto fields = json::array();
    for (const auto& field : details.fields) {
        auto entry = describeCommandField(field, "value", editable && !field.readOnly);
        if (!field.section.empty()) {
            entry["section"] = field.section;
            entry["editable"] = editable && !field.readOnly;
        }
        if (field.textValue) {
            entry["type"] = "string";
            entry["value"] = *field.textValue;
        }
        fields.push_back(std::move(entry));
    }
    return fields;
}

json describeActorDetails(const IEditorProjectRuntime& runtime, const DynamicLibrary& module,
    const std::string& actorId, const json& objects) {
    const auto& object = requireSceneObject(objects, actorId);
    const auto* tools = actorTools(module);
    const auto inspector = module.function<EditorSceneInspectorFn>(kEditorSceneInspectorSymbol);
    const auto details = readActorDetails(runtime, tools, inspector, actorId.c_str());
    if (!details) throw std::runtime_error("The project returned invalid Inspector fields for " + actorId + ".");
    const bool editable = tools && tools->setDetail && !object.value("read_only_details", false);
    json result{{"object_id", actorId}, {"fields", describeActorFields(*details, editable)}, {"editable", editable}};
    const auto prefab = actorPrefab(module, runtime, actorId);
    if (prefab.targetId && *prefab.targetId) {
        const std::string target(prefab.targetId);
        const std::string name(prefab.displayName ? prefab.displayName : "");
        const auto defaults = readActorDetails(runtime, tools, inspector, target.c_str());
        if (defaults) {
            result["prefab"] = {{"name", name}, {"has_overrides", prefab.hasOverrides},
                {"fields", describeActorFields(*defaults, editable)}};
        }
    }
    if (!details->category.empty()) result["category"] = details->category;
    if(const auto provider=module.function<EditorSceneActorAuthoringFn>(kEditorSceneActorAuthoringSymbol)) {
        const auto* authoring=provider();
        std::string records;
        if(authoring&&authoring->describeLinks&&authoring->describeLinks(&runtime,actorId.c_str(),&records))
            result["links"]=json::parse(records);
    }
    EditorSceneCameraPose pose;
    if (tools && tools->cameraPose && tools->cameraPose(&runtime, actorId.c_str(), &pose)) {
        result["camera"] = {{"position", pose.position}, {"target", pose.target},
            {"vertical_fov_degrees", pose.verticalFovDegrees}, {"near_plane", pose.nearPlane}, {"far_plane", pose.farPlane}};
    }
    return result;
}

ActorFieldValue actorFieldValue(const json& value) {
    if (value.is_boolean()) return value.get<bool>();
    if (value.is_number()) {
        const auto number = value.get<double>();
        if (std::isfinite(number) && std::abs(number) <= std::numeric_limits<float>::max()) {
            return static_cast<float>(number);
        }
    }
    throw std::runtime_error("Actor field values must be booleans or finite numbers.");
}

json applyActorFieldPlan(const Options& options, const ProjectDescriptor& descriptor, IEditorProjectRuntime& runtime,
    const DynamicLibrary& module) {
    if (!std::filesystem::is_regular_file(options.actorFieldPlan) || std::filesystem::file_size(options.actorFieldPlan) > 16'384) {
        throw std::runtime_error("The Inspector edit plan must be a file no larger than 16 KiB.");
    }
    std::ifstream source(options.actorFieldPlan, std::ios::binary);
    const auto plan = json::parse(source);
    if (!plan.is_object() || plan.size() != 7 + std::size_t(plan.contains("scope")) ||
        plan.value("schema", "") != "phlosion-actor-field-edit-v1") {
        throw std::runtime_error("Use the phlosion-actor-field-edit-v1 schema.");
    }
    if (plan.at("project_id") != descriptor.projectId || plan.at("scene_id") != descriptor.startupSceneId) {
        throw std::runtime_error("The Inspector edit plan belongs to a different project or scene.");
    }
    const auto actorId = plan.at("object_id").get<std::string>();
    const auto fieldId = plan.at("field_id").get<std::string>();
    if (actorId.find('\0') != std::string::npos || fieldId.find('\0') != std::string::npos) {
        throw std::runtime_error("Inspector IDs cannot contain null bytes.");
    }
    const auto objects = layoutObjects(runtime);
    if (requireSceneObject(objects, actorId).value("read_only_details", false)) {
        throw std::runtime_error("The Inspector fields for " + actorId + " are read-only.");
    }
    auto target = actorId;
    const auto scope = plan.value("scope", "instance");
    if(scope=="link") {
        const auto provider=module.function<EditorSceneActorAuthoringFn>(kEditorSceneActorAuthoringSymbol);
        const auto* tools=provider?provider():nullptr;
        std::string records;
        if(!tools||!tools->describeLinks||!tools->setLink||!tools->describeLinks(&runtime,actorId.c_str(),&records))
            throw std::runtime_error("The actor has no authorable links.");
        const auto links=json::parse(records);
        const auto link=std::ranges::find_if(links,[&](const auto& x){return x.at("id")==fieldId;});
        const auto expected=plan.at("expected").get<std::string>();
        const auto value=plan.at("value").get<std::string>();
        if(link==links.end()||link->at("value")!=expected)
            throw std::runtime_error("The actor link changed or no longer exists.");
        if(std::ranges::none_of(link->at("options"),[&](const auto& x){return x.at("id")==value;}))
            throw std::runtime_error("Select a compatible actor link target.");
        std::string error;
        if(options.write&&value!=expected&&!tools->setLink(&runtime,actorId.c_str(),fieldId.c_str(),value.c_str(),&error))
            throw std::runtime_error(error.empty()?"The project rejected the actor link.":error);
        return {{"object_id",actorId},{"field_id",fieldId},{"saved",options.write},{"before",expected},{"after",value}};
    }
    if (scope == "prefab") {
        const auto prefab = actorPrefab(module, runtime, actorId);
        if (!prefab.targetId || !*prefab.targetId) throw std::runtime_error("The actor has no editable prefab.");
        target = prefab.targetId;
    } else if (scope != "instance") {
        throw std::runtime_error("Choose an Inspector scope of instance or prefab.");
    }
    const auto inspector = module.function<EditorSceneInspectorFn>(kEditorSceneInspectorSymbol);
    const auto edit = editActorField(runtime, actorTools(module), inspector, target, fieldId,
        actorFieldValue(plan.at("expected")), actorFieldValue(plan.at("value")), options.write);
    const auto describeValue = [](const auto value) { return json(value); };
    return {{"object_id", actorId}, {"field_id", fieldId}, {"saved", options.write},
            {"before", std::visit(describeValue, edit.before)},
            {"after", edit.after ? std::visit(describeValue, *edit.after) : json(nullptr)}};
}

const WorkspaceAsset& findAsset(std::span<const WorkspaceAsset> assets, const std::string& id) {
    auto match = std::ranges::find(assets, id, &WorkspaceAsset::id);
    if (match == assets.end()) {
        match = std::ranges::find(assets, id, &WorkspaceAsset::path);
    }
    if (match == assets.end()) {
        throw std::runtime_error("No asset with ID or path " + id + ".");
    }
    return *match;
}

json describeLandscape(const EditorLandscapePlanState& state) {
    const auto& terrain = state.terrain;
    json result{{"available", terrain.available}, {"exists", terrain.exists}, {"revision", state.revision}};
    if (terrain.available) {
        result.update({{"columns", terrain.columns}, {"rows", terrain.rows},
                       {"origin", terrain.origin}, {"spacing", terrain.spacing}});
    }
    if (terrain.exists) {
        result.update({{"object_id", terrain.objectId}, {"minimum", terrain.minimum},
                       {"maximum", terrain.maximum}});
    }
    return result;
}

engine::scene::LandscapeTool landscapeTool(const std::string& name) {
    using Tool = engine::scene::LandscapeTool;
    constexpr std::array<std::pair<std::string_view, Tool>, 12> tools{{
        {"raise", Tool::Raise}, {"lower", Tool::Lower}, {"smooth", Tool::Smooth},
        {"flatten", Tool::Flatten}, {"sand", Tool::Sand}, {"gravel", Tool::Gravel},
        {"smooth-weights", Tool::SmoothWeights}, {"paint-base", Tool::PaintBase},
        {"paint-layer-1", Tool::PaintLayerOne}, {"paint-layer-2", Tool::PaintLayerTwo},
        {"erase-layer-1", Tool::EraseLayerOne}, {"erase-layer-2", Tool::EraseLayerTwo}
    }};
    for (const auto& [label, tool] : tools) {
        if (label == name) return tool;
    }
    constexpr std::array<std::pair<std::string_view, Tool>,3> targets{{
        {"paint-layer-",Tool::ProjectPaint},{"erase-layer-",Tool::ProjectErase},{"smooth-layer-",Tool::ProjectSmooth}
    }};
    for (const auto& [prefix, action] : targets) {
        if (!name.starts_with(prefix)) continue;
        unsigned index=0;
        const auto tail=std::string_view(name).substr(prefix.size());
        const auto result=std::from_chars(tail.data(),tail.data()+tail.size(),index);
        if(result.ec==std::errc{}&&result.ptr==tail.data()+tail.size()&&index>0&&index<engine::scene::kLandscapeTargetLimit)
            return engine::scene::landscapeTargetTool(action,index);
    }
    throw std::runtime_error("Unknown Landscape brush " + name + ".");
}

unsigned landscapeDimension(const json& value) {
    if (!value.is_number_integer() || value < 2 || value > engine::scene::LandscapeTerrain::maxSamples)
        throw std::runtime_error("Landscape sample dimensions must be integers from 2 to 129.");
    return value.get<unsigned>();
}

template <std::size_t Size>
std::array<float, Size> landscapePosition(const json& value) {
    if (!value.is_array() || value.size() != Size)
        throw std::runtime_error("Landscape coordinates must have the required number of axes.");
    return value.get<std::array<float, Size>>();
}

json runLandscapePlan(const Options& options, const ProjectDescriptor& descriptor,
    IEditorProjectRuntime& runtime, const EditorLandscapePlanTools& tools, bool supportsMaterial) {
    if (!std::filesystem::is_regular_file(options.landscapePlan) ||
        std::filesystem::file_size(options.landscapePlan) > 128 * 1024) {
        throw std::runtime_error("Provide a Landscape plan file of at most 128 KiB.");
    }
    std::ifstream stream(options.landscapePlan, std::ios::binary);
    const auto input = json::parse(stream);
    if (!input.is_object() || input.value("schema", "") != "phlosion-landscape-plan-v1" ||
        input.value("project_id", "") != descriptor.projectId || input.value("scene_id", "") != descriptor.startupSceneId ||
        input.size() != 5 + std::size_t(input.contains("create")) + std::size_t(input.contains("material_recipe"))) {
        throw std::runtime_error("Use phlosion-landscape-plan-v1 for the active project and scene.");
    }
    const auto revision = input.at("expected_revision").get<std::string>();
    const auto recipe = input.value("material_recipe", "");
    if (input.contains("material_recipe") && (!supportsMaterial || recipe.empty() || recipe.size()>96))
        throw std::runtime_error("Use a project Landscape material ID with a project that supports material plans.");
    std::optional<EditorLandscapeCreate> create;
    if (input.contains("create")) {
        const auto& grid = input.at("create");
        if (!grid.is_object() || grid.size() != 4)
            throw std::runtime_error("Create requires columns, rows, origin and spacing.");
        create.emplace();
        create->columns = static_cast<int>(landscapeDimension(grid.at("columns")));
        create->rows = static_cast<int>(landscapeDimension(grid.at("rows")));
        create->spacing = grid.at("spacing").get<float>();
        const auto origin = landscapePosition<3>(grid.at("origin"));
        std::ranges::copy(origin, create->origin);
    }
    const auto& strokeSpecs = input.at("strokes");
    if (!strokeSpecs.is_array() || strokeSpecs.size() > 128 || (!create && recipe.empty() && strokeSpecs.empty()))
        throw std::runtime_error("A Landscape plan must create terrain, assign a material or contain up to 128 strokes.");
    std::vector<std::vector<glm::vec2>> points;
    std::vector<EditorLandscapePlanStroke> strokes;
    points.reserve(strokeSpecs.size());
    std::size_t totalPoints = 0;
    for (const auto& stroke : strokeSpecs) {
        if (!stroke.is_object() || stroke.size() != 4)
            throw std::runtime_error("Each Landscape stroke requires tool, radius, strength and points.");
        const auto& coordinates = stroke.at("points");
        if (!coordinates.is_array() || coordinates.empty() || coordinates.size() > 512 - totalPoints)
            throw std::runtime_error("Each stroke needs world X/Z points, at most 512 per plan.");
        totalPoints += coordinates.size();
        auto& path = points.emplace_back();
        for (const auto& point : coordinates) {
            const auto [x, z] = landscapePosition<2>(point);
            path.emplace_back(x, z);
        }
        strokes.push_back({{landscapeTool(stroke.at("tool").get<std::string>()),
                            stroke.at("radius").get<float>(), stroke.at("strength").get<float>()}, path});
    }
    const auto before = describeLandscape(tools.describe(&runtime));
    EditorLandscapePlanState proposed;
    const EditorLandscapePlan plan{revision.c_str(), create ? &*create : nullptr, strokes,
        recipe.empty() ? nullptr : recipe.c_str()};
    std::string error;
    if (!tools.apply(&runtime, plan, options.write, proposed, &error))
        throw std::runtime_error(error.empty() ? "The project rejected the Landscape plan." : error);
    return {{"write", options.write}, {"strokes", strokes.size()}, {"before", before},
            {"after", describeLandscape(proposed)}};
}

int editScene(const Options& options) {
    const auto path = std::filesystem::absolute(options.project);
    ProjectDescriptor descriptor;
    AssetBrowserSources sources;
    std::string error;
    if (!loadProjectDescriptor(path, descriptor, &error, &sources)) {
        throw std::runtime_error(error);
    }
    if (options.validateCookedAssets) {
        const auto validation = validateCookedAssets(path.parent_path(), descriptor, sources);
        auto issues = json::array();
        for (const auto& issue : validation.issues) {
            issues.push_back({{"asset_id", issue.assetId}, {"path", issue.path}, {"dependency", issue.dependency},
                              {"diagnostic", issue.diagnostic}});
        }
        const json report{{"schema", "phlosion-cooked-asset-validation-v1"}, {"project_id", descriptor.projectId},
                          {"checked_assets", validation.assetCount},
                          {"external_archive_dependencies", validation.externalArchiveDependencies},
                          {"issues", std::move(issues)}};
        std::cout << "[PhlosionSceneEdit] " << report.dump() << '\n';
        return validation.issues.empty() ? 0 : 2;
    }
    if (!options.cookedAssets.empty()) {
        const auto assets = discoverCookedAssets(path.parent_path(), descriptor, sources);
        auto inspected = json::array();
        for (const auto& id : options.cookedAssets) {
            inspected.push_back(inspectWorkspaceAsset(path.parent_path(), findAsset(assets, id)));
        }
        const json report{{"schema", "phlosion-cooked-asset-report-v1"}, {"project_id", descriptor.projectId},
                          {"assets", std::move(inspected)}};
        std::cout << "[PhlosionSceneEdit] " << report.dump() << '\n';
        return 0;
    }
    if (!options.scene.empty()) {
        descriptor.startupSceneId = options.scene;
    }
    std::optional<EditorSceneTransformScript> script;
    if (!options.script.empty()) {
        script = EditorSceneTransformScript::read(options.script, 10'000);
        script->checkWriteAccess(options.write);
        script->checkContext(descriptor.projectId, descriptor.startupSceneId);
    }
    std::optional<GuardedSceneTransformPlan> plan;
    if (!options.plan.empty()) {
        plan = GuardedSceneTransformPlan::read(options.plan);
    }
    std::optional<GuardedAssetPlacementPlan> placement;
    if (!options.placementPlan.empty()) {
        placement = GuardedAssetPlacementPlan::read(options.placementPlan);
    }
    if (!descriptor.editorPackages.empty()) {
        throw std::runtime_error("This scene tool cannot open projects that require desktop editor packages.");
    }

    std::filesystem::path scenePath;
    std::filesystem::path modulePath;
    if (!resolveStartupScenePath(path, descriptor, scenePath, &error) ||
        !resolveEditorPluginPath(path, descriptor, PHLOSION_EDITOR_BUILD_CONFIGURATION, modulePath, &error)) {
        throw std::runtime_error(error);
    }
    const auto projectFile = path.generic_string();
    const auto projectRoot = path.parent_path().generic_string();
    const auto sceneFile = scenePath.generic_string();
    DynamicLibrary module;
    auto runtime = createEditorProjectRuntime(module, modulePath, PHLOSION_EDITOR_BUILD_CONFIGURATION);
    const EditorProjectOpenContext context{&descriptor, projectFile.c_str(), projectRoot.c_str(), sceneFile.c_str()};
    if (!runtime->open(context, &error)) {
        throw std::runtime_error(error.empty() ? "The editor plugin could not open the scene." : error);
    }

    json paletteReport;
    if (!options.importPalette.empty() || !options.exportPalette.empty()) {
        const auto provider=module.function<EditorLandscapePaintToolsFn>(kEditorLandscapePaletteToolsSymbol);
        const auto* tools=provider?provider():nullptr;
        if (!tools || !tools->apply) throw std::runtime_error("This project does not expose Landscape palette transfers.");
        const bool importing=!options.importPalette.empty();
        const auto palettePath=(importing?options.importPalette:options.exportPalette).generic_u8string();
        const std::string text(palettePath.begin(),palettePath.end());
        const EditorLandscapePaintEdit request{.operation=importing?EditorLandscapePaintOperation::ImportPalette:
            EditorLandscapePaintOperation::ExportPalette,.name=text.c_str()};
        if (!tools->apply(runtime.get(),request,&error))
            throw std::runtime_error(error.empty()?"Landscape palette transfer failed.":error);
        paletteReport={{"operation",importing?"import":"export"},{"file",text}};
    }
    json landscapeReport;
    json landscapePlanReport;
    if (options.landscape || !options.landscapePlan.empty()) {
        const auto modern = module.function<EditorLandscapePlanToolsFn>(kEditorLandscapePlanRecipeToolsSymbol);
        const auto provider = modern ? modern : module.function<EditorLandscapePlanToolsFn>(kEditorLandscapePlanToolsSymbol);
        const auto* tools = provider ? provider() : nullptr;
        if (!tools || !tools->describe || !tools->apply)
            throw std::runtime_error("This project does not expose headless Landscape tools.");
        if (!options.landscapePlan.empty())
            landscapePlanReport = runLandscapePlan(options, descriptor, *runtime, *tools, modern!=nullptr);
        if (options.landscape)
            landscapeReport = describeLandscape(tools->describe(runtime.get()));
    }

    json actorFieldReport;
    if (!options.actorFieldPlan.empty()) actorFieldReport = applyActorFieldPlan(options, descriptor, *runtime, module);

    json assetReport;
    json catalog;
    json placementReport;
    if (options.assets || !options.asset.empty() || placement) {
        auto assets = discoverCookedAssets(path.parent_path(), descriptor, sources);
        appendProjectAssets(*runtime, assets);
        updateWorkspaceAssetContext(*runtime, module.function<DescribeEditorAssetBrowserFn>(kDescribeEditorAssetBrowserSymbol), assets);
        if (placement) {
            const auto& asset=placement->resolve(descriptor.projectId,descriptor.startupSceneId,assets,*runtime);
            placementReport=describeWorkspaceAsset(asset);
            if (options.write) {
                if(!placement->hasLayoutRevision())
                    throw std::runtime_error("A saved placement requires an expected layout revision.");
                std::string created;
                if(!runtime->instantiateAsset(asset.id.c_str(),&created,&error))
                    throw std::runtime_error(error.empty()?"The project declined to place this asset.":error);
                placementReport["created_object_id"]=created;
            }
        }
        if (!options.asset.empty()) {
            assetReport = inspectWorkspaceAsset(path.parent_path(), findAsset(assets, options.asset));
        }
        if (options.assets) {
            catalog = json::array();
            for (const auto index : filterAssetBrowser(assets, options.assetCategory, options.assetQuery, 0,
                                                        options.assetFilters)) {
                catalog.push_back(describeWorkspaceAsset(assets[index]));
            }
        }
    }
    EditorSceneTransforms commands(*runtime,
        module.function<ApplyEditorSceneTransformsFn>(kApplyEditorSceneTransformsSymbol),
        module.function<PreviewEditorSceneTransformsFn>(kPreviewEditorSceneTransformsSymbol),
        module.function<MeasureEditorSceneMeshFn>(kMeasureEditorSceneMeshSymbol));
    if (script) {
        script->run(commands);
        commands.cancel();
    }
    json proposal, affected;
    if (plan) {
        const auto edits = plan->resolve(descriptor.projectId, descriptor.startupSceneId, commands);
        const auto describe = [](const std::vector<SceneTransformEdit>& changes) {
            auto result = json::array();
            for (const auto& edit : changes) {
                auto after = edit.before;
                after.transform = edit.after;
                result.push_back({{"before", describeSceneTransform(edit.before)}, {"after", describeSceneTransform(after)}});
            }
            return result;
        };
        bool valid;
        if (commands.supportsBatchPreview()) {
            std::vector<SceneTransformEdit> dependents;
            valid = plan->preview(edits, commands, dependents, error);
            commands.cancel();
            affected = describe(dependents);
        } else {
            valid = commands.validateBatch(edits, error);
        }
        if (!valid || (options.write && !commands.applyBatch(edits, error))) {
            throw std::runtime_error(error.empty() ? "The project rejected the scene transform plan." : error);
        }
        proposal = describe(edits);
    }
    json report{{"schema", "phlosion-scene-edit-report-v1"}, {"project_id", descriptor.projectId},
        {"scene_id", descriptor.startupSceneId}, {"layout_objects", layoutObjects(*runtime)},
        {"scene_transform_inspections", script ? script->describeInspections() : json::array()}};
    if (!options.measureMeshes.empty()) {
        auto remaining = options.measureMeshes;
        for (auto& object : report["layout_objects"]) {
            const auto& id = object.at("id").get_ref<const std::string&>();
            if (!remaining.erase(id)) continue;
            const auto box = commands.measureMesh(id);
            if (!box) throw std::runtime_error("Mesh measurements are unavailable for " + id + ".");
            object["mesh_bounds"] = {{"minimum", box->minimum}, {"maximum", box->maximum}};
        }
        if (!remaining.empty()) throw std::runtime_error("Unknown scene object " + *remaining.begin() + ".");
    }
    if (!paletteReport.is_null()) report["landscape_palette"] = std::move(paletteReport);
    if (!landscapeReport.is_null()) report["landscape"] = std::move(landscapeReport);
    if (!landscapePlanReport.is_null()) report["landscape_plan"] = std::move(landscapePlanReport);
    if (options.assets) {
        report["assets"] = std::move(catalog);
        report["layout_revision"] = scenePlacementLayoutRevision(*runtime);
        if (const auto provider = module.function<EditorPlaceActorCatalogFn>(kEditorPlaceActorCatalogSymbol)) {
            const auto actors = provider(runtime.get());
            auto entries = json::array();
            for (std::size_t i = 0; actors.data && i < actors.size; ++i) {
                const auto& item = actors.data[i];
                if (item.id && item.name && item.category) {
                    entries.push_back({{"id", item.id}, {"display_name", item.name}, {"category", item.category}});
                }
            }
            report["place_actor_templates"] = std::move(entries);
        }
    }
    if (!assetReport.is_null()) {
        report["asset"] = std::move(assetReport);
    }
    if (plan) {
        if (!affected.is_null()) report["scene_transform_dependents"] = std::move(affected);
        report["scene_transform_plan"] = std::move(proposal);
    }
    if (options.gamePreviews) {
        report["game_previews"] = gamePreviews(*runtime, descriptor.startupSceneId);
    }
    if (options.projectCommands) {
        report["project_commands"] = describeProjectCommands(*runtime);
    }
    if (!actorFieldReport.is_null()) report["actor_field_edit"] = std::move(actorFieldReport);
    if (!options.actorDetails.empty()) {
        report["actor_details"] = describeActorDetails(*runtime, module, options.actorDetails, report.at("layout_objects"));
    }
    if (placement) {
        report["scene_asset_placement"] = std::move(placementReport);
    }
    std::cout << "[PhlosionSceneEdit] " << report.dump() << '\n';
    return 0;
}

} // namespace

int main(int argc, char** argv) {
    if (argc == 2 && std::string_view(argv[1]) == "--help") {
        std::cout << kUsage << '\n';
        return 0;
    }
    try {
        return editScene(parseOptions(argc, argv));
    } catch (const std::exception& error) {
        std::cerr << "[PhlosionSceneEdit] " << error.what() << '\n';
        return 1;
    }
}
