#include "../InlineTrailer.h"
#include "include/MenuSystem.h"
#include "../../utils/include/Touch.h"
#include "../ControllerButtons.h"
#include "../screenListing/include/OnscreenKeyboard.h"
#include "../downloadsScreen/DownloadsOverlay.h"
#include "../globalSearch/include/GlobalSearchController.h"
#include "../../ui/Layout.h"
#include "../../platform/Platform.h"
#include "../../ui/Tokens.h"
#include "../../utils/include/Theme.h"
#include "../../utils/include/UiUtils.h"
#include <algorithm>

// The tab bar's and the Guide menu's taps are checked before the screen's: their ids sit above
// every screen's range and below the keyboard's (see ui::kChromeTapBase; ListScreen.cpp checks its own).
static_assert(GlobalSearchController::kTapBase + 1000000 <= ui::kChromeTapBase, "touch id ranges meet");
static_assert(ui::TabBar::kTouchTab + 100 <= KeyboardMath::kTapKeys, "touch id ranges meet");
static_assert(ui::TopBar::kTouchClose < ui::TabBar::kTouchTab + 100, "the top bar's ids stay in the chrome's range");
static_assert(ui::GuideMenu::kTouchScrim - 1 >= ui::kChromeTapBase, "the Guide menu's panel id is in the chrome's range");

MenuSystem::MenuSystem(SDL_Renderer* r, TTF_Font* f) : renderer(r), font(f) {}
void MenuSystem::pushScreen(std::shared_ptr<Screen> screen) { screenStack.push_back(screen); }
void MenuSystem::popScreen() { if (screenStack.size() > 1) screenStack.pop_back(); }
void MenuSystem::replaceScreen(std::shared_ptr<Screen> screen) { if (!screenStack.empty()) screenStack.pop_back(); screenStack.push_back(screen); }
namespace {
// The mouse in window units (the whole window's viewport), or false when it is outside.
bool mouseInWindow(SDL_Renderer* r, const SDL_Rect& window, SDL_Point& at) {
    if (!SDL_GetMouseFocus()) return false;
    int mx = 0, my = 0;
    SDL_GetMouseState(&mx, &my);
    float sx = 1, sy = 1;
    SDL_RenderGetScale(r, &sx, &sy);
    at = {(int)(mx / std::max(0.01f, sx)) - window.x, (int)(my / std::max(0.01f, sy)) - window.y};
    return true;
}

void setHandCursor(bool hand) {
    static SDL_Cursor* handCursor = SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_HAND);
    static SDL_Cursor* arrow = SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_ARROW);
    static bool shown = false;
    if (hand == shown || !handCursor || !arrow) return;
    SDL_SetCursor(hand ? handCursor : arrow);
    shown = hand;
}
}  // namespace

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
    // The bar has the keyboard's focus (a mouse takes over from it): the screen shows none.
    if (top_.focused() && (UiUtils::TouchMode() || bar <= 0)) top_.blur();
    const bool screenFocusHidden = top_.focused();
    if (screenFocusHidden) UiUtils::SetTouchMode(true);
    if (!screenStack.empty()) screenStack.back()->render(renderer, font);
    DownloadsOverlay::Draw(renderer);
    if (screenFocusHidden) UiUtils::SetTouchMode(false);
    drawHover(bar);
    const int screenW = UiUtils::SCREEN_W, screenH = UiUtils::SCREEN_H;
    if (bar > 0) {
        SDL_RenderSetClipRect(renderer, nullptr);
        SDL_RenderSetViewport(renderer, &whole);
        Touch::SetOriginY(0);
        UiUtils::SetScreenSize(screenW, screenH + bar);
        top_.draw(renderer, guide_.items(), activeItem());
    }
    // Windows: no top bar, the system frame moves the window; the menu open over the bar, nothing in
    // it moves the window (its items take the clicks).
    if (bar <= 0) Platform::SetTitleBar(0, {});
    else if (guide_.isOpen()) Platform::SetTitleBar(1 << 20, {SDL_Rect{0, 0, 1 << 20, 1 << 20}});
    tabs_.draw(renderer, guide_.items(), activeTab());   // draws nothing unless portrait without a controller
    if (guide_.isOpen()) guide_.draw(renderer);
    if (bar > 0) UiUtils::SetScreenSize(screenW, screenH);
    if (ui::Layout().desktop) {   // the pointer: a hand over anything clickable
        SDL_Rect viewport{0, 0, 0, 0}, hit{0, 0, 0, 0};
        SDL_RenderGetViewport(renderer, &viewport);
        SDL_Point at{0, 0};
        setHandCursor(UiUtils::TouchMode() && mouseInWindow(renderer, viewport, at) && Touch::HoverAt(at.x, at.y, hit));
    }
    OnscreenKeyboard::EndFrame();
    InlineTrailer::EndFrame(guide_.isOpen());   // the card's trailer: new request shows, none hides
    drawMs_ = (float)(SDL_GetTicks() - t0);   // drawing only: no vsync wait, no screenshot save
    if (beforePresent_) beforePresent_();   // the screenshot harness reads the finished frame here
    SDL_RenderPresent(renderer);
}

// A PC window with the mouse in use: what the pointer is over lights up (a soft fill and an
// accent outline), the way the keyboard's focus does, and the pointer turns into a hand. Only for
// the screen's own targets (the top bar lights its own); not for big areas (a whole-page tap).
void MenuSystem::drawHover(int bar) {
    if (!ui::Layout().desktop) return;
    SDL_Rect hit{0, 0, 0, 0}, viewport{0, 0, 0, 0};
    SDL_RenderGetViewport(renderer, &viewport);
    SDL_Point at{0, 0};
    const bool over = !guide_.isOpen() && UiUtils::TouchMode() && mouseInWindow(renderer, SDL_Rect{viewport.x, viewport.y - bar, 0, 0}, at) &&
                      Touch::HoverAt(at.x, at.y, hit);
    const long area = (long)hit.w * hit.h, screen = (long)UiUtils::SCREEN_W * std::max(1, UiUtils::SCREEN_H);
    if (!over || area * 100 > screen * 35) return;
    SDL_Rect r{hit.x, hit.y - bar, hit.w, hit.h};
    const SDL_Color accent = Theme::getInstance().colors().accentPrimary;
    const int rad = std::min(ui::radius::md, r.h / 2);
    UiUtils::FillRoundedRect(renderer, r, rad, SDL_Color{255, 255, 255, 18});
    const SDL_Rect ring{r.x - 2, r.y - 2, r.w + 4, r.h + 4};
    UiUtils::StrokeRoundedRect(renderer, ring, rad + 2, 2, UiUtils::WithAlpha(accent, 200));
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
    if (top_.handleWindowTap(id)) return;   // Windows: minimise, maximise, close
    const int top = top_.handleTap(id);
    if (top >= 0) { openMenuItem(top); return; }
    if (!screenStack.empty()) screenStack.back()->handleTap(id, *this);
}
// The top bar with the keyboard / D-pad: Up from a screen's top row goes into it, Left / Right
// move along it, A opens, Down or B come back to the screen.
bool MenuSystem::handleTopBarKeys(const SDL_Event& e) {
    if (e.type != SDL_CONTROLLERBUTTONDOWN && e.type != SDL_CONTROLLERBUTTONUP) return false;
    if (ui::TopBarHeight() <= 0 || screenStack.empty()) { top_.blur(); return false; }
    const int b = e.cbutton.button;
    if (!top_.focused()) {
        if (e.type != SDL_CONTROLLERBUTTONDOWN || b != BUTTON_DPAD_UP || !screenStack.back()->atTopEdge()) return false;
        top_.focus(activeItem());
        return true;
    }
    if (b == BUTTON_GUIDE) { top_.blur(); return false; }   // the menu opens as usual
    if (e.type != SDL_CONTROLLERBUTTONDOWN) return true;    // the bar has the keys
    if (b == BUTTON_DPAD_LEFT) top_.step(-1);
    else if (b == BUTTON_DPAD_RIGHT) top_.step(1);
    else if (b == BUTTON_DPAD_DOWN || b == BUTTON_B) top_.blur();
    else if (b == BUTTON_A) {
        const int item = top_.focusedItem();
        top_.blur();
        openMenuItem(item);
    }
    return true;
}

void MenuSystem::handleInput(const SDL_Event& e) {
    if (guide_.isOpen()) {   // the menu takes everything while it is open
        if (e.type == SDL_CONTROLLERBUTTONDOWN) openMenuItem(guide_.handleButton(e.cbutton.button));
        return;
    }
    if (handleTopBarKeys(e)) return;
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