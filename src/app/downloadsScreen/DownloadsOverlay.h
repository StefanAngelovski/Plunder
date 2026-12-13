#pragma once
#include <string>
#include <SDL2/SDL.h>

// Drawn over every screen: the downloads pill (top right, while anything is
// downloading) and a short "Saved: <game>" message when a download finishes.
namespace DownloadsOverlay {
// A pseudo gamepad button: pressing it (tapping the pill) opens the Downloads screen.
constexpr int kOpenDownloadsButton = 200;
void Draw(SDL_Renderer* renderer);
// The screenshot harness: the "Saved" message for `title`, shown until the app quits.
void ShowToastForScreenshot(const std::string& title);
}  // namespace DownloadsOverlay
