#pragma once

#include "engine/editor/EditorSdlGameInput.h"
#include "engine/input/SdlInputReplay.h"

#include <map>
#include <optional>
#include <set>
#include <vector>

class QKeyEvent;
class QMouseEvent;
class QWheelEvent;

namespace engine::editor::qt {

// The extension uses a logical window ID. Qt owns the native window and pump.
class SdlGamePreviewInput {
public:
    SdlGamePreviewInput(IEditorProjectRuntime& runtime, const EditorSdlGameInputExtension& extension,
                        const std::filesystem::path& replayScript = {});
    ~SdlGamePreviewInput();
    SdlGamePreviewInput(const SdlGamePreviewInput&) = delete;
    SdlGamePreviewInput& operator=(const SdlGamePreviewInput&) = delete;

    bool key(const QKeyEvent& event, bool pressed);
    void pointer(const QMouseEvent& event, double scale);
    void wheel(const QWheelEvent& event, double scale);
    EditorSdlGameInputContext frame(EditorSdlGameInputContext context);
    void suspend() noexcept;
    bool replaying() const { return replay_.has_value(); }

private:
    void beginControllers();
    void dispatchSdlEvents(const EditorSdlGameInputContext& context);

    static constexpr Uint32 windowId = 1;
    IEditorProjectRuntime& runtime_;
    const EditorSdlGameInputExtension& extension_;
    std::optional<input::SdlInputReplay> replay_;
    std::optional<EditorSdlGameInputContext> previousContext_;
    std::vector<SDL_Event> events_;
    std::map<Uint64, SDL_Keysym> heldKeys_;
    std::set<Uint8> heldButtons_;
    int pointerX_ = 0;
    int pointerY_ = 0;
    int wheelX_ = 0;
    int wheelY_ = 0;
    bool pointerKnown_ = false;
    bool controllersInitialized_ = false;
};

} // namespace engine::editor::qt
