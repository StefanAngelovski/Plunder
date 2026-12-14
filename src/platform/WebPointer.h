#pragma once

// The Linux browser's controller handling (LinuxWeb): an on-screen pointer moved by the left
// stick or D-pad, and what each button does on each kind of page. Pure.
namespace WebPointer {

// A check or other web page; a full-screen trailer; the download screen.
enum class Mode { Page, Trailer, Stage };
enum class Action { None, Click, Back, Close, PlayPause, Mute };

// What an SDL controller button (SDL_CONTROLLER_BUTTON_*, by position: A is the south button)
// does. Page: A clicks at the pointer, B goes back (closes at the first page), Start closes.
// Trailer: A play / pause, Y mute, B closes. Download screen: Y mute, B closes.
Action ForButton(Mode mode, int sdlButton);

struct Pointer { float x, y; };

// The pointer after dtSeconds: stick axes -1..1 (dead zone 0.15, speed 1400 px/s x the push
// squared, so small pushes aim finely), D-pad -1/0/1 at 500 px/s; kept inside w x h.
Pointer Move(Pointer p, float stickX, float stickY, float dpadX, float dpadY, float dtSeconds, int w, int h);

// Pixels to scroll after dtSeconds with the right stick at rightStickY (-1..1, dead zone 0.2,
// 1600 px/s; positive = down).
float ScrollPixels(float rightStickY, float dtSeconds);

}  // namespace WebPointer
