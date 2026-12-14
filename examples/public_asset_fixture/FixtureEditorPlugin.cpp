// Phlosion Editor project plugin for the public asset fixture. It loads the
// real plugin ABI through a generated project descriptor and presents the same
// shared fixture session that the standalone runtime host uses.

#include "FixturePresentation.h"
#include "FixtureScenePlacement.h"

#include "engine/core/Environment.h"
#include "engine/editor/EditorAssetPlacement.h"
#include "engine/editor/EditorProjectPlugin.h"
#include "engine/editor/EditorSceneTransforms.h"
#include "engine/editor/EditorSceneView.h"
#include "engine/input/InputEvent.h"

#include <glm/ext/matrix_projection.hpp>
#include <glm/gtc/type_ptr.hpp>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <limits>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

namespace {

using namespace engine::editor;
using engine::fixture::AuthoredSceneTransform;
using engine::fixture::FixtureMarkerPlacement;
using engine::fixture::FixtureObject;
using engine::fixture::FixtureView;
using engine::fixture::kFixtureMarkerDisplayName;
using engine::fixture::kFixtureMarkerId;
constexpr auto kFixtureGamePreviewId = "fixture/marker-playback";

std::string envOrEmpty(const char* name) {
    const std::optional<std::string> value = engine::env::get(name);
    return value ? *value : std::string{};
}

bool isMarker(const char* stableId) {
    return stableId && std::string_view(stableId) == kFixtureMarkerId;
}

void projectMarker(EditorProjectLayoutObject& layout,
                   const engine::fixture::FixtureObject& object,
                   const AuthoredSceneTransform& transform,
                   const std::array<float, 16>& matrix,
                   int logicalFrame,
                   int width, int height) {
    if (width <= 0 || height <= 0) {
        return;
    }

    const auto viewProjection = glm::make_mat4(matrix.data());
    const auto model = glm::make_mat4(
        engine::fixture::fixtureModelMatrix(object, logicalFrame, &transform).data());
    const auto minimum = glm::make_vec3(object.mesh.bounds.min.data());
    const auto maximum = glm::make_vec3(object.mesh.bounds.max.data());
    const glm::vec3 center(model * glm::vec4((minimum + maximum) * 0.5f, 1.0f));
    const glm::vec2 extent(static_cast<float>(width), static_cast<float>(height));
    const auto project = [&](const glm::vec3& point) {
        const auto clip = viewProjection * glm::vec4(point, 1.0f);
        return (glm::vec2(0.5f) + glm::vec2(clip.x, -clip.y) * (0.5f / clip.w)) * extent;
    };
    const auto clip = viewProjection * glm::vec4(center, 1.0f);
    if (clip.w <= 0.0f || std::abs(clip.z) > clip.w) {
        return;
    }
    const glm::vec2 position = project(center);
    if (!(position.x >= 0 && position.x < extent.x && position.y >= 0 && position.y < extent.y)) {
        return;
    }
    layout.viewportVisible = true;
    layout.viewportPosition = {position.x, position.y};
    for (glm::length_t axis = 0; axis < 3; ++axis) {
        constexpr float sampleStep = 0.01f;
        glm::vec3 sample = center;
        sample[axis] += sampleStep;
        const auto delta = project(sample) - position;
        const float distance = glm::length(delta);
        if (std::isfinite(distance) && distance > 1.0e-5f) {
            const auto index = static_cast<std::size_t>(axis);
            layout.viewportAxisDirections[index * 2] = delta.x / distance;
            layout.viewportAxisDirections[index * 2 + 1] = delta.y / distance;
            layout.viewportSourceUnitsPerPixel[index] = sampleStep / distance;
        }
    }
}

class FixtureEditorRuntime final : public engine::editor::IEditorProjectRuntime {
public:
    bool open(
        const engine::editor::EditorProjectOpenContext& context,
        std::string* outError) override {
        const std::string caseName = envOrEmpty("PHLOSION_FIXTURE_CASE");
        const std::optional<engine::fixture::FixtureCase> parsedCase =
            engine::fixture::parseFixtureCase(
                caseName.empty() ? "a-frame0" : caseName);
        if (!parsedCase) {
            if (outError) {
                *outError = "public fixture plugin does not know case: " + caseName;
            }
            return false;
        }
        fixtureCase_ = *parsedCase;
        handshakePath_ = envOrEmpty("PHLOSION_FIXTURE_HANDSHAKE");
        requestedBackend_ = envOrEmpty("PHLOSION_FIXTURE_API");
        if (requestedBackend_.empty()) {
            requestedBackend_ = "unknown";
        }
        const std::string frameText =
            envOrEmpty("PHLOSION_FIXTURE_LOGICAL_FRAME");
        if (!frameText.empty()) {
            try {
                logicalFrame_ = std::stoi(frameText);
            } catch (const std::exception&) {
                if (outError) {
                    *outError =
                        "public fixture logical frame is not an integer: " +
                        frameText;
                }
                return false;
            }
        } else {
            logicalFrame_ =
                engine::fixture::fixtureCaseLogicalFrame(fixtureCase_);
        }
        if (logicalFrame_ < 0) {
            if (outError) {
                *outError = "public fixture logical frame must be non-negative.";
            }
            return false;
        }
        std::filesystem::path authoredPath;
        std::string_view sceneId = engine::fixture::kFixtureSceneId;
        std::string_view environmentId;
        if (context.descriptor && context.descriptorPath) {
            const auto& descriptor = *context.descriptor;
            const auto scene = std::ranges::find(descriptor.scenes, descriptor.startupSceneId,
                &ProjectScene::sceneId);
            if (scene != descriptor.scenes.end()) {
                if (!resolveAuthoredScenePath(context.descriptorPath, *scene, authoredPath, outError)) {
                    return false;
                }
                sceneId = scene->sceneId;
                environmentId = scene->environmentAssetId;
            }
        }
        return activateScene(std::move(authoredPath), sceneId, environmentId, fixtureCase_, logicalFrame_, outError);
    }

    bool openScene(const EditorProjectSceneContext& context, std::string* error) override {
        return activateScene(context.authoredScenePath ? context.authoredScenePath : "",
                             context.sceneId ? context.sceneId : "", context.environmentAssetId ? context.environmentAssetId : "",
                             engine::fixture::FixtureCase::AFrame0, 0, error);
    }

    void prewarm(
        IRenderBackend& renderer,
        const engine::editor::EditorProjectCameraContext& camera) override {
        (void)camera;
        renderer.prewarmWorldRenderAssets();
    }

    void update(float simulationSeconds) override {
        (void)simulationSeconds;
    }

    bool beginSceneView(EditorSceneCameraPose& out) {
        if (!session_) {
            return false;
        }
        const auto& camera = session_->activeContent().camera;
        out = {camera.position, camera.target, camera.fovDegrees, camera.nearPlane, camera.farPlane};
        useSceneCamera_ = true;
        return true;
    }

    bool worldBounds(const char* stableId, EditorSceneWorldBounds& out, bool authored = false) const {
        if (!session_ || !stableId) {
            return false;
        }
        const auto* marker = placement_.editable() ? placement_.find(stableId) : nullptr;
        const auto& objects = session_->activeContent().objects;
        const auto object = std::ranges::find(objects, marker ? kFixtureMarkerId : stableId, &FixtureObject::id);
        if (object == objects.end() || object->mesh.vertices.empty() ||
            (authored ? !marker : !object->enabled || (marker && !marker->enabled))) {
            return false;
        }
        const auto* transform = marker ? &marker->transform : nullptr;
        const int frame = authored ? 0 : logicalFrame_;
        const auto model = glm::make_mat4(engine::fixture::fixtureModelMatrix(*object, frame, transform).data());
        glm::vec3 minimum(std::numeric_limits<float>::max());
        glm::vec3 maximum(std::numeric_limits<float>::lowest());
        for (const auto& vertex : object->mesh.vertices) {
            const glm::vec3 world(model * glm::vec4(glm::make_vec3(vertex.position.data()), 1.0f));
            minimum = glm::min(minimum, world);
            maximum = glm::max(maximum, world);
        }
        out = {{minimum.x, minimum.y, minimum.z}, {maximum.x, maximum.y, maximum.z}};
        return true;
    }

    void render(const engine::editor::EditorProjectRenderContext& context) override {
        if (!context.renderer || context.surfaceWidth <= 0 ||
            context.surfaceHeight <= 0) {
            return;
        }
        if (!engine::fixture::fixtureCaseReplaces(fixtureCase_)) {
            replacementAttempted_ = true;
        } else if (!replacementAttempted_ && renderCount_ >= 1) {
            replacementAttempted_ = true;
            std::string replacementError;
            if (!session_->attemptReplacement(&replacementError)) {
                throw std::runtime_error(
                    "public fixture replacement failed: " + replacementError);
            }
            sceneArchivePath_ = session_->activeContent().rootAssetId + ".phscene";
        }

        surfaceWidth_ = context.surfaceWidth;
        surfaceHeight_ = context.surfaceHeight;
        const auto& content = session_->activeContent();
        const auto& camera = content.camera;
        FixtureView view;
        if (useSceneCamera_ && context.viewProjectionMatrix4x4 && context.cameraWorldPosition3 && context.cameraTarget3) {
            std::copy_n(context.viewProjectionMatrix4x4, view.viewProjection.size(), view.viewProjection.begin());
            std::copy_n(context.cameraWorldPosition3, view.position.size(), view.position.begin());
            std::copy_n(context.cameraTarget3, view.target.size(), view.target.begin());
        } else {
            view = {engine::fixture::fixtureViewProjection(camera, surfaceWidth_, surfaceHeight_), camera.position, camera.target};
        }
        sceneProjection_ = view.viewProjection;
        const auto* marker = placement_.editable() ? &placement_.state() : nullptr;
        const auto copies = markerCopies();
        std::string renderError;
        if (!engine::fixture::renderFixture(
                content,
                *context.renderer,
                logicalFrame_,
                context.surfaceWidth,
                context.surfaceHeight,
                &drawStats_,
                &renderError,
                marker,
                &view,
                copies)) {
            throw std::runtime_error(
                "public fixture render failed: " + renderError);
        }
        ++renderCount_;
        if (!handshakePath_.empty()) {
            const engine::fixture::FixtureHandshake handshake =
                engine::fixture::buildFixtureHandshake(
                    "editor",
                    requestedBackend_,
                    *context.renderer,
                    *session_,
                    logicalFrame_,
                    context.surfaceWidth,
                    context.surfaceHeight,
                    marker,
                    &view,
                    copies);
            std::string handshakeError;
            if (!engine::fixture::writeFixtureHandshake(
                    handshakePath_,
                    handshake,
                    &handshakeError)) {
                throw std::runtime_error(
                    "public fixture handshake failed: " + handshakeError);
            }
        }
    }

    engine::editor::EditorProjectStats stats() const override {
        engine::editor::EditorProjectStats result;
        if (!session_) {
            return result;
        }
        result.sceneCount = 1u;
        result.drawClassCount = static_cast<std::uint32_t>(layoutObjectCount());
        result.visibleTriangleCount =
            static_cast<std::uint64_t>(drawStats_.triangles);
        result.shadowTriangleCount = 0u;
        result.archiveFileCount = session_->archiveFileCount();
        return result;
    }

    std::size_t gamePreviewCount() const noexcept override {
        return session_ ? 1u : 0u;
    }

    EditorProjectGamePreview gamePreview(std::size_t index) const noexcept override {
        return index < gamePreviewCount() ? EditorProjectGamePreview{
            kFixtureGamePreviewId, "Marker Playback", "Fixture",
            "Use Left and Right to move the marker during playback.", activeSceneId_.c_str()
        } : EditorProjectGamePreview{};
    }

    bool initializeGamePreview(const EditorProjectGamePreviewContext&, std::string* error) override {
        gamePreviewReady_ = session_ != nullptr;
        if (error) {
            *error = gamePreviewReady_ ? "" : "The public fixture scene has not opened.";
        }
        return gamePreviewReady_;
    }

    bool selectGamePreview(const char* id, std::string* error) override {
        if (!gamePreviewReady_ || !id || std::string_view(id) != kFixtureGamePreviewId) {
            if (error) {
                *error = "The fixture game scenario is unavailable.";
            }
            return false;
        }
        resetGamePreview();
        if (error) {
            error->clear();
        }
        return true;
    }

    bool gamePreviewReady() const noexcept override { return gamePreviewReady_; }

    void resetGamePreview() override {
        gameTick_ = 0;
        gameMarkerPlacement_ = placement_.state();
        gameMarkerCopies_ = markerCopies();
        gameMarkerStartX_ = gameMarkerPlacement_.transform.translation[0];
        gameMarkerNudge_ = 0.0f;
    }

    void fixedUpdateGamePreview(float) override { ++gameTick_; }

    void handleGamePreviewInput(const InputEvent& event) override {
        if (event.type == InputEvent::Type::KeyDown) {
            if (event.keyId == InputEvent::Key::Left || event.keyId == InputEvent::Key::A) {
                gameMarkerNudge_ = std::max(-2.0f, gameMarkerNudge_ - 0.25f);
            } else if (event.keyId == InputEvent::Key::Right || event.keyId == InputEvent::Key::D) {
                gameMarkerNudge_ = std::min(2.0f, gameMarkerNudge_ + 0.25f);
            }
            gameMarkerPlacement_.transform.translation[0] = gameMarkerStartX_ + gameMarkerNudge_;
        }
    }

    void renderGamePreview(const EditorProjectRenderContext& context) override {
        if (!gamePreviewReady_ || !context.renderer || context.surfaceWidth <= 0 || context.surfaceHeight <= 0) {
            return;
        }
        const auto& content = session_->activeContent();
        const auto& motion = content.findRole(kFixtureMarkerId)->motion;
        const auto frame = engine::fixture::fixturePlaybackFrame(motion, static_cast<double>(gameTick_));
        auto& renderer = *context.renderer;
        renderer.beginWorldSceneColorPass(context.surfaceWidth, context.surfaceHeight);
        std::string error;
        const bool drawn = engine::fixture::renderFixture(content, renderer, frame,
            context.surfaceWidth, context.surfaceHeight, nullptr, &error, &gameMarkerPlacement_, nullptr, gameMarkerCopies_);
        renderer.endWorldSceneColorPass();
        if (!drawn) {
            throw std::runtime_error("public fixture game preview failed: " + error);
        }
    }

    std::size_t assetCount() const noexcept override {
        return session_ ? session_->activeContent().objects.size() + 1 : 0;
    }

    EditorProjectAsset asset(std::size_t index) const noexcept override {
        if (index >= assetCount()) {
            return {};
        }
        const auto& content = session_->activeContent();
        if (index == content.objects.size()) {
            return {
                .id = content.rootAssetId.c_str(),
                .displayName = "Fixture Scene Archive",
                .typeName = "World Scene",
                .category = "Fixture/Scenes",
                .path = sceneArchivePath_.c_str(),
                .description = "Scene archive with typed mesh dependencies."
            };
        }
        const auto& object = content.objects[index];
        const bool marker = isMarker(object.id.c_str());
        return {
            .id = object.meshAssetId.c_str(),
            .displayName = marker ? kFixtureMarkerDisplayName : object.id.c_str(),
            .typeName = "Static Mesh",
            .category = "Fixture/Meshes",
            .path = object.meshVirtualPath.c_str(),
            .description = "Typed Phlosion mesh with fixture material bindings.",
            .previewable = true,
            .sceneInstantiable = marker && placement_.editable()
        };
    }

    bool instantiateAsset(const char* assetId, std::string* createdId, std::string* error) override {
        const auto* marker = session_ ? session_->activeContent().findRole(kFixtureMarkerId) : nullptr;
        if (!marker || !assetId || marker->meshAssetId != assetId) {
            return IEditorProjectRuntime::instantiateAsset(assetId, createdId, error);
        }
        if (createdId) {
            createdId->clear();
        }
        return placement_.addMarker(createdId, error);
    }

    bool dropAsset(const char* assetId, const EditorSceneAssetDrop& drop,
                   std::string* createdId, std::string* error) {
        const auto* marker = session_ ? session_->activeContent().findRole(kFixtureMarkerId) : nullptr;
        if (!marker || !assetId || marker->meshAssetId != assetId || !placement_.editable()) {
            return IEditorProjectRuntime::instantiateAsset(assetId, createdId, error);
        }
        if (createdId) {
            createdId->clear();
        }
        constexpr auto message = "Drop the marker where its placement plane is visible.";
        const auto width = static_cast<float>(drop.width);
        const auto height = static_cast<float>(drop.height);
        if (drop.width != surfaceWidth_ || drop.height != surfaceHeight_ ||
            !(drop.x >= 0.0f && drop.x < width && drop.y >= 0.0f && drop.y < height)) {
            if (error) *error = message;
            return false;
        }
        const glm::vec4 viewport(0.0f, 0.0f, width, height);
        const glm::mat4 projection = glm::make_mat4(sceneProjection_.data());
        const glm::vec2 pixel(drop.x, height - drop.y);
        const glm::vec3 nearPoint = glm::unProjectNO(glm::vec3(pixel, 0.0f), glm::mat4(1.0f), projection, viewport);
        const glm::vec3 ray = glm::unProjectNO(glm::vec3(pixel, 1.0f), glm::mat4(1.0f), projection, viewport) - nearPoint;
        const glm::vec3 localCenter = (glm::make_vec3(marker->mesh.bounds.min.data()) +
                                       glm::make_vec3(marker->mesh.bounds.max.data())) * 0.5f;
        constexpr AuthoredSceneTransform placement{};
        const auto model = glm::make_mat4(engine::fixture::fixtureModelMatrix(*marker, logicalFrame_, &placement).data());
        const glm::vec3 center(model * glm::vec4(localCenter, 1.0f));
        const float distance = (center.y - nearPoint.y) / ray.y;
        if (!(distance >= 0.0f && distance <= 1.0f)) {
            if (error) *error = message;
            return false;
        }
        const glm::vec3 offset = nearPoint + distance * ray - center;
        if (!std::isfinite(offset.x) || !std::isfinite(offset.z)) {
            if (error) *error = message;
            return false;
        }
        return placement_.addMarker(createdId, error, std::array{offset.x, 0.0f, offset.z});
    }

    bool selectAssetPreview(const char* assetId, const char*, std::string* error) override {
        previewMeshId_ = assetId ? assetId : "";
        if (previewMesh()) {
            if (error) {
                error->clear();
            }
            return true;
        }
        previewMeshId_.clear();
        if (error) {
            *error = "The mesh is unavailable in the active fixture archive. Refresh the Asset Browser.";
        }
        return false;
    }

    EditorProjectAssetPreviewInfo assetPreviewInfo() const noexcept override {
        const auto* object = previewMesh();
        if (!object) {
            return {};
        }
        return {
            .assetId = object->meshAssetId.c_str(),
            .vertexCount = static_cast<std::uint32_t>(object->mesh.vertices.size()),
            .triangleCount = static_cast<std::uint32_t>(object->triangleCount()),
            .materialCount = static_cast<std::uint32_t>(object->materialBindings.size()),
            .textureCount = static_cast<std::uint32_t>(object->materialBindings.size()),
            .ready = true
        };
    }

    void renderAssetPreview(const EditorProjectRenderContext& context) override {
        if (const auto* object = previewMesh(); object && context.renderer) {
            std::string error;
            if (!engine::fixture::renderFixtureMeshPreview(*object, *context.renderer,
                    context.surfaceWidth, context.surfaceHeight, &error)) {
                throw std::runtime_error(error);
            }
        }
    }

    std::size_t layoutObjectCount() const noexcept override {
        return session_ ? session_->activeContent().objects.size() + placement_.copies().size() : 0u;
    }

    engine::editor::EditorProjectLayoutObject layoutObject(
        std::size_t index) const noexcept override {
        if (index >= layoutObjectCount()) {
            return {};
        }
        const auto& content = session_->activeContent();
        const bool isCopy = index >= content.objects.size();
        const auto* copy = isCopy ? &placement_.copies()[index - content.objects.size()] : nullptr;
        const auto& object = isCopy ? *content.findRole(kFixtureMarkerId) : content.objects[index];
        EditorProjectLayoutObject layout{
            .stableId = isCopy ? copy->id.c_str() : object.id.c_str(),
            .displayName = object.displayName.c_str(),
            .typeName = "Mesh",
            .capabilities = 0u
        };
        if (placement_.editable() && (isCopy || isMarker(layout.stableId))) {
            const auto& marker = isCopy ? copy->placement : placement_.state();
            const auto& transform = marker.transform;
            layout.capabilities = EditorProjectLayoutTranslate | EditorProjectLayoutRotate |
                EditorProjectLayoutScale | EditorProjectLayoutReset | EditorProjectLayoutRename |
                EditorProjectLayoutSuppress | EditorProjectLayoutDuplicate | EditorProjectLayoutReparent;
            if (isCopy) {
                layout.capabilities |= EditorProjectLayoutDelete | EditorProjectLayoutBatchDelete;
            }
            layout.resetLabel = isCopy ? "Reset to Creation" : "Reset to Source";
            layout.coordinateSystem = "Fixture world units";
            layout.displayName = marker.displayName.c_str();
            layout.categoryPath = marker.categoryPath.c_str();
            layout.translation = transform.translation;
            layout.rotationDegrees = transform.rotationDegrees;
            layout.scale = transform.scale;
            layout.suppressed = !marker.enabled;
            layout.hasOverride = transform != *placement_.resetTarget(layout.stableId);
            if (marker.enabled) {
                projectMarker(layout, object, transform, sceneProjection_,
                              logicalFrame_, surfaceWidth_, surfaceHeight_);
            }
        }
        return layout;
    }

    EditorProjectCommand actorDetails(const char* id) const {
        const auto* marker = placement_.editable() && id ? placement_.find(id) : nullptr;
        if (!marker) return {};
        actorFields_[0].defaultBoolean = marker->enabled;
        actorFields_[1].defaultFloat = marker->transform.scale[0];
        return {.fields = actorFields_.data(), .fieldCount = actorFields_.size()};
    }

    bool setActorDetail(const char* id, const EditorProjectCommandValue& value, std::string* error) {
        const auto* marker = placement_.editable() && id ? placement_.find(id) : nullptr;
        if (!marker || !value.id) return false;
        auto next = marker->transform;
        bool enabled = marker->enabled;
        const std::string_view field(value.id);
        if (field == "marker-enabled") enabled = value.booleanValue;
        else if (field == "marker-scale-x") next.scale[0] = value.floatValue;
        else return false;
        return setLayoutObjectOverride({id, next.translation, next.rotationDegrees, next.scale, !enabled}, error);
    }

    bool previewLayoutObjectOverride(const EditorProjectLayoutEdit& edit, std::string* error) override {
        return placement_.preview(edit.stableId ? edit.stableId : "",
            {edit.translation, edit.rotationDegrees, edit.scale}, !edit.suppressed, error);
    }

    bool commitLayoutObjectOverride(const char* stableId, std::string* error) override {
        return stableId && placement_.previewing(stableId) ? placement_.commit(error)
            : IEditorProjectRuntime::commitLayoutObjectOverride(stableId, error);
    }

    void cancelLayoutObjectOverride(const char* stableId) override {
        if (!stableId || placement_.previewing(stableId)) {
            placement_.cancel();
        }
    }

    bool setLayoutObjectOverride(const EditorProjectLayoutEdit& edit, std::string* error) override {
        if (!previewLayoutObjectOverride(edit, error)) {
            return false;
        }
        if (placement_.commit(error)) {
            return true;
        }
        placement_.cancel();
        return false;
    }

    bool editSceneTransforms(std::span<const EditorProjectLayoutEdit> edits, bool preview, std::string* error) {
        std::vector<engine::fixture::FixtureScenePlacement::MarkerEdit> changes;
        changes.reserve(edits.size());
        for (const auto& edit : edits) {
            changes.push_back({edit.stableId ? edit.stableId : "",
                {edit.translation, edit.rotationDegrees, edit.scale}, !edit.suppressed});
        }
        return preview ? placement_.previewTransforms(changes, error) : placement_.applyTransforms(changes, error);
    }

    bool resetLayoutObjectOverride(const char* stableId, std::string* error) override {
        const auto* marker = stableId ? placement_.find(stableId) : nullptr;
        if (!marker) {
            return IEditorProjectRuntime::resetLayoutObjectOverride(stableId, error);
        }
        const auto& transform = *placement_.resetTarget(stableId);
        return setLayoutObjectOverride({stableId, transform.translation, transform.rotationDegrees,
                                        transform.scale, !marker->enabled}, error);
    }

    bool renameLayoutObject(const EditorProjectLayoutObjectCommand& command, std::string* error) override {
        return placement_.rename(command.stableId ? command.stableId : "", command.value ? command.value : "", error);
    }

    bool reparentLayoutObject(const EditorProjectLayoutObjectCommand& command, std::string* error) override {
        if (!command.stableId || !command.value) {
            return IEditorProjectRuntime::reparentLayoutObject(command, error);
        }
        return placement_.reparent(command.stableId, command.value, error);
    }

    bool duplicateLayoutObject(const char* stableId, std::string* createdId, std::string* error) override {
        if (createdId) {
            createdId->clear();
        }
        return placement_.duplicate(stableId ? stableId : "", createdId, error);
    }

    bool deleteLayoutObject(const char* stableId, std::string* error) override {
        return placement_.remove(stableId ? stableId : "", error);
    }

    bool deleteLayoutObjects(const char* const* stableIds, std::size_t count, std::string* error) override {
        if (!stableIds) {
            return IEditorProjectRuntime::deleteLayoutObjects(stableIds, count, error);
        }
        std::vector<std::string_view> ids;
        ids.reserve(count);
        for (std::size_t index = 0; index < count; ++index) {
            ids.emplace_back(stableIds[index] ? stableIds[index] : "");
        }
        return placement_.remove(ids, error);
    }

    bool canUndoSceneEdit() const noexcept override { return placement_.canUndo(); }
    bool canRedoSceneEdit() const noexcept override { return placement_.canRedo(); }
    bool undoSceneEdit(std::string* error) override { return placement_.undo(error); }
    bool redoSceneEdit(std::string* error) override { return placement_.redo(error); }

    std::size_t projectCommandCount() const noexcept override { return 1; }

    EditorProjectCommand projectCommand(std::size_t index) const noexcept override {
        return index == 0 ? EditorProjectCommand{.id = "fixture-status", .displayName = "Show fixture status",
            .category = "Fixture", .description = "Show the status of the public asset fixture."} : EditorProjectCommand{};
    }

    bool executeProjectCommand(const char* commandId, const EditorProjectCommandValue*, std::size_t valueCount,
                               EditorProjectCommandResult& result, std::string* error) override {
        if (!commandId || std::string_view(commandId) != "fixture-status" || valueCount != 0) {
            if (error) *error = "Expected the fixture status command without options.";
            return false;
        }
        result = {.status = status()};
        return true;
    }

    const char* status() const noexcept override {
        return status_.c_str();
    }

private:
    std::vector<FixtureObject> markerCopies() const {
        std::vector<FixtureObject> copies;
        if (!placement_.copies().empty()) {
            const auto& marker = *session_->activeContent().findRole(kFixtureMarkerId);
            copies.reserve(placement_.copies().size());
            for (const auto& copy : placement_.copies()) {
                copies.push_back(engine::fixture::makeFixtureMarkerCopy(marker, copy));
            }
        }
        return copies;
    }

    bool activateScene(std::filesystem::path authoredPath, std::string_view sceneId, std::string_view environmentId,
                       engine::fixture::FixtureCase fixtureCase, int logicalFrame, std::string* error) {
        const auto variant = engine::fixture::fixtureSceneVariant(sceneId);
        if (!variant) {
            if (error) *error = "Unknown public fixture scene " + std::string(sceneId);
            return false;
        }
        auto candidate = std::make_unique<engine::fixture::FixtureSession>(fixtureCase);
        if (!candidate->prepare(error, *variant)) {
            return false;
        }
        const auto& objects = candidate->activeContent().objects;
        const auto marker = std::ranges::find(objects, kFixtureMarkerId, &engine::fixture::FixtureObject::id);
        engine::fixture::FixtureScenePlacement placement;
        if (!placement.open(std::move(authoredPath), sceneId, environmentId,
                            static_cast<std::uint32_t>(marker - objects.begin()), error)) {
            return false;
        }
        activeSceneId_ = sceneId;
        sceneArchivePath_ = candidate->activeContent().rootAssetId + ".phscene";
        status_ = "Public asset fixture active: " + candidate->activeContent().contentId;
        session_ = std::move(candidate);
        placement_ = std::move(placement);
        fixtureCase_ = fixtureCase;
        logicalFrame_ = logicalFrame;
        drawStats_ = {};
        renderCount_ = 0;
        surfaceWidth_ = 0;
        surfaceHeight_ = 0;
        useSceneCamera_ = false;
        replacementAttempted_ = false;
        previewMeshId_.clear();
        gamePreviewReady_ = false;
        if (error) error->clear();
        return true;
    }

    const engine::fixture::FixtureObject* previewMesh() const noexcept {
        if (!session_ || previewMeshId_.empty()) {
            return nullptr;
        }
        const auto& objects = session_->activeContent().objects;
        const auto found = std::ranges::find(objects, previewMeshId_, &engine::fixture::FixtureObject::meshAssetId);
        return found == objects.end() ? nullptr : &*found;
    }

    std::unique_ptr<engine::fixture::FixtureSession> session_;
    engine::fixture::FixtureScenePlacement placement_;
    std::string activeSceneId_;
    std::string sceneArchivePath_;
    std::string previewMeshId_;
    mutable std::array<EditorProjectCommandField, 2> actorFields_{{
        {.id = "marker-enabled", .displayName = "Marker Enabled", .kind = EditorProjectCommandFieldKind::Boolean},
        {.id = "marker-scale-x", .displayName = "Marker Scale X", .kind = EditorProjectCommandFieldKind::Float,
            .minimumFloat = 0.01f, .maximumFloat = 1'000.0f, .stepFloat = 0.1f},
    }};
    FixtureMarkerPlacement gameMarkerPlacement_;
    std::vector<FixtureObject> gameMarkerCopies_;
    std::uint64_t gameTick_ = 0;
    float gameMarkerNudge_ = 0.0f;
    float gameMarkerStartX_ = 0.0f;
    bool gamePreviewReady_ = false;
    engine::fixture::FixtureCase fixtureCase_ =
        engine::fixture::FixtureCase::AFrame0;
    engine::fixture::FixtureDrawStats drawStats_{};
    std::string handshakePath_;
    std::string requestedBackend_;
    std::string status_ = "Public asset fixture idle.";
    int logicalFrame_ = 0;
    int surfaceWidth_ = 0;
    int surfaceHeight_ = 0;
    std::array<float, 16> sceneProjection_{};
    bool useSceneCamera_ = false;
    int renderCount_ = 0;
    bool replacementAttempted_ = false;
};

engine::editor::IEditorProjectRuntime* createRuntime() {
    return new FixtureEditorRuntime();
}

void destroyRuntime(engine::editor::IEditorProjectRuntime* runtime) {
    delete runtime;
}

const engine::editor::EditorProjectPluginContract kContract{
    engine::editor::kEditorProjectPluginAbiVersion,
    sizeof(engine::editor::EditorProjectPluginContract),
    engine::editor::kEditorProjectPluginLayoutFingerprint,
    PHLOSION_EDITOR_BUILD_CONFIGURATION,
    engine::editor::kEditorProjectPluginCompilerAbi,
    &createRuntime,
    &destroyRuntime};

const EditorSceneViewExtension kSceneView{
    1u,
    sizeof(EditorSceneViewExtension),
    kEditorSceneViewFingerprint,
    [](IEditorProjectRuntime* runtime, EditorSceneCameraPose* out) {
        return static_cast<FixtureEditorRuntime*>(runtime)->beginSceneView(*out);
    },
    [](const IEditorProjectRuntime* runtime, const char* id, EditorSceneWorldBounds* out) {
        return static_cast<const FixtureEditorRuntime*>(runtime)->worldBounds(id, *out);
    }};

} // namespace

PHLOSION_EDITOR_PROJECT_EXPORT std::uint32_t
phlosionEditorProjectPluginAbiVersion() {
    return engine::editor::kEditorProjectPluginAbiVersion;
}

PHLOSION_EDITOR_PROJECT_EXPORT const engine::editor::EditorProjectPluginContract*
phlosionEditorProjectPluginContract() {
    return &kContract;
}

PHLOSION_EDITOR_PROJECT_EXPORT const engine::editor::EditorSceneViewExtension*
phlosionEditorSceneView() {
    return &kSceneView;
}

PHLOSION_EDITOR_PROJECT_EXPORT const EditorSceneActorTools* phlosionEditorSceneActorToolsV1() {
    static const EditorSceneActorTools tools{
        [](const IEditorProjectRuntime* runtime, const char* id) {
            return static_cast<const FixtureEditorRuntime*>(runtime)->actorDetails(id);
        },
        [](IEditorProjectRuntime* runtime, const char* id, const EditorProjectCommandValue& value, std::string* error) {
            return static_cast<FixtureEditorRuntime*>(runtime)->setActorDetail(id, value, error);
        }, nullptr, nullptr};
    return &tools;
}

PHLOSION_EDITOR_PROJECT_EXPORT bool phlosionDropEditorSceneAssetV1(
    engine::editor::IEditorProjectRuntime* runtime, const char* assetId,
    const engine::editor::EditorSceneAssetDrop* drop, std::string* createdId, std::string* error) {
    return drop && static_cast<FixtureEditorRuntime*>(runtime)->dropAsset(assetId, *drop, createdId, error);
}

PHLOSION_EDITOR_PROJECT_EXPORT bool phlosionMeasureEditorSceneMeshV1(
    const engine::editor::IEditorProjectRuntime* runtime, const char* id, engine::editor::SceneMeshBounds* bounds) {
    engine::editor::EditorSceneWorldBounds box;
    if (!runtime || !bounds || !static_cast<const FixtureEditorRuntime*>(runtime)->worldBounds(id, box, true)) return false;
    *bounds = {box.minimum, box.maximum};
    return true;
}

PHLOSION_EDITOR_PROJECT_EXPORT bool phlosionApplyEditorSceneTransformsV1(
    engine::editor::IEditorProjectRuntime* runtime, const engine::editor::EditorProjectLayoutEdit* edits,
    std::size_t count, std::string* error) {
    return static_cast<FixtureEditorRuntime*>(runtime)->editSceneTransforms({edits, count}, false, error);
}

PHLOSION_EDITOR_PROJECT_EXPORT bool phlosionPreviewEditorSceneTransformsV1(
    engine::editor::IEditorProjectRuntime* runtime, const engine::editor::EditorProjectLayoutEdit* edits,
    std::size_t count, std::string* error) {
    auto& fixture = *static_cast<FixtureEditorRuntime*>(runtime);
    if (!edits && count == 0) {
        fixture.cancelLayoutObjectOverride(nullptr);
        return true;
    }
    return fixture.editSceneTransforms({edits, count}, true, error);
}

PHLOSION_EDITOR_PROJECT_EXPORT engine::editor::IEditorProjectRuntime*
phlosionCreateEditorProjectRuntime() {
    return createRuntime();
}

PHLOSION_EDITOR_PROJECT_EXPORT void
phlosionDestroyEditorProjectRuntime(
    engine::editor::IEditorProjectRuntime* runtime) {
    destroyRuntime(runtime);
}
