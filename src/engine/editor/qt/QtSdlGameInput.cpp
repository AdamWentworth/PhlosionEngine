#include "QtSdlGameInput.h"

#include <QKeyEvent>
#include <QMouseEvent>
#include <QWheelEvent>

#ifdef _WIN32
#include <windows.h>
#else
#include <X11/keysym.h>
#endif

#include <array>
#include <iostream>
#include <limits>
#include <stdexcept>

namespace engine::editor::qt {
namespace {

// Keep the plugin's logical input window stable when switching between live
// input and replay. This ID is also outside the SDL-owned window range in Qt.
constexpr auto logicalWindowId = (std::numeric_limits<Uint32>::max)();

#ifdef _WIN32
constexpr auto kRightShift = VK_RSHIFT;
constexpr auto kRightControl = VK_RCONTROL;
constexpr auto kRightAlt = VK_RMENU;
#else
constexpr auto kRightShift = XK_Shift_R;
constexpr auto kRightControl = XK_Control_R;
constexpr auto kRightAlt = XK_Alt_R;
#endif

SDL_Keycode keycode(const QKeyEvent& event) {
    const auto key = event.key();
    if (key >= Qt::Key_A && key <= Qt::Key_Z) {
        return SDLK_a + key - Qt::Key_A;
    }
    if (key >= Qt::Key_Space && key <= Qt::Key_AsciiTilde) {
        return key;
    }
    if (key >= Qt::Key_F1 && key <= Qt::Key_F12) {
        return SDLK_F1 + key - Qt::Key_F1;
    }
    switch (key) {
    case Qt::Key_Escape: return SDLK_ESCAPE;
    case Qt::Key_Return: return SDLK_RETURN;
    case Qt::Key_Enter: return SDLK_KP_ENTER;
    case Qt::Key_Tab:
    case Qt::Key_Backtab: return SDLK_TAB;
    case Qt::Key_Backspace: return SDLK_BACKSPACE;
    case Qt::Key_Delete: return SDLK_DELETE;
    case Qt::Key_Insert: return SDLK_INSERT;
    case Qt::Key_Left: return SDLK_LEFT;
    case Qt::Key_Right: return SDLK_RIGHT;
    case Qt::Key_Up: return SDLK_UP;
    case Qt::Key_Down: return SDLK_DOWN;
    case Qt::Key_Home: return SDLK_HOME;
    case Qt::Key_End: return SDLK_END;
    case Qt::Key_PageUp: return SDLK_PAGEUP;
    case Qt::Key_PageDown: return SDLK_PAGEDOWN;
    case Qt::Key_Shift: return event.nativeVirtualKey() == kRightShift ? SDLK_RSHIFT : SDLK_LSHIFT;
    case Qt::Key_Control: return event.nativeVirtualKey() == kRightControl ? SDLK_RCTRL : SDLK_LCTRL;
    case Qt::Key_Alt: return event.nativeVirtualKey() == kRightAlt ? SDLK_RALT : SDLK_LALT;
    case Qt::Key_AltGr: return SDLK_RALT;
    case Qt::Key_Meta: {
        const auto native = event.nativeVirtualKey();
#ifdef _WIN32
        const bool right = native == VK_RWIN;
#else
        const bool right = native == XK_Super_R || native == XK_Meta_R;
#endif
        return right ? SDLK_RGUI : SDLK_LGUI;
    }
    default: return SDLK_UNKNOWN;
    }
}

Uint8 mouseButton(Qt::MouseButton button) {
    switch (button) {
    case Qt::LeftButton: return SDL_BUTTON_LEFT;
    case Qt::MiddleButton: return SDL_BUTTON_MIDDLE;
    case Qt::RightButton: return SDL_BUTTON_RIGHT;
    case Qt::BackButton: return SDL_BUTTON_X1;
    case Qt::ForwardButton: return SDL_BUTTON_X2;
    default: return 0;
    }
}

Uint16 keyModifiers(Qt::KeyboardModifiers modifiers) {
    return static_cast<Uint16>(
        (modifiers.testFlag(Qt::ShiftModifier) ? KMOD_SHIFT : 0) |
        (modifiers.testFlag(Qt::ControlModifier) ? KMOD_CTRL : 0) |
        (modifiers.testFlag(Qt::AltModifier) ? KMOD_ALT : 0) |
        (modifiers.testFlag(Qt::MetaModifier) ? KMOD_GUI : 0));
}

SDL_Scancode scancode(SDL_Keycode code) {
    if (code & SDLK_SCANCODE_MASK) {
        return static_cast<SDL_Scancode>(code & ~SDLK_SCANCODE_MASK);
    }
    return SDL_GetScancodeFromName(SDL_GetKeyName(code));
}

bool isReplayInput(const SDL_Event& event, Uint32 windowId) {
    switch (event.type) {
    case SDL_WINDOWEVENT: return event.window.windowID == windowId;
    case SDL_KEYDOWN:
    case SDL_KEYUP: return event.key.windowID == windowId;
    case SDL_MOUSEBUTTONDOWN:
    case SDL_MOUSEBUTTONUP: return event.button.windowID == windowId;
    case SDL_MOUSEMOTION: return event.motion.windowID == windowId;
    case SDL_MOUSEWHEEL: return event.wheel.windowID == windowId;
    default: return false;
    }
}

} // namespace

SdlGamePreviewInput::SdlGamePreviewInput(IEditorProjectRuntime& runtime,
                                       const EditorSdlGameInputExtension& extension,
                                       const std::filesystem::path& replayScript)
    : runtime_(runtime), extension_(extension) {
    if (!replayScript.empty()) {
        SDL_SetMainReady();
        replay_ = std::make_unique<input::SdlInputReplay>(replayScript);
    }
}

void SdlGamePreviewInput::setReplay(std::unique_ptr<input::SdlInputReplay> replay) {
    previousContext_.reset();
    replay_ = std::move(replay);
}

SdlGamePreviewInput::~SdlGamePreviewInput() {
    if (controllersInitialized_) {
        SDL_QuitSubSystem(SDL_INIT_GAMECONTROLLER);
    }
}

bool SdlGamePreviewInput::key(const QKeyEvent& event, bool pressed) {
    if (replay_) {
        return true;
    }
    const auto code = keycode(event);
    const auto nativeScan = event.nativeScanCode();
    const Uint64 identity = nativeScan ? (Uint64{1} << 32) | nativeScan : static_cast<Uint32>(code);
    const auto held = heldKeys_.find(identity);
    if (code == SDLK_UNKNOWN && held == heldKeys_.end()) {
        return false;
    }
    if (held == heldKeys_.end() && (!pressed || event.isAutoRepeat())) {
        return true;
    }
    if (!pressed && event.isAutoRepeat()) {
        return true;
    }
    SDL_Event mapped{};
    mapped.key.type = pressed ? SDL_KEYDOWN : SDL_KEYUP;
    mapped.key.windowID = logicalWindowId;
    mapped.key.state = pressed ? SDL_PRESSED : SDL_RELEASED;
    mapped.key.keysym = held != heldKeys_.end() ? held->second : SDL_Keysym{scancode(code), code, 0, 0};
    mapped.key.keysym.mod = keyModifiers(event.modifiers());
    if (!pressed) {
        heldKeys_.erase(held);
    } else if (held != heldKeys_.end()) {
        mapped.key.repeat = 1;
    } else {
        heldKeys_.emplace(identity, mapped.key.keysym);
    }
    events_.push_back(mapped);
    return true;
}

void SdlGamePreviewInput::pointer(const QMouseEvent& event, double scale) {
    if (replay_) {
        return;
    }
    const auto x = qRound(event.position().x() * scale);
    const auto y = qRound(event.position().y() * scale);
    SDL_Event mapped{};
    if (event.type() == QEvent::MouseMove) {
        mapped.motion.type = SDL_MOUSEMOTION;
        mapped.motion.windowID = logicalWindowId;
        for (const auto button : heldButtons_) {
            mapped.motion.state |= SDL_BUTTON(button);
        }
        mapped.motion.x = x;
        mapped.motion.y = y;
        mapped.motion.xrel = pointerKnown_ ? x - pointerX_ : 0;
        mapped.motion.yrel = pointerKnown_ ? y - pointerY_ : 0;
    } else {
        const auto button = mouseButton(event.button());
        if (!button) {
            return;
        }
        const bool pressed = event.type() != QEvent::MouseButtonRelease;
        if (pressed) {
            heldButtons_.insert(button);
        } else if (!heldButtons_.erase(button)) {
            return;
        }
        mapped.button.type = pressed ? SDL_MOUSEBUTTONDOWN : SDL_MOUSEBUTTONUP;
        mapped.button.windowID = logicalWindowId;
        mapped.button.state = pressed ? SDL_PRESSED : SDL_RELEASED;
        mapped.button.button = button;
        mapped.button.clicks = event.type() == QEvent::MouseButtonDblClick ? 2 : 1;
        mapped.button.x = x;
        mapped.button.y = y;
    }
    pointerKnown_ = true;
    pointerX_ = x;
    pointerY_ = y;
    events_.push_back(mapped);
}

void SdlGamePreviewInput::wheel(const QWheelEvent& event, double scale) {
    if (replay_) {
        return;
    }
    const auto delta = event.angleDelta();
    if (delta.isNull()) {
        return;
    }
    SDL_Event mapped{};
    mapped.wheel.type = SDL_MOUSEWHEEL;
    mapped.wheel.windowID = logicalWindowId;
    wheelX_ += delta.x();
    wheelY_ += delta.y();
    mapped.wheel.x = wheelX_ / 120;
    mapped.wheel.y = wheelY_ / 120;
    wheelX_ %= 120;
    wheelY_ %= 120;
    mapped.wheel.preciseX = static_cast<float>(delta.x()) / 120.0f;
    mapped.wheel.preciseY = static_cast<float>(delta.y()) / 120.0f;
    mapped.wheel.mouseX = qRound(event.position().x() * scale);
    mapped.wheel.mouseY = qRound(event.position().y() * scale);
    events_.push_back(mapped);
}

void SdlGamePreviewInput::beginControllers() {
    if (!controllersInitialized_) {
        SDL_SetMainReady();
        if (SDL_InitSubSystem(SDL_INIT_GAMECONTROLLER) != 0) {
            throw std::runtime_error(std::string("SDL game-controller initialization failed: ") + SDL_GetError());
        }
        controllersInitialized_ = true;
    }
}

void SdlGamePreviewInput::dispatchSdlEvents(const EditorSdlGameInputContext& context) {
    std::array<SDL_Event, 32> events;
    // A single queue read keeps scripted desktop and virtual-controller events in order.
    // Live frames only consume the joystick and mapped controller stream.
    const Uint32 firstEvent = replay_ ? SDL_WINDOWEVENT : SDL_JOYAXISMOTION;
    int count;
    do {
        count = SDL_PeepEvents(events.data(), static_cast<int>(events.size()), SDL_GETEVENT,
                               firstEvent, SDL_CONTROLLERSENSORUPDATE);
        if (count < 0) {
            throw std::runtime_error(std::string("SDL Game input event read failed: ") + SDL_GetError());
        }
        for (int index = 0; index < count; ++index) {
            const auto& event = events[static_cast<std::size_t>(index)];
            const bool accepted = event.type >= SDL_CONTROLLERAXISMOTION
                ? !replay_ || replay_->acceptsEvent(event)
                : replay_ && isReplayInput(event, context.windowId);
            if (accepted) {
                extension_.event(&runtime_, &context, &event);
            }
        }
    } while (count == static_cast<int>(events.size()));
}

EditorSdlGameInputContext SdlGamePreviewInput::frame(EditorSdlGameInputContext context) {
    context.windowId = logicalWindowId;
    if (replay_) {
        replay_->frame(context);
    } else {
        beginControllers();
    }
    extension_.beginFrame(&runtime_, &context);
    SDL_GameControllerUpdate();
    dispatchSdlEvents(context);
    for (const auto& event : events_) {
        extension_.event(&runtime_, &context, &event);
    }
    events_.clear();
    extension_.endFrame(&runtime_, &context);
    previousContext_ = context;
    return context;
}

void SdlGamePreviewInput::suspend() noexcept {
    events_.clear();
    if (previousContext_) {
        auto context = *previousContext_;
        context.windowFocused = false;
        context.viewportFocused = false;
        context.viewportHovered = false;
        try {
            extension_.beginFrame(&runtime_, &context);
            for (const auto& entry : heldKeys_) {
                SDL_Event release{};
                release.key.type = SDL_KEYUP;
                release.key.windowID = logicalWindowId;
                release.key.keysym = entry.second;
                extension_.event(&runtime_, &context, &release);
            }
            for (const auto button : heldButtons_) {
                SDL_Event release{};
                release.button.type = SDL_MOUSEBUTTONUP;
                release.button.windowID = logicalWindowId;
                release.button.button = button;
                release.button.x = pointerX_;
                release.button.y = pointerY_;
                extension_.event(&runtime_, &context, &release);
            }
            extension_.endFrame(&runtime_, &context);
        } catch (const std::exception& error) {
            std::cerr << "[Qt Game Input] " << error.what() << '\n';
        } catch (...) {
            std::cerr << "[Qt Game Input] Project input suspension failed.\n";
        }
        previousContext_ = context;
    }
    heldKeys_.clear();
    heldButtons_.clear();
    pointerKnown_ = false;
    wheelX_ = wheelY_ = 0;
}

} // namespace engine::editor::qt
