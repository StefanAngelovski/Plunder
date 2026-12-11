#include "KitGrid.h"
#include <algorithm>
#include <SDL2/SDL_image.h>
#include "Components.h"
#include "Layout.h"
#include "LayoutMath.h"
#include "Type.h"
#include "../app/ControllerButtons.h"
#include "../app/menuApp/include/MenuSystem.h"
#include "../platform/Platform.h"
#include "../utils/include/Theme.h"

using namespace UiUtils;

namespace {
constexpr int kBack = 60, kGridBase = 1000, kRowBase = 500;
const char* kTitles[] = {"Pokémon FireRed", "Hot Wheels: World Race", "Metroid Fusion", "Advance Wars",
                         "Golden Sun: The Lost Age", "Kingdom Two Crowns", "Pocket Quest", "Mega Man Zero"};
}  // namespace

KitGridScreen::KitGridScreen(bool scrolled) : scrolledStart_(scrolled) {
    grid_.onActivate = [this](int i) { opened_ = i; };
    grid_.onNeedMore = [this]() { if (gridCount_ < 120) gridCount_ += 12; };
    grid_.onLeaveUp = [this]() { inRow_ = true; };
    row_.onActivate = [this](int i) { opened_ = 1000 + i; };
    row_.onLeaveDown = [this]() { inRow_ = false; };
}

KitGridScreen::~KitGridScreen() {
    for (SDL_Texture* t : covers_) {
        if (!t) continue;
        ui::ForgetTexture(t);
        SDL_DestroyTexture(t);
    }
}

void KitGridScreen::loadCovers(SDL_Renderer* renderer) {
    coversLoaded_ = true;
    for (int i = 1; i <= 8; ++i)
        covers_.push_back(IMG_LoadTexture(renderer, Platform::AppPath("fixtures/ui/covers/cover" + std::to_string(i) + ".png").c_str()));
}

void KitGridScreen::render(SDL_Renderer* r, TTF_Font*) {
    if (!coversLoaded_) loadCovers(r);
    const ui::LayoutInfo& L = ui::Layout();
    const ThemeColors& t = Theme::getInstance().colors();
    const int W = SCREEN_W, H = SCREEN_H, M = L.marginX;
    const int top = L.headerH, bottom = H - L.footerH;
    ui::Backdrop(r, covers_.empty() ? nullptr : covers_[0], "fixtures/ui/covers/cover1.png");

    const Art::CoverShape shape = Art::CoverShape::Wide;
    const ui::GridMetrics gm = ui::GridFor(W - 2 * M, shape, Art::CardSize::Medium, L.cls);
    // The shelf: three quarters of a grid card wide, the same proportions.
    const int rw = gm.cardW * 3 / 4;
    const Art::GridLayout rl = Art::LayoutForColumns(shape, 1, rw, 0);
    const int lift = 8;   // the Grid and Row keep this much inside their area for the focus lift
    const int rowTop = top, rowH = rl.cardH + 2 * lift;
    row_.layout(SDL_Rect{M - lift, rowTop, W - 2 * M + 2 * lift, rowH}, rw, rl.cardH, gm.gap, 14);
    const int gridTop = rowTop + rowH;
    grid_.layout(SDL_Rect{M - lift, gridTop, W - 2 * M + 2 * lift, std::max(gm.cardH, bottom - gridTop)}, gm, gridCount_);
    if (!started_) {
        started_ = true;
        if (scrolledStart_) grid_.setFocused(std::min(gridCount_ - 1, 4 * gm.columns + 1));
    }

    auto cover = [&](int i) { return covers_[i % covers_.size()]; };
    auto key = [](int i) { return "fixtures/ui/covers/cover" + std::to_string(i % 8 + 1) + ".png"; };
    row_.render(r, [&](int i, SDL_Rect box, bool f) {
        ui::Card(r, box, cover(i + 3), kTitles[(i + 3) % 8], "Recently played", f && inRow_, kRowBase + i, key(i + 3));
    });
    grid_.render(r, [&](int i, SDL_Rect box, bool f) {
        ui::Card(r, box, cover(i), kTitles[i % 8], "Game Boy Advance", f && !inRow_, kGridBase + i, key(i));
    });

    FillVerticalGradient(r, SDL_Rect{0, 0, W, top + 6}, WithAlpha(t.backgroundDark, 235), WithAlpha(t.backgroundDark, 0));
    FillVerticalGradient(r, SDL_Rect{0, bottom - 24, W, H - bottom + 24}, WithAlpha(t.backgroundDark, 0), WithAlpha(t.backgroundDark, 235));
    const int per = grid_.itemsPerScreen();
    const std::string page = "Page " + std::to_string(ui::PageOf(grid_.focused(), per, 1)) + " of " + std::to_string(ui::PageOf(gridCount_ - 1, per, 1));
    const std::string eyebrow = "UI kit \xC2\xB7 grid \xC2\xB7 " + std::to_string(gm.columns) + " columns \xC2\xB7 " + std::to_string(gridCount_) + " cards" +
                                (opened_ >= 0 ? " \xC2\xB7 opened " + std::to_string(opened_ % 1000) : "");
    const SDL_Rect hr = ui::Header(r, eyebrow, "Grid and row", ui::PillWidth(page) + 16, kBack);
    ui::Pill(r, W - M - ui::PillWidth(page), hr.y + hr.h - ui::Kit().pillH, page);
    ui::HintBar(r, {{"DPAD", "Move"}, {"A", "Open"}, {"B", "Back"}});
}

void KitGridScreen::handleInput(const SDL_Event& e, MenuSystem& menuSystem) {
    if (e.type != SDL_CONTROLLERBUTTONDOWN) return;
    if (e.cbutton.button == BUTTON_B) { menuSystem.popScreen(); return; }
    if (inRow_) row_.handle(e); else grid_.handle(e);
}

void KitGridScreen::handleTap(int id, MenuSystem& menuSystem) {
    if (id == kBack) menuSystem.popScreen();
    else if (id >= kGridBase) { inRow_ = false; grid_.setFocused(id - kGridBase); opened_ = id - kGridBase; }
    else if (id >= kRowBase) { inRow_ = true; row_.setFocused(id - kRowBase); opened_ = 1000 + id - kRowBase; }
}

bool KitGridScreen::scrollBy(int dy) { return grid_.scrollBy(dy); }
bool KitGridScreen::dragX(int dx) { return row_.scrollBy(dx); }
