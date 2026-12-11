#pragma once
#include <vector>
#include <functional>
#include <memory>
#include <SDL2/SDL.h>
#include <SDL2/SDL_ttf.h>
#include "../../Screen.h"

class MenuSystem {
private:
    std::vector<std::shared_ptr<Screen>> screenStack;
    SDL_Renderer* renderer;
    TTF_Font* font;
    std::function<void()> openDownloads_;
    std::function<void()> beforePresent_;
    float drawMs_ = 0;
public:
    // What opens the Downloads screen (the header pill, the game page).
    void setOpenDownloads(std::function<void()> open) { openDownloads_ = std::move(open); }
    // Milliseconds the last render() spent drawing (up to, not including, SDL_RenderPresent).
    float lastDrawMs() const { return drawMs_; }
    void setBeforePresent(std::function<void()> f) { beforePresent_ = std::move(f); }
    void setFont(TTF_Font* f) { font = f; }   // fonts are re-opened when the UI scale changes
    void openDownloads() { if (openDownloads_) openDownloads_(); }
    MenuSystem(SDL_Renderer* r, TTF_Font* f);
    void pushScreen(std::shared_ptr<Screen> screen);
    void popScreen();
    void replaceScreen(std::shared_ptr<Screen> screen);
    void render();
    void handleInput(const SDL_Event& e);
    bool isRunning() const;
    SDL_Renderer* getRenderer() const;
    std::shared_ptr<Screen> getCurrentScreen() const {
        if (!screenStack.empty()) return screenStack.back();
        return nullptr;
    }
};