#pragma once

#include <SDL.h>

#include <array>
#include <cstddef>

namespace onengine {

// Lightweight keyboard input tracker built on SDL scancodes.
class InputState {
public:
    static constexpr std::size_t kKeyCount = SDL_NUM_SCANCODES;

    // Clears per-frame edge states (pressed/released). Call before polling events.
    void beginFrame() {
        justPressed_.fill(false);
        justReleased_.fill(false);
    }

    // Updates state from an SDL event. Ignores OS key-repeat events for edge flags.
    void handleEvent(const SDL_Event& e) {
        if (e.type == SDL_KEYDOWN) {
            const auto code = static_cast<std::size_t>(e.key.keysym.scancode);
            if (code < kKeyCount && !e.key.repeat) {
                if (!held_[code]) {
                    justPressed_[code] = true;
                }
                held_[code] = true;
            }
        } else if (e.type == SDL_KEYUP) {
            const auto code = static_cast<std::size_t>(e.key.keysym.scancode);
            if (code < kKeyCount) {
                if (held_[code]) {
                    justReleased_[code] = true;
                }
                held_[code] = false;
            }
        }
    }

    bool isDown(SDL_Scancode key) const {
        const auto code = static_cast<std::size_t>(key);
        return code < kKeyCount && held_[code];
    }

    bool wasPressed(SDL_Scancode key) const {
        const auto code = static_cast<std::size_t>(key);
        return code < kKeyCount && justPressed_[code];
    }

    bool wasReleased(SDL_Scancode key) const {
        const auto code = static_cast<std::size_t>(key);
        return code < kKeyCount && justReleased_[code];
    }

    void reset() {
        held_.fill(false);
        justPressed_.fill(false);
        justReleased_.fill(false);
    }

private:
    std::array<bool, kKeyCount> held_{};
    std::array<bool, kKeyCount> justPressed_{};
    std::array<bool, kKeyCount> justReleased_{};
};

}  // namespace onengine
