#include "../InlineTrailer.h"
#include "include/MenuSystem.h"
#include "../../utils/include/Touch.h"
#include "../ControllerButtons.h"
#include "../screenListing/include/OnscreenKeyboard.h"
#include "../downloadsScreen/DownloadsOverlay.h"
#include "../globalSearch/include/GlobalSearchController.h"

// The tab bar's and the Guide menu's taps are checked before the screen's: their ids sit above
// every screen's range and below the keyboard's (see ui::kChromeTapBase; ListScreen.cpp checks its own).
static_assert(GlobalSearchController::kTapBase + 1000000 <= ui::kChromeTapBase, "touch id ranges meet");
static_assert(ui::TabBar::kTouchTab + 100 <= KeyboardMath::kTapKeys, "touch id ranges meet");
static_assert(ui::TopBar::kTouchStatus < ui::TabBar::kTouchTab + 100, "the top bar's ids stay in the chrome's range");
static_assert(ui::GuideMenu::kTouchScrim - 1 >= ui::kChromeTapBase, "the Guide menu's panel id is in the chrome's range");

MenuSystem::MenuSystem(SDL_Renderer* r, TTF_Font* f) : renderer(r), font(f) {}
void MenuSystem::pushScreen(std::shared_ptr<Screen> screen) { screenStack.push_back(screen); }
void MenuSystem::popScreen() { if (screenStack.size() > 1) screenStack.pop_back(); }
void MenuSystem::replaceScreen(std::shared_ptr<Screen> screen) { if (!screenStack.empty()) screenStack.pop_back(); screenStack.push_back(screen); }
void MenuSystem::render() {
    const Uint32 t0 = SDL_GetTicks();
    Touch::BeginFrame();
    // A PC window in landscape: the screen draws below the top bar (SCREEN_H is already the room
    // under it; the viewport and Touch's origin move it down), then the bar and the menu use the
    // whole window.
    const int bar = ui::TopBarHeight();
    SDL_Rect whole{0, 0, 0, 0};
    if (bar > 0) {
        SDL_RenderGetViewport(renderer, &whole);
        const SDL_Rect below{whole.x, whole.y + bar, whole.w, whole.h - bar};
        SDL_RenderSetViewport(renderer, &below);
        Touch::SetOriginY(bar);
    }
    if (!screenStack.empty()) screenStack.back()->render(renderer, font);
    DownloadsOverlay::Draw(renderer);
    const int screenW = UiUtils::SCREEN_W, screenH = UiUtils::SCREEN_H;
    if (bar > 0) {
        SDL_RenderSetClipRect(renderer, nullptr);
        SDL_RenderSetViewport(renderer, &whole);
        Touch::SetOriginY(0);
        UiUtils::SetScreenSize(screenW, screenH + bar);
        top_.draw(renderer, guide_.items(), activeItem());
    }
    tabs_.draw(renderer, guide_.items(), activeTab());   // draws nothing unless portrait without a controller
    if (guide_.isOpen()) guide_.draw(renderer);
    if (bar > 0) UiUtils::SetScreenSize(screenW, screenH);
    OnscreenKeyboard::EndFrame();
    InlineTrailer::EndFrame(guide_.isOpen());   // the card's trailer: new request shows, none hides
    drawMs_ = (float)(SDL_GetTicks() - t0);   // drawing only: no vsync wait, no screenshot save
    if (beforePresent_) beforePresent_();   // the screenshot harness reads the finished frame here
    SDL_RenderPresent(renderer);
}
void MenuSystem::openMenuItem(int index) {
    // No item chosen (a D-pad move, a tap on the panel): the menu stays as it is.
    if (index < 0 || index >= (int)guide_.items().size()) return;
    guide_.close();
    nav_.bump();   // loads still running belong to the screens being dropped
    if (screenStack.size() > 1) screenStack.resize(1);   // back to Home
    auto open = guide_.items()[index].open;   // copied: the item may rebuild the menu
    if (open) open();
    rootItem_ = index;
    rootScreen_ = screenStack.size() > 1 ? screenStack[1].get() : nullptr;
}
int MenuSystem::activeItem() const {
    if (atHome()) return 0;
    if (!rootScreen_ || screenStack[1].get() != rootScreen_) return -1;   // reached some other way (a Home card)
    return rootItem_;
}
int MenuSystem::activeTab() const {
    if (atHome()) return 0;
    if (!rootScreen_ || screenStack[1].get() != rootScreen_) return -1;   // reached some other way (a Home card)
    const auto& tabs = tabs_.tabs();
    for (int i = 0; i < (int)tabs.size(); ++i)
        if (tabs[i].menuIndex == rootItem_) return i;
    return -1;
}
void MenuSystem::handleTap(int id) {
    if (OnscreenKeyboard::HandleTap(id)) return;   // a key of the keyboard on screen
    if (guide_.isOpen()) { openMenuItem(guide_.handleTap(id)); return; }
    const int tab = tabs_.handleTap(id);
    if (tab >= 0) { openMenuItem(tab); return; }
    const int top = top_.handleTap(id);
    if (top >= 0) { openMenuItem(top); return; }
    if (!screenStack.empty()) screenStack.back()->handleTap(id, *this);
}
void MenuSystem::handleInput(const SDL_Event& e) {
    if (guide_.isOpen()) {   // the menu takes everything while it is open
        if (e.type == SDL_CONTROLLERBUTTONDOWN) openMenuItem(guide_.handleButton(e.cbutton.button));
        return;
    }
    if (e.type == SDL_CONTROLLERBUTTONDOWN || e.type == SDL_CONTROLLERBUTTONUP) {
        if (e.cbutton.button == DownloadsOverlay::kOpenDownloadsButton) {   // the downloads pill was tapped
            if (e.type == SDL_CONTROLLERBUTTONDOWN) openDownloads();
            return;
        }
    }
    if (!screenStack.empty()) screenStack.back()->handleInput(e, *this);
}
bool MenuSystem::isRunning() const { return !screenStack.empty(); }
SDL_Renderer* MenuSystem::getRenderer() const { return renderer; }