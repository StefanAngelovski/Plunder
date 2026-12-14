#include "WebPointer.h"

#include <SDL2/SDL_gamecontroller.h>
#include <algorithm>
#include <cmath>

namespace WebPointer {

Action ForButton(Mode mode, int b) {
    switch (mode) {
        case Mode::Page:
            if (b == SDL_CONTROLLER_BUTTON_A) return Action::Click;
            if (b == SDL_CONTROLLER_BUTTON_B) return Action::Back;
            if (b == SDL_CONTROLLER_BUTTON_START) return Action::Close;
            return Action::None;
        case Mode::Trailer:
            if (b == SDL_CONTROLLER_BUTTON_A) return Action::PlayPause;
            if (b == SDL_CONTROLLER_BUTTON_Y) return Action::Mute;
            if (b == SDL_CONTROLLER_BUTTON_B) return Action::Close;
            return Action::None;
        case Mode::Stage:
            if (b == SDL_CONTROLLER_BUTTON_Y) return Action::Mute;
            if (b == SDL_CONTROLLER_BUTTON_B) return Action::Close;
            return Action::None;
    }
    return Action::None;
}

namespace {
// The stick's speed factor: 0 in the dead zone, then the push squared (keeping its sign).
float curve(float v, float deadZone) {
    if (std::fabs(v) < deadZone) return 0.0f;
    v = std::max(-1.0f, std::min(1.0f, v));
    return v * std::fabs(v);
}
}  // namespace

Pointer Move(Pointer p, float stickX, float stickY, float dpadX, float dpadY, float dt, int w, int h) {
    constexpr float kStick = 1400.0f, kDpad = 500.0f, kDead = 0.15f;
    p.x += (curve(stickX, kDead) * kStick + dpadX * kDpad) * dt;
    p.y += (curve(stickY, kDead) * kStick + dpadY * kDpad) * dt;
    p.x = std::max(0.0f, std::min(p.x, (float)std::max(0, w - 1)));
    p.y = std::max(0.0f, std::min(p.y, (float)std::max(0, h - 1)));
    return p;
}

float ScrollPixels(float rightStickY, float dt) {
    if (std::fabs(rightStickY) < 0.2f) return 0.0f;
    return std::max(-1.0f, std::min(1.0f, rightStickY)) * 1600.0f * dt;
}

}  // namespace WebPointer
