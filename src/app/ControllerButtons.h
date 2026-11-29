#pragma once
#include <SDL2/SDL.h>

// Unified controller button codes
// Map BUTTON_* to SDL_CONTROLLER_BUTTON_* values
// Use these everywhere for controller input
enum ControllerButton {
    BUTTON_A = SDL_CONTROLLER_BUTTON_B,
    BUTTON_B = SDL_CONTROLLER_BUTTON_A,
    BUTTON_X = SDL_CONTROLLER_BUTTON_Y,
    BUTTON_Y = SDL_CONTROLLER_BUTTON_X,
    BUTTON_DPAD_UP = SDL_CONTROLLER_BUTTON_DPAD_UP,
    BUTTON_DPAD_DOWN = SDL_CONTROLLER_BUTTON_DPAD_DOWN,
    BUTTON_DPAD_LEFT = SDL_CONTROLLER_BUTTON_DPAD_LEFT,
    BUTTON_DPAD_RIGHT = SDL_CONTROLLER_BUTTON_DPAD_RIGHT,
    BUTTON_LEFTSHOULDER = SDL_CONTROLLER_BUTTON_LEFTSHOULDER,
    BUTTON_RIGHTSHOULDER = SDL_CONTROLLER_BUTTON_RIGHTSHOULDER
};

// Keyboard -> the same actions as the gamepad: arrows, Enter = A, Esc/Backspace/
// Android Back = B, X/Y, PageUp/PageDown = shoulders. Lets Android's Back
// gesture, keyboards and adb-injected keys drive the app. Returns false for
// keys that have no gamepad equivalent.
inline bool KeyToControllerEvent(const SDL_Event& in, SDL_Event& out) {
    if ((in.type != SDL_KEYDOWN && in.type != SDL_KEYUP) || in.key.repeat) return false;
    int button;
    switch (in.key.keysym.sym) {
        case SDLK_UP:        button = BUTTON_DPAD_UP; break;
        case SDLK_DOWN:      button = BUTTON_DPAD_DOWN; break;
        case SDLK_LEFT:      button = BUTTON_DPAD_LEFT; break;
        case SDLK_RIGHT:     button = BUTTON_DPAD_RIGHT; break;
        case SDLK_RETURN: case SDLK_KP_ENTER: case SDLK_SPACE: button = BUTTON_A; break;
        case SDLK_ESCAPE: case SDLK_BACKSPACE: case SDLK_AC_BACK: button = BUTTON_B; break;
        case SDLK_x:         button = BUTTON_X; break;
        case SDLK_y:         button = BUTTON_Y; break;
        case SDLK_PAGEUP:    button = BUTTON_LEFTSHOULDER; break;
        case SDLK_PAGEDOWN:  button = BUTTON_RIGHTSHOULDER; break;
        default: return false;
    }
    SDL_zero(out);
    out.type = in.type == SDL_KEYDOWN ? SDL_CONTROLLERBUTTONDOWN : SDL_CONTROLLERBUTTONUP;
    out.cbutton.type = out.type;
    out.cbutton.timestamp = in.key.timestamp;
    out.cbutton.button = (Uint8)button;
    out.cbutton.state = in.type == SDL_KEYDOWN ? SDL_PRESSED : SDL_RELEASED;
    return true;
}
