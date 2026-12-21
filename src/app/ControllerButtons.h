#pragma once
#include <SDL2/SDL.h>

// Unified controller button codes
// Map BUTTON_* to SDL_CONTROLLER_BUTTON_* values
// Use these everywhere for controller input
//
// Linux handhelds (Trimui, Knulli) report face buttons by position, so the right-hand
// button, labelled A on a Nintendo-style pad, is SDL's B. Android reports them by
// label (KEYCODE_BUTTON_A is the button marked A), so there A is A: a Retroid in its
// own mode confirms with its A, and an Xbox pad with its A. Linux and Windows desktops (SDL's
// controller database) name buttons after Xbox's by position, so there too the button
// labelled A on an Xbox pad or a Steam Deck is SDL's A.
enum ControllerButton {
#if defined(PLUNDER_PLATFORM_ANDROID) || defined(PLUNDER_PLATFORM_LINUX) || defined(PLUNDER_PLATFORM_WINDOWS)
    BUTTON_A = SDL_CONTROLLER_BUTTON_A,
    BUTTON_B = SDL_CONTROLLER_BUTTON_B,
    BUTTON_X = SDL_CONTROLLER_BUTTON_X,
    BUTTON_Y = SDL_CONTROLLER_BUTTON_Y,
#else
    BUTTON_A = SDL_CONTROLLER_BUTTON_B,
    BUTTON_B = SDL_CONTROLLER_BUTTON_A,
    BUTTON_X = SDL_CONTROLLER_BUTTON_Y,
    BUTTON_Y = SDL_CONTROLLER_BUTTON_X,
#endif
    BUTTON_DPAD_UP = SDL_CONTROLLER_BUTTON_DPAD_UP,
    BUTTON_DPAD_DOWN = SDL_CONTROLLER_BUTTON_DPAD_DOWN,
    BUTTON_DPAD_LEFT = SDL_CONTROLLER_BUTTON_DPAD_LEFT,
    BUTTON_DPAD_RIGHT = SDL_CONTROLLER_BUTTON_DPAD_RIGHT,
    BUTTON_LEFTSHOULDER = SDL_CONTROLLER_BUTTON_LEFTSHOULDER,
    BUTTON_RIGHTSHOULDER = SDL_CONTROLLER_BUTTON_RIGHTSHOULDER,
    BUTTON_GUIDE = SDL_CONTROLLER_BUTTON_GUIDE,   // the Xbox / PlayStation / Home button: opens the menu
    BUTTON_BACK = SDL_CONTROLLER_BUTTON_BACK,     // Select / View; the RP5's Back key (works as B)
    BUTTON_START = SDL_CONTROLLER_BUTTON_START    // Start / Menu: the Library's view (V on a keyboard)
};

// Keyboard -> the same actions as the gamepad: arrows, Enter = A, Esc/Backspace/
// Android Back = B, X/Y, PageUp/PageDown = shoulders, V = Start. Lets Android's Back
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
        case SDLK_v:         button = BUTTON_START; break;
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

// The first connected gamepad (for polling the analog stick); nullptr if none.
inline SDL_GameController* FirstController() {
    for (int i = 0; i < SDL_NumJoysticks(); ++i) {
        if (!SDL_IsGameController(i)) continue;
        if (SDL_GameController* c = SDL_GameControllerFromInstanceID(SDL_JoystickGetDeviceInstanceID(i))) return c;
    }
    return nullptr;
}

// Analog stick Y (-1..1, 0 inside the deadzone) mapped to a scroll speed curve:
// small tilts scroll slowly, full tilt fast.
inline float StickScrollAmount(SDL_GameController* c) {
    if (!c) return 0.0f;
    const int deadzone = 8000;
    int v = SDL_GameControllerGetAxis(c, SDL_CONTROLLER_AXIS_LEFTY);
    if (v > -deadzone && v < deadzone) return 0.0f;
    float mag = (float)((v < 0 ? -v : v) - deadzone) / (float)(32767 - deadzone);
    if (mag > 1.0f) mag = 1.0f;
    return (v < 0 ? -1.0f : 1.0f) * (0.08f + 0.92f * mag * mag);
}
