#include "engine/editor/EditorAssetBrowser.h"
#include "engine/editor/EditorAssetPlacement.h"
#include "engine/editor/EditorDynamicLibrary.h"
#include "engine/editor/EditorProjectPlugin.h"
#include "engine/editor/EditorProjectPluginContract.h"
#include "engine/editor/EditorSceneTransformScript.h"
#include "engine/editor/EditorSceneTransforms.h"
#include "engine/scene/ActorComponents.h"

#include <nlohmann/json.hpp>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <limits>
#include <memory>
#include <stdexcept>

namespace {

using namespace engine::editor;

void check(bool passed, const char* message) {
    if (!passed) {
        throw std::runtime_error(message);
    }
}

void testStaticMeshOrientation() {
    using namespace engine::scene;
    ActorComponents components;
    auto& mesh = components.mesh.emplace();
    mesh.asset = "primitive/cube";
    mesh.yaw = 90;
    const auto original = encodeActorComponents(components);
    check(!original["properties"].contains("mesh-pitch") && !original["properties"].contains("mesh-roll")
              && decodeActorComponents(original) == components, "yaw-only mesh properties changed");
    mesh.pitch = 90;
    mesh.roll = 90;
    const auto saved = encodeActorComponents(components);
    check(decodeActorComponents(saved) == components, "static mesh lost pitch or roll");
    const auto rotation = staticMeshRotation(mesh);
    const glm::vec3 x(1, 0, 0), y(0, 1, 0), z(0, 0, 1);
    check(glm::distance(rotation * x, x) < 1.e-5f && glm::distance(rotation * y, z) < 1.e-5f
              && glm::distance(staticMeshRotation(mesh, -90) * x, z) < 1.e-5f,
          "static mesh rotation axes or hinge order changed");
    for (const auto* key : {"mesh-pitch", "mesh-roll"}) {
        auto invalid = saved;
        invalid["properties"][key] = 361;
        bool rejected = false;
        try { decodeActorComponents(invalid); } catch (const std::runtime_error&) { rejected = true; }
        check(rejected, "out-of-range static mesh tilt was accepted");
    }
}

class Layout final : public IEditorProjectRuntime {
public:
    bool open(const EditorProjectOpenContext&, std::string*) override { return true; }
    void prewarm(IRenderBackend&, const EditorProjectCameraContext&) override {}
    void update(float) override {}
    void render(const EditorProjectRenderContext&) override {}
    EditorProjectStats stats() const override { return {}; }
    const char* status() const noexcept override { return "fixture"; }

    std::size_t layoutObjectCount() const noexcept override { return 2; }
    EditorProjectLayoutObject layoutObject(std::size_t index) const noexcept override {
        ++layoutCalls;
        return {.stableId = index == 0 || duplicateIds ? "moving" : "locked",
                .capabilities = index == 0 ? movingCapabilities : 0u, .translation = position};
    }
    bool previewLayoutObjectOverride(const EditorProjectLayoutEdit& edit, std::string*) override {
        check(std::string_view(edit.stableId) == "moving", "preview edited the wrong object");
        position = edit.translation;
        ++previewCalls;
        return true;
    }
    bool commitLayoutObjectOverride(const char*, std::string* error) override {
        *error = "Save failed";
        return false;
    }
    void cancelLayoutObjectOverride(const char*) override { position = {}; }

    std::array<float, 3> position{};
    std::uint32_t movingCapabilities = EditorProjectLayoutTranslate;
    int previewCalls = 0;
    mutable std::size_t layoutCalls = 0;
    bool duplicateIds = false;
};

void testValidation() {
    Layout runtime;
    EditorSceneTransforms commands(runtime);
    check(!commands.inspect("missing"), "missing object was inspected");
    auto moving = commands.inspect("moving").value();
    const auto locked = commands.inspect("locked").value();
    const std::array<std::string_view, 5> ids{"locked", "moving", "missing", "", "locked"};
    runtime.layoutCalls = 0;
    const auto batch = commands.inspectBatch(ids);
    check(runtime.layoutCalls == runtime.layoutObjectCount() && batch.size() == ids.size() &&
          batch[0] == locked && batch[1] == moving && !batch[2] && !batch[3] && batch[4] == locked,
          "batch inspection did not preserve request order and misses in one scene scan");
    SceneTransform proposal{.translation = {1.0f, 2.0f, 3.0f}};
    std::string error;
    check(!commands.validate(locked, proposal, error) && !error.empty(), "accepted read-only translation");

    auto invalid = proposal;
    invalid.translation[0] = std::numeric_limits<float>::infinity();
    check(!commands.validate(moving, invalid, error) && !error.empty(), "accepted nonfinite translation");
    invalid = proposal;
    invalid.suppressed = true;
    check(!commands.validate(moving, invalid, error) && !error.empty(), "accepted read-only visibility");
    check(runtime.previewCalls == 0 && commands.validate(moving, proposal, error) && error.empty(),
          "validation had side effects or rejected permitted translation");

    check(commands.preview(moving, proposal, error) == SceneTransformPreview::Updated && commands.hasPreview(),
          "preview did not start");
    check(commands.preview(moving, proposal, error) == SceneTransformPreview::Unchanged && runtime.previewCalls == 1,
          "identical drag updates reached the project twice");
    check(commands.preview(locked, proposal, error) == SceneTransformPreview::Rejected && commands.hasPreview(),
          "second object interrupted the current preview");
    check(commands.preview(moving, moving.transform, error) == SceneTransformPreview::Updated && !commands.hasPreview() &&
          runtime.position == moving.transform.translation, "returning to the start did not cancel the preview");

    check(commands.preview(moving, proposal, error) == SceneTransformPreview::Updated, "preview did not restart");
    check(!commands.commit(error) && error == "Save failed" && !commands.hasPreview() &&
          runtime.position == moving.transform.translation, "failed save left a preview active");

    runtime.position[0] = 5.0f;
    check(!commands.apply(moving, proposal, error) && !error.empty(), "stale snapshot was applied");
    moving = commands.inspect("moving").value();
    commands.sceneOpened();
    check(!commands.validate(moving, proposal, error), "snapshot remained valid after a scene opened");
    runtime.movingCapabilities |= EditorProjectLayoutLockTranslationY;
    moving = commands.inspect("moving").value();
    const std::array rejected{SceneTransformEdit{moving, proposal}};
    check(!commands.applyBatch(rejected, error) && error.find("read-only") != std::string::npos &&
          runtime.position == moving.transform.translation,
          "a batch moved a locked translation axis");
    proposal.translation[1] = moving.transform.translation[1];
    check(commands.validate(moving, proposal, error), "locking Y also rejected the editable translation axes");
    runtime.duplicateIds = true;
    check(!commands.inspect("moving"), "ambiguous stable ID was inspected");
    const auto ambiguous = commands.inspectBatch(ids);
    check(!ambiguous[0] && !ambiguous[1], "batch inspection returned an ambiguous stable ID");
    check(!commands.applyBatch(rejected, error) && error.find("unavailable") != std::string::npos,
          "a batch validated against an ambiguous stable ID");
}

void testMeasuredPlanFields() {
    using nlohmann::json;
    const auto document = json::parse(R"({
        "project_id":"test", "scene_id":"floor",
        "arrangement":{"coordinate_system":"metres","axis":"z","mode":"fixed_gap","gap":0},
        "edits":[
            {"object_id":"a","expected_bounds":{"minimum":[0,0,0],"maximum":[1,1,1]},
             "expected":{"translation":[0,0,0],"rotation_degrees":[0,0,0],"scale":[1,1,1],"suppressed":false}},
            {"object_id":"b","expected_bounds":{"minimum":[0,0,2],"maximum":[1,2,4]},
             "expected":{"translation":[0,0,3],"rotation_degrees":[0,0,0],"scale":[1,1,1],"suppressed":false}}
        ]
    })");
    GuardedSceneTransformPlan::parse(document);
    const auto reject = [&](auto change) {
        auto copy = document;
        change(copy["arrangement"], copy["edits"][1]);
        try {
            GuardedSceneTransformPlan::parse(copy);
        } catch (const std::runtime_error&) {
            return;
        }
        throw std::runtime_error("Accepted an invalid measured arrangement.");
    };
    reject([](json& mode, json&) { mode.erase("gap"); });
    reject([](json& mode, json&) { mode["gap"] = -1; });
    reject([](json& mode, json&) { mode["gap"] = true; });
    reject([](json& mode, json&) { mode["gap"] = std::numeric_limits<double>::infinity(); });
    reject([](json& mode, json&) { mode["mode"] = "equal_gaps"; });
    reject([](json& mode, json&) { mode["unexpected"] = 0; });
    reject([](json&, json& item) { item.erase("expected_bounds"); });
    reject([](json&, json& item) { item["expected_bounds"]["minimum"] = {0, 1}; });
    reject([](json&, json& item) { item["expected_bounds"]["maximum"] = {1, 2, 1.e100}; });
    reject([](json&, json& item) { item["update"] = {{"suppressed", true}}; });
}

void testPositionArrangement() {
    const auto entry = [](std::string id, float coordinate) {
        const SceneTransform original{.translation = {coordinate, 3.0f, -2.0f},
            .rotationDegrees = {10.0f, 12.0f, 15.0f}, .scale = {2.0f, 1.0f, 1.0f}, .suppressed = true};
        return SceneTransformEdit{{std::move(id), original, EditorProjectLayoutTranslate, 1, "fixture metres"}, original};
    };
    {
        using Mode = ScenePositionArrangement;
        std::array row{entry("narrow", 5.f), entry("last", 12.f), entry("first", 1.f)};
        const auto range = [](float low, float high) {
            return SceneMeshBounds{{low, 0, -2}, {high, 1, 4}};
        };
        std::array boxes{range(4, 5), range(10, 13), range(0, 3)};
        std::string detail;
        const auto arrange = [&](Mode mode, double gap = 0) {
            return arrangeScenePositions(row, 0, mode, detail, boxes, gap);
        };
        const auto expect = [&](float narrow, float last, float first) {
            std::size_t i = 0;
            for (float coordinate : {narrow, last, first}) {
                auto original = row[i].before.transform;
                original.translation[0] = coordinate;
                check(row[i++].after == original, "edge arrangement lost the pivot or changed another field");
            }
        };
        check(arrange(Mode::AlignLowEdge), "low edge alignment failed");
        expect(1, 2, 1);
        check(arrange(Mode::AlignHighEdge), "high edge alignment failed");
        expect(13, 12, 11);
        check(arrange(Mode::AlignBoundsCenter), "mesh center alignment failed");
        expect(7, 7, 6);
        check(arrange(Mode::EqualGaps), "even gaps failed");
        expect(7, 12, 1);
        check(arrange(Mode::FixedGap, .25), "fixed gaps failed");
        expect(4.25f, 6.5f, 1);
        check(sceneRepeatDistance(boxes, 0, .125) == 13.125f &&
              sceneRepeatDistance(boxes, 2, 0) == 6.f, "repeat ignored part of the selection");
        check(!arrange(Mode::FixedGap, -1) && !arrange(Mode::FixedGap, std::numeric_limits<double>::infinity()) &&
              !arrange(Mode::FixedGap, std::numeric_limits<double>::max()) && !sceneRepeatDistance(boxes, 3, 0),
              "invalid gap or axis was accepted");
        boxes[0] = range(2, 12);
        check(!arrange(Mode::EqualGaps) && !detail.empty(), "insufficient space silently overlapped meshes");
        boxes[1] = range(2, -2);
        check(!arrange(Mode::AlignLowEdge) && !sceneRepeatDistance(boxes, 1, 0), "inverted bounds were accepted");
        boxes[1] = range(0, std::numeric_limits<float>::quiet_NaN());
        check(!arrange(Mode::FixedGap), "nonfinite bounds were accepted");
        check(!arrangeScenePositions(row, 0, Mode::FixedGap, detail), "missing measurements were accepted");
        expect(4.25f, 6.5f, 1);
    }
    std::array edits{entry("second", -4.0f), entry("last", 8.0f), entry("first", -4.0f), entry("third", 0.0f)};
    std::string error;
    check(arrangeScenePositions(edits, 0, ScenePositionArrangement::Distribute, error) && error.empty(),
          "could not distribute editable object origins");
    const std::array expected{0.0f, 8.0f, -4.0f, 4.0f};
    for (std::size_t index = 0; index < edits.size(); ++index) {
        auto transform = edits[index].before.transform;
        transform.translation[0] = expected[index];
        check(edits[index].after == transform, "distribution changed an endpoint, tie order or another transform field");
    }
    for (const auto& [arrangement, value] : std::array{
            std::pair{ScenePositionArrangement::AlignMinimum, -4.0f},
            std::pair{ScenePositionArrangement::AlignCenter, 2.0f},
            std::pair{ScenePositionArrangement::AlignMaximum, 8.0f}}) {
        check(arrangeScenePositions(edits, 0, arrangement, error), "could not align editable object origins");
        for (const auto& edit : edits) {
            check(edit.after.translation[0] == value, "alignment reused a previously proposed position");
        }
    }
    const auto proposed = edits[0].after;
    edits[3].before.coordinateSystem = "other metres";
    check(!arrangeScenePositions(edits, 0, ScenePositionArrangement::AlignMinimum, error) &&
          edits[0].after == proposed, "arrangement mixed coordinate systems");
    edits[3].before.coordinateSystem = edits[0].before.coordinateSystem;
    edits[3].before.usesGridTranslation = true;
    check(!arrangeScenePositions(edits, 0, ScenePositionArrangement::AlignMinimum, error) &&
          edits[0].after == proposed, "arrangement allowed grid translation");
    edits[3].before.usesGridTranslation = false;
    edits[3].before.capabilities |= EditorProjectLayoutLockTranslationX;
    check(!arrangeScenePositions(edits, 0, ScenePositionArrangement::AlignMinimum, error) &&
          !error.empty() && edits[0].after == proposed, "arrangement changed a proposal with a locked axis");
    check(!arrangeScenePositions(std::span(edits).first(2), 0, ScenePositionArrangement::Distribute, error) &&
          edits[0].after == proposed, "arrangement distributed fewer than three objects");
}

void testFixture(const std::filesystem::path& module, const std::filesystem::path& testRoot) {
    DynamicLibrary library;
    std::string error;
    if (!library.open(std::filesystem::absolute(module), error)) {
        throw std::runtime_error(error);
    }
    const auto getContract = library.function<EditorProjectPluginContractFn>(kEditorProjectPluginContractSymbol);
    check(getContract != nullptr, "fixture is missing the editor project contract");
    const auto* contract = getContract();
    if (!validateEditorProjectPluginContract(contract, PHLOSION_EDITOR_BUILD_CONFIGURATION, error)) {
        throw std::runtime_error(error);
    }
    std::unique_ptr<IEditorProjectRuntime, DestroyEditorProjectRuntimeFn> runtime(contract->createRuntime(), contract->destroyRuntime);
    check(runtime != nullptr, "fixture could not create its editor runtime");

    const auto run = std::chrono::steady_clock::now().time_since_epoch().count();
    const auto folder = testRoot / ("scene edit " + std::to_string(run));
    std::filesystem::create_directories(folder);
    const auto path = folder / "fixture.scene.json";
    const auto scenePath = path.generic_string();
    const EditorProjectSceneContext scene{.sceneId = "fixture/scene", .environmentAssetId = "fixture/environment",
                                          .authoredScenePath = scenePath.c_str()};
    if (!runtime->openScene(scene, &error)) {
        throw std::runtime_error(error);
    }

    const auto applyBatch = library.function<ApplyEditorSceneTransformsFn>(kApplyEditorSceneTransformsSymbol);
    const auto previewBatch = library.function<PreviewEditorSceneTransformsFn>(kPreviewEditorSceneTransformsSymbol);
    check(applyBatch && previewBatch, "fixture is missing atomic scene transform batches");
    EditorSceneTransforms commands(*runtime, applyBatch, previewBatch);
    const auto marker = commands.inspect("marker").value();
    SceneTransform adjusted{.translation = {0.8f, 0.2f, -0.6f}, .rotationDegrees = {12.0f, 45.0f, 0.0f},
                            .scale = {1.1f, 1.2f, 0.9f}};
    auto invalid = adjusted;
    invalid.scale[1] = -1.0f;
    check(commands.preview(marker, invalid, error) == SceneTransformPreview::Rejected && !commands.hasPreview(),
          "fixture's positive scale validation was bypassed");
    check(commands.preview(marker, adjusted, error) == SceneTransformPreview::Updated &&
          commands.inspect("marker")->transform == adjusted && !std::filesystem::exists(path) && !runtime->canUndoSceneEdit(),
          "fixture preview did not stay in memory");
    check(commands.commit(error) && runtime->canUndoSceneEdit() && std::filesystem::is_regular_file(path),
          "fixture preview was not saved as an undoable edit");
    check(commands.undo(error) && commands.inspect("marker")->transform == marker.transform && !runtime->canUndoSceneEdit(),
          "fixture transform did not undo in one operation");
    check(commands.redo(error) && commands.inspect("marker")->transform == adjusted, "fixture transform did not redo");

    const auto saved = commands.inspect("marker").value();
    adjusted.suppressed = true;
    check(commands.apply(saved, adjusted, error) && commands.inspect("marker")->transform == adjusted,
          "fixture one-shot visibility edit failed");

    std::unique_ptr<IEditorProjectRuntime, DestroyEditorProjectRuntimeFn> other(contract->createRuntime(), contract->destroyRuntime);
    check(other && other->openScene(scene, &error), "second editor could not open the saved scene");
    EditorSceneTransforms otherCommands(*other);
    auto externalEdit = adjusted;
    externalEdit.translation[2] = 0.5f;
    const auto otherMarker = otherCommands.inspect("marker").value();
    check(otherCommands.apply(otherMarker, externalEdit, error), "second editor could not save a new placement");

    auto staleEdit = adjusted;
    staleEdit.suppressed = false;
    const auto staleMarker = commands.inspect("marker").value();
    check(commands.preview(staleMarker, staleEdit, error) == SceneTransformPreview::Updated,
          "stale editor could not stage an in-memory edit");
    check(!commands.commit(error) && error.find("changed on disk") != std::string::npos &&
          commands.inspect("marker")->transform == adjusted && !commands.hasPreview(),
          "a stale commit overwrote the second editor's placement or retained its preview");
    check(!commands.undo(error) && runtime->canUndoSceneEdit() && commands.inspect("marker")->transform == adjusted,
          "a stale undo changed the live scene or consumed its history");

    check(runtime->openScene(scene, &error), "fixture could not reopen the saved scene");
    commands.sceneOpened();
    check(commands.inspect("marker")->transform == externalEdit && !runtime->canUndoSceneEdit(),
          "reopened scene did not contain the second editor's saved transform and visibility");

    std::string copiedId;
    check(runtime->duplicateLayoutObject("marker", &copiedId, &error), "fixture could not create a second editable marker");
    const auto original = commands.inspect("marker").value();
    const auto copied = commands.inspect(copiedId).value();
    std::array group{SceneTransformEdit{original, original.transform}, SceneTransformEdit{copied, copied.transform}};
    group[0].after.translation[0] += 0.5f;
    group[1].after.translation[0] += 0.5f;
    const auto sceneBytes = [&] {
        std::ifstream stream(path, std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(stream), {});
    };
    const auto beforeGroup = sceneBytes();
    auto badGroup = group;
    badGroup[1].after.scale[0] = -1.f;
    check(!commands.previewBatch(badGroup, error) && error.find("positive scale") != std::string::npos &&
          !commands.hasPreview() && sceneBytes() == beforeGroup &&
          commands.inspect("marker") == original && commands.inspect(copiedId) == copied,
          "a rejected preview changed its first marker or the saved file");
    check(!commands.applyBatch(badGroup, error) && error.find("positive scale") != std::string::npos &&
          sceneBytes() == beforeGroup && commands.inspect("marker") == original && commands.inspect(copiedId) == copied,
          "a rejected group changed its first marker or saved file");
    badGroup[1] = badGroup[0];
    check(!commands.applyBatch(badGroup, error) && error.find("repeats the object") != std::string::npos &&
          sceneBytes() == beforeGroup, "batch accepted a repeated stable ID");
    EditorSceneTransforms olderProject(*runtime);
    auto olderGroup = group;
    olderGroup[0].before = olderProject.inspect("marker").value();
    olderGroup[1].before = olderProject.inspect(copiedId).value();
    check(!olderProject.applyBatch(olderGroup, error) && error.find("does not support") != std::string::npos &&
          sceneBytes() == beforeGroup, "batch fell back to separate saves in a project without the extension");
    check(!olderProject.previewBatch(olderGroup, error) && error.find("does not support") != std::string::npos &&
          !olderProject.hasPreview(), "a project without the extension accepted a batch preview");
    check(commands.previewBatch(group, error) && commands.hasPreview() && sceneBytes() == beforeGroup &&
          commands.inspect("marker")->transform == group[0].after && commands.inspect(copiedId)->transform == group[1].after,
          "fixture did not stage both transforms without saving");
    check(!commands.commit(error) && !commands.applyBatch(group, error) && sceneBytes() == beforeGroup,
          "an active batch preview accepted a save");
    commands.cancel();
    check(!commands.hasPreview() && sceneBytes() == beforeGroup &&
          commands.inspect("marker") == original && commands.inspect(copiedId) == copied && !runtime->canRedoSceneEdit(),
          "discarding a batch preview changed the scene or history");
    const auto settle = [](const IEditorProjectRuntime* current, const char* const* ids, std::size_t count,
                           std::array<float, 3>* positions, std::string*) {
        if (!current || count != 2 || std::string_view(ids[0]) != "marker" || !positions) return false;
        positions[0] = {0.25f, 0.f, -0.3f};
        positions[1] = {-0.3f, 0.f, 0.1f};
        return true;
    };
    auto targets = group;
    for (auto& edit : targets) edit.after = edit.before.transform;
    const auto partial = [](const IEditorProjectRuntime*, const char* const*, std::size_t,
                            std::array<float, 3>* positions, std::string*) {
        positions[0] = {};
        return true;
    };
    check(!commands.snapToSurface(targets, nullptr, error) && !commands.snapToSurface(targets, partial, error) &&
          sceneBytes() == beforeGroup, "an unavailable or incomplete surface query changed the scene");
    const auto snap = commands.proposeSurfaceSnap(targets, settle, error);
    check(snap && snap->size() == 2 && snap->at(0).before == targets[0].before &&
          snap->at(1).after.translation == std::array{-0.3f, 0.f, 0.1f} &&
          !commands.proposeSurfaceSnap(targets, partial, error) && !commands.hasPreview() &&
          commands.inspect("marker") == original && sceneBytes() == beforeGroup,
          "dry-run snap changed the project or returned an incomplete proposal");
    check(commands.previewBatch(*snap, error) && commands.inspect(copiedId)->transform == snap->at(1).after &&
          !commands.proposeSurfaceSnap(targets, settle, error), "proposal was not isolated from the active preview");
    commands.cancel();
    check(commands.proposeSurfaceSnap(targets, settle, error) == snap && sceneBytes() == beforeGroup,
          "cancelling preview lost the original proposal");
    check(commands.snapToSurface(targets, settle, error) == 2 &&
          commands.inspect("marker")->transform.translation == std::array{0.25f, 0.f, -0.3f} &&
          !commands.snapToSurface(targets, settle, error), "snap accepted stale input or failed to settle a group");
    check(commands.undo(error) && sceneBytes() == beforeGroup, "surface snap did not undo as one operation");
    check(commands.applyBatch(group, error) && sceneBytes() != beforeGroup &&
          commands.inspect("marker")->transform == group[0].after && commands.inspect(copiedId)->transform == group[1].after,
          "fixture did not save the complete batch");
    check(commands.undo(error) && sceneBytes() == beforeGroup &&
          commands.inspect("marker") == original && commands.inspect(copiedId) == copied,
          "one undo did not restore both transforms");
    check(commands.redo(error) && commands.inspect("marker")->transform == group[0].after &&
          commands.inspect(copiedId)->transform == group[1].after, "one redo did not restore the complete batch");

    check(other->openScene(scene, &error), "second editor could not open the saved group");
    otherCommands.sceneOpened();
    const auto otherOriginal = otherCommands.inspect("marker").value();
    auto otherChange = otherOriginal.transform;
    otherChange.translation[1] += 1.0f;
    check(otherCommands.apply(otherOriginal, otherChange, error), "second editor could not change the saved group");
    const auto externalBytes = sceneBytes();
    const std::array staleGroup{
        SceneTransformEdit{commands.inspect("marker").value(), original.transform},
        SceneTransformEdit{commands.inspect(copiedId).value(), copied.transform}};
    check(!commands.applyBatch(staleGroup, error) && error.find("changed on disk") != std::string::npos &&
          sceneBytes() == externalBytes && commands.inspect("marker")->transform == group[0].after &&
          commands.inspect(copiedId)->transform == group[1].after, "stale batch replaced or partially changed the scene");

    const auto placementScene = (folder / "placement.scene.json").generic_string();
    auto placementContext = scene;
    placementContext.authoredScenePath = placementScene.c_str();
    check(other->openScene(placementContext, &error), "fixture could not open the placement scene");
    otherCommands.sceneOpened();
    std::vector<WorkspaceAsset> assets;
    appendProjectAssets(*other, assets);
    const auto asset = std::ranges::find(assets, true, &WorkspaceAsset::sceneInstantiable);
    check(asset != assets.end(), "fixture has no placeable asset");
    auto objects = nlohmann::json::array();
    for (std::size_t index = 0; index < other->layoutObjectCount(); ++index) {
        objects.push_back(other->layoutObject(index).stableId);
    }
    const auto planPath = folder / "placement plan.json";
    {
        const nlohmann::json payload{{"schema", "phlosion-asset-placement-plan-v1"},
            {"project_id", "phlosion-public-asset-fixture"}, {"scene_id", scene.sceneId},
            {"asset_id", asset->id}, {"asset_path", asset->path}, {"asset_type", asset->typeName},
            {"expected_object_ids", objects}};
        std::ofstream(planPath, std::ios::binary) << payload.dump();
    }
    const auto placement = GuardedAssetPlacementPlan::read(planPath);
    const auto resolvePlacement = [&]() -> const WorkspaceAsset& {
        return placement.resolve("phlosion-public-asset-fixture", scene.sceneId, assets, *other);
    };
    check(resolvePlacement().id == asset->id && !std::filesystem::exists(placementScene),
          "placement review changed the authored scene");
    std::string created;
    check(other->instantiateAsset(resolvePlacement().id.c_str(), &created, &error) &&
          otherCommands.inspect(created).has_value() && std::filesystem::is_regular_file(placementScene),
          "approved placement was not saved");
    bool stale = false;
    try {
        resolvePlacement();
    } catch (const std::runtime_error& failure) {
        stale = std::string_view(failure.what()).find("object list changed") != std::string_view::npos;
    }
    check(stale, "the approved placement plan was accepted again against a changed scene");
    check(otherCommands.undo(error) && !otherCommands.inspect(created).has_value() &&
          resolvePlacement().id == asset->id, "one undo did not restore the pre-placement scene");
}

} // namespace

int main(int argc, char** argv) {
    try {
        if (argc == 3) {
            testFixture(argv[1], argv[2]);
        } else {
            testStaticMeshOrientation();
            testValidation();
            testMeasuredPlanFields();
            testPositionArrangement();
        }
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
