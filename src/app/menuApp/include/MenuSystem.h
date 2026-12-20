#pragma once
#include <vector>
#include <functional>
#include <memory>
#include <SDL2/SDL.h>
#include <SDL2/SDL_ttf.h>
#include "../../Screen.h"
#include "../../../ui/Menu.h"
#include "../../../ui/TabBar.h"
#include "../../../ui/TopBar.h"
#include "../../../ui/LayoutMath.h"

class MenuSystem {
private:
    std::vector<std::shared_ptr<Screen>> screenStack;
    SDL_Renderer* renderer;
    TTF_Font* font;
    std::function<void()> openDownloads_;
    std::function<void()> beforePresent_;
    float drawMs_ = 0;
    ui::GuideMenu guide_;
    ui::TabBar tabs_;
    ui::TopBar top_;
    ui::NavToken nav_;   // bumped whenever the stack is cleared: older loads are stale
    void openMenuItem(int index);
    // The menu item whose screen is the stack's first above Home (opened from the menu or a tab):
    // its tab stays lit while that screen, or one opened from it, is up.
    int rootItem_ = -1;
    const Screen* rootScreen_ = nullptr;
    int activeTab() const;
    int activeItem() const;
    bool handleTopBarKeys(const SDL_Event& e);   // true: the top bar took the event
    void drawHover(int bar);                      // the pointer's ring (a PC window, mouse in use)   // the menu item whose screen is up (Home at the bottom), or -1
public:
    // What opens the Downloads screen (the header pill, the game page).
    void setOpenDownloads(std::function<void()> open) { openDownloads_ = std::move(open); }
    // Milliseconds the last render() spent drawing (up to, not including, SDL_RenderPresent).
    float lastDrawMs() const { return drawMs_; }
    void setBeforePresent(std::function<void()> f) { beforePresent_ = std::move(f); }
    void setFont(TTF_Font* f) { font = f; }   // fonts are re-opened when the UI scale changes
    // The Guide menu (src/ui/Menu.h): over the current screen, taking all input while open.
    // Choosing an item clears the screen stack to Home, then runs the item's open().
    void toggleMenu() { if (guide_.isOpen()) guide_.close(); else guide_.open(); }
    bool menuOpen() const { return guide_.isOpen(); }
    void setMenuTargets(std::vector<ui::MenuItem> items) { guide_.setItems(std::move(items)); }
    // The portrait tab bar's tabs, each naming one of the menu's items by index (same destinations).
    void setTabTargets(std::vector<ui::TabSpec> tabs) { tabs_.setTabs(std::move(tabs)); }
    // The desktop top bar's tabs and right-hand round buttons (menu items by index), and the menu item
    // its downloads status opens.
    void setTopTargets(std::vector<ui::TabSpec> tabs, std::vector<int> buttons, int statusItem) {
        top_.setTabs(std::move(tabs), std::move(buttons));
        top_.setStatus([this]() { return guide_.status(); }, statusItem);
    }
    void setMenuStatus(std::function<std::string()> status) { guide_.setStatus(std::move(status)); }
    // A tap on something drawn last frame: the menu's items when it is open, else the screen's.
    void handleTap(int id);
    // Home = the bottom of the stack (the start screen).
    // A background load takes navGeneration() when it starts; navStale() says the stack was cleared since.
    unsigned navGeneration() const { return nav_.current(); }
    bool navStale(unsigned captured) const { return nav_.stale(captured); }
    bool atHome() const { return screenStack.size() <= 1; }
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