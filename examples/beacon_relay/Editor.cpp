#include "Relay.h"

#include "engine/core/ConditionalFileWrite.h"
#include "engine/editor/EditorProjectPlugin.h"
#include "engine/editor/EditorSceneView.h"
#include "engine/editor/EditorSdlGameInput.h"
#include "engine/input/SdlKeyMap.h"

#include <glm/gtc/type_ptr.hpp>

#include <algorithm>
#include <optional>
#include <utility>

namespace {
using namespace engine::editor;
using namespace relay;

bool reject(std::string* error, std::string message) {
    if (error) *error = std::move(message);
    return false;
}

class RelayEditor final : public IEditorProjectRuntime {
public:
    bool open(const EditorProjectOpenContext& context, std::string* error) override {
        try {
            if (!context.projectRoot || !context.descriptor || context.descriptor->startupSceneId != kSceneId) {
                return reject(error, "Beacon Relay only provides its arena scene.");
            }
            const auto& descriptor = *context.descriptor;
            const auto scene = std::ranges::find(descriptor.scenes, kSceneId, &ProjectScene::sceneId);
            if (scene == descriptor.scenes.end() ||
                !resolveAuthoredScenePath(context.descriptorPath, *scene, layoutPath_, error)) return false;
            auto saved = readText(layoutPath_.parent_path(), layoutPath_.filename().string());
            content_ = openEditorContent(context.projectRoot, saved);
            savedBytes_ = std::move(saved);
            preview_.reset();
            undo_.clear();
            redo_.clear();
            if (error) error->clear();
            return true;
        } catch (const std::exception& problem) {
            return reject(error, problem.what());
        }
    }

    void prewarm(IRenderBackend& renderer, const EditorProjectCameraContext&) override {
        renderer.prewarmWorldRenderAssets();
    }

    void update(float) override {}
    void render(const EditorProjectRenderContext& context) override {
        if (!context.renderer || context.surfaceWidth <= 0 || context.surfaceHeight <= 0) return;
        const auto view = context.viewProjectionMatrix4x4 ? glm::make_mat4(context.viewProjectionMatrix4x4)
            : gameViewProjection(context.surfaceWidth, context.surfaceHeight);
        renderContent(context, nullptr, view);
    }

    EditorProjectStats stats() const override {
        return {.sceneCount = 1, .drawClassCount = 5, .visibleTriangleCount = content_.beaconIndices.size()};
    }
    const char* status() const noexcept override { return "Beacon Relay — link cyan, amber and violet, then reach the gate."; }

    std::size_t gamePreviewCount() const noexcept override { return 1; }
    EditorProjectGamePreview gamePreview(std::size_t index) const noexcept override {
        if (index) return {};
        return {"arena", "Beacon Relay", "Play", "Link three beacons, then reach the extraction gate.", kSceneId};
    }

    bool initializeGamePreview(const EditorProjectGamePreviewContext&, std::string* error) override {
        resetGamePreview();
        if (error) error->clear();
        return true;
    }
    bool selectGamePreview(const char* id, std::string* error) override {
        if (!id || std::string_view(id) != "arena") return reject(error, "Unknown Beacon Relay preview.");
        if (error) error->clear();
        return true;
    }
    void resetGamePreview() override { run_.restart(content_.layout); }
    void fixedUpdateGamePreview(float seconds) override { run_.step(content_.layout, seconds); }
    void handleGamePreviewInput(const InputEvent& event) override { run_.input(event, content_.layout); }
    void beginSdlInput(const EditorSdlGameInputContext& context) {
        if (!gameInputEnabled(context)) run_.clearInput();
    }
    void sdlEvent(const EditorSdlGameInputContext& context, const SDL_Event& event) {
        if (!gameInputEnabled(context) || (event.type != SDL_KEYDOWN && event.type != SDL_KEYUP)) return;
        const auto key = engine::input::mapSdlKeyToEngineKey(event.key.keysym.sym);
        handleGamePreviewInput(event.type == SDL_KEYDOWN ? InputEvent::KeyDownEvent(key, event.key.repeat != 0)
            : InputEvent::KeyUpEvent(key));
    }
    bool gamePreviewReady() const noexcept override { return !content_.layout.nodes.empty(); }
    void renderGamePreview(const EditorProjectRenderContext& context) override {
        if (context.renderer && context.surfaceWidth > 0 && context.surfaceHeight > 0) {
            renderContent(context, &run_, gameViewProjection(context.surfaceWidth, context.surfaceHeight));
        }
    }

    std::size_t layoutObjectCount() const noexcept override { return content_.layout.nodes.size(); }
    EditorProjectLayoutObject layoutObject(std::size_t index) const noexcept override {
        if (index >= layoutObjectCount()) return {};
        const auto& node = content_.layout.nodes[index];
        const auto& current = preview_ ? preview_->nodes[index] : node;
        const bool beacon = index > 0 && index + 1 < kNodeIds.size();
        return {.stableId = node.id.c_str(), .displayName = node.displayName.c_str(),
            .typeName = beacon ? "Signal Beacon" : "Arena Marker",
            .coordinateSystem = "Metres (Y-up)", .categoryPath = beacon ? "Beacons" : "Arena",
            .prefabAssetId = beacon ? "content/beacon.phlo" : nullptr,
            .inspectorSummary = "Move on the arena floor. Spacing controls the playable route.",
            .capabilities = EditorProjectLayoutTranslate | EditorProjectLayoutLockTranslationY | EditorProjectLayoutReset,
            .translationSnap = {0.25f, 0, 0.25f}, .fineTranslationSnap = {0.05f, 0, 0.05f},
            .sourceTranslation = node.importedSource->expectedSourceTransform.translation, .translation = current.transform->translation};
    }

    bool previewLayoutObjectOverride(const EditorProjectLayoutEdit& edit, std::string* error) override {
        Layout candidate = content_.layout;
        if (!apply(candidate, edit, error)) return false;
        preview_ = std::move(candidate);
        previewId_ = edit.stableId;
        return true;
    }
    bool commitLayoutObjectOverride(const char* stableId, std::string* error) override {
        if (!stableId || !preview_ || previewId_ != stableId) return reject(error, "The preview is no longer active.");
        if (!saveEdit(*preview_, error)) return false;
        preview_.reset();
        return true;
    }
    void cancelLayoutObjectOverride(const char*) override { preview_.reset(); }
    bool setLayoutObjectOverride(const EditorProjectLayoutEdit& edit, std::string* error) override {
        Layout candidate = content_.layout;
        return apply(candidate, edit, error) && saveEdit(std::move(candidate), error);
    }

    bool resetLayoutObjectOverride(const char* stableId, std::string* error) override {
        if (!stableId) return reject(error, "Unknown relay marker.");
        Layout candidate = content_.layout;
        const auto found = std::ranges::find(candidate.nodes, stableId, &assets::AuthoredSceneNode::id);
        if (found == candidate.nodes.end()) return reject(error, "Unknown relay marker.");
        found->transform = found->importedSource->expectedSourceTransform;
        return validateLayout(candidate, error) && saveEdit(std::move(candidate), error);
    }

    bool canUndoSceneEdit() const noexcept override { return !undo_.empty(); }
    bool canRedoSceneEdit() const noexcept override { return !redo_.empty(); }
    bool undoSceneEdit(std::string* error) override { return replay(undo_, redo_, error); }
    bool redoSceneEdit(std::string* error) override { return replay(redo_, undo_, error); }

    bool worldBounds(const char* stableId, EditorSceneWorldBounds& bounds) const {
        if (!stableId) return false;
        const auto& layout = preview_ ? *preview_ : content_.layout;
        const auto found = std::ranges::find(layout.nodes, stableId, &assets::AuthoredSceneNode::id);
        if (found == layout.nodes.end()) return false;
        const auto& p = found->transform->translation;
        bounds = {{p[0] - 0.8f, 0, p[2] - 0.8f}, {p[0] + 0.8f, 1.2f, p[2] + 0.8f}};
        return true;
    }

private:
    static bool apply(Layout& candidate, const EditorProjectLayoutEdit& edit, std::string* error) {
        if (!edit.stableId || edit.suppressed) return reject(error, "The relay marker must remain active.");
        const auto found = std::ranges::find(candidate.nodes, edit.stableId, &assets::AuthoredSceneNode::id);
        if (found == candidate.nodes.end()) return reject(error, "Unknown relay marker.");
        found->transform = Transform{edit.translation, edit.rotationDegrees, edit.scale};
        return validateLayout(candidate, error);
    }

    bool persist(const Layout& candidate, std::string* error) {
        auto bytes = assets::serializeAuthoredSceneDocument(candidate);
        using enum engine::files::ConditionalWriteResult;
        switch (engine::files::writeTextFileIfUnchanged(layoutPath_, savedBytes_, bytes)) {
        case Saved:
            savedBytes_ = std::move(bytes);
            if (error) error->clear();
            return true;
        case Changed: return reject(error, "The arena changed on disk. Reload it before editing.");
        case Busy: return reject(error, "The arena is being saved in another editor. Retry after that save finishes.");
        case Failed: return reject(error, "Could not save the arena.");
        }
        return reject(error, "Could not save the arena.");
    }

    bool saveEdit(Layout candidate, std::string* error) {
        if (assets::serializeAuthoredSceneDocument(candidate) == assets::serializeAuthoredSceneDocument(content_.layout)) {
            if (error) error->clear();
            return true;
        }
        undo_.reserve(undo_.size() + 1);
        if (!persist(candidate, error)) return false;
        undo_.push_back(std::move(content_.layout));
        content_.layout = std::move(candidate);
        redo_.clear();
        return true;
    }

    bool replay(std::vector<Layout>& from, std::vector<Layout>& to, std::string* error) {
        if (from.empty()) return reject(error, "There are no relay edits in this direction.");
        to.reserve(to.size() + 1);
        if (!persist(from.back(), error)) return false;
        to.push_back(std::move(content_.layout));
        content_.layout = std::move(from.back());
        from.pop_back();
        preview_.reset();
        return true;
    }

    void renderContent(const EditorProjectRenderContext& context, const Run* run, const glm::mat4& view) {
        auto& renderer = *context.renderer;
        renderer.beginWorldSceneColorPass(context.surfaceWidth, context.surfaceHeight);
        const auto& layout = !run && preview_ ? *preview_ : content_.layout;
        draw(renderer, content_, layout, run, view, context.surfaceWidth, context.surfaceHeight);
        renderer.endWorldSceneColorPass();
    }

    Content content_;
    Run run_;
    std::filesystem::path layoutPath_;
    std::string savedBytes_;
    std::optional<Layout> preview_;
    std::string previewId_;
    std::vector<Layout> undo_;
    std::vector<Layout> redo_;
};

const EditorProjectPluginContract kContract{kEditorProjectPluginAbiVersion,
    sizeof(EditorProjectPluginContract), kEditorProjectPluginLayoutFingerprint,
    PHLOSION_EDITOR_BUILD_CONFIGURATION, kEditorProjectPluginCompilerAbi,
    []() -> IEditorProjectRuntime* { return new RelayEditor; },
    [](IEditorProjectRuntime* runtime) { delete runtime; }};

const EditorSceneViewExtension kView{1, sizeof(EditorSceneViewExtension), kEditorSceneViewFingerprint,
    [](IEditorProjectRuntime*, EditorSceneCameraPose* pose) {
        *pose = {{0, 12, 10}, {0, 0, 0}, 46, 0.1f, 60};
        return true;
    },
    [](const IEditorProjectRuntime* runtime, const char* id, EditorSceneWorldBounds* bounds) {
        return static_cast<const RelayEditor*>(runtime)->worldBounds(id, *bounds);
    }};
const EditorSdlGameInputExtension kSdlInput{1, sizeof(EditorSdlGameInputExtension), kEditorSdlGameInputFingerprint,
    [](IEditorProjectRuntime* runtime, const EditorSdlGameInputContext* context) {
        static_cast<RelayEditor*>(runtime)->beginSdlInput(*context);
    },
    [](IEditorProjectRuntime* runtime, const EditorSdlGameInputContext* context, const SDL_Event* event) {
        static_cast<RelayEditor*>(runtime)->sdlEvent(*context, *event);
    },
    [](IEditorProjectRuntime*, const EditorSdlGameInputContext*) {}};
} // namespace

PHLOSION_EDITOR_PROJECT_EXPORT const EditorSdlGameInputExtension* phlosionEditorSdlGameInput() {
    return &kSdlInput;
}

PHLOSION_EDITOR_PROJECT_EXPORT const EditorProjectPluginContract* phlosionEditorProjectPluginContract() {
    return &kContract;
}

PHLOSION_EDITOR_PROJECT_EXPORT const EditorSceneViewExtension* phlosionEditorSceneView() {
    return &kView;
}
