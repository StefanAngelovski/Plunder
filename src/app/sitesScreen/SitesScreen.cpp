#include "SitesScreen.h"
#include <algorithm>
#include "../ControllerButtons.h"
#include "../menuApp/include/MenuSystem.h"
#include "../../ui/Components.h"
#include "../../ui/Layout.h"
#include "../../ui/Tokens.h"
#include "../../ui/Type.h"
#include "../../scraper/Sites.h"
#include "../../utils/include/ImageLoader.h"
#include "../../utils/include/Theme.h"

using namespace UiUtils;

namespace {
constexpr int kTapBack = 60, kTapAll = 10, kTapSite = 1000;
constexpr const char* kAllLogo = "images/mainmenu/romsites.png";
const ThemeColors& T() { return Theme::getInstance().colors(); }
SDL_Color lo() { return Mix(T().textSecondary, T().textPrimary, 0.45f); }
}  // namespace

SitesScreen::SitesScreen(Info info, std::function<void()> openAll, std::function<void(size_t)> openSite)
    : info_(std::move(info)), openAll_(std::move(openAll)), openSite_(std::move(openSite)) {
    hero_.onActivate = [this](int) { if (openAll_) openAll_(); };
    hero_.onLeaveDown = [this]() { if (!info_.sites.empty()) inGrid_ = true; };
    grid_.onActivate = [this](int i) { if (openSite_) openSite_((size_t)i); };
    grid_.onLeaveUp = [this]() { inGrid_ = false; };
}

SitesScreen::~SitesScreen() {
    for (auto& kv : logos_) if (kv.second) SDL_DestroyTexture(kv.second);
}

SDL_Texture* SitesScreen::logo(SDL_Renderer* r, const std::string& path) {
    auto it = logos_.find(path);
    if (it != logos_.end()) return it->second;
    SDL_Texture* tex = nullptr;
    if (!path.empty())
        if (SDL_Surface* s = ImageLoader::Load(path)) {
            tex = SDL_CreateTextureFromSurface(r, s);
            SDL_FreeSurface(s);
            if (tex) SDL_SetTextureBlendMode(tex, SDL_BLENDMODE_BLEND);
        }
    logos_[path] = tex;
    return tex;
}

// `tex` fitted whole inside box (centred, `alpha`).
static void drawFitted(SDL_Renderer* r, SDL_Texture* tex, SDL_Rect box, Uint8 alpha) {
    int tw = 0, th = 0;
    SDL_QueryTexture(tex, nullptr, nullptr, &tw, &th);
    if (tw <= 0 || th <= 0) return;
    const float s = std::min((float)box.w / tw, (float)box.h / th);
    const SDL_Rect dst{box.x + (box.w - (int)(tw * s)) / 2, box.y + (box.h - (int)(th * s)) / 2, (int)(tw * s), (int)(th * s)};
    SDL_SetTextureAlphaMod(tex, alpha);
    SDL_RenderCopy(r, tex, nullptr, &dst);
    SDL_SetTextureAlphaMod(tex, 255);
}

void SitesScreen::drawHero(SDL_Renderer* r, SDL_Rect box, bool focused) {
    const ui::LayoutInfo& L = ui::Layout();
    const SDL_Rect c = ui::Tile(r, box, focused, kTapAll);
    const int pad = c.h * 28 / 150;
    // The All Sites picture, faded, at the right.
    const int logoH = c.h * 4 / 5;
    int textRight = c.x + c.w - pad;
    if (SDL_Texture* t = L.cls == ui::SizeClass::Portrait ? nullptr : logo(r, kAllLogo)) {   // no room on a phone
        const SDL_Rect lb{c.x + c.w - pad - logoH, c.y + (c.h - logoH) / 2, logoH, logoH};
        drawFitted(r, t, lb, 110);
        textRight = lb.x - pad;
    }
    const int w = std::max(0, textRight - (c.x + pad));
    TTF_Font* tf = ui::Font(ui::Style::Heading, Weight::ExtraBold);
    TTF_Font* bf = ui::Font(ui::Style::Body);
    std::vector<std::string> chips;
    if (info_.allConsoles > 0) chips.push_back(SitesModel::ConsolesText(info_.allConsoles));
    if (info_.allGames > 0) chips.push_back(SitesModel::GamesText(info_.allGames));
    const int th = TextHeight(tf), bh = TextHeight(bf), g = c.h * 8 / 150, chipH = ui::Kit().chipH;
    const bool withChips = !chips.empty() && th + g + bh + g + chipH <= c.h - 2 * (pad / 2);
    const int total = th + g + bh + (withChips ? g + chipH : 0);
    int y = c.y + (c.h - total) / 2;
    DrawText(r, tf, Ellipsize(tf, "All Sites", w), c.x + pad, y, T().textPrimary);
    y += th + g;
    DrawText(r, bf, Ellipsize(bf, "Every game once, A to Z, from every site", w), c.x + pad, y, WithAlpha(T().textPrimary, 200));
    y += bh + g;
    if (withChips) {
        int x = c.x + pad;
        for (const auto& s : chips) {
            if (x + ui::ChipWidth(s) > c.x + pad + w) break;
            x += ui::Chip(r, x, y, s).w + 8;
        }
    }
}

void SitesScreen::drawSite(SDL_Renderer* r, int index, SDL_Rect box, bool focused) {
    const Site& s = info_.sites[index];
    const SDL_Rect c = ui::Tile(r, box, focused, kTapSite + index);
    const int pad = c.h * 18 / 118;
    const int lw = c.h * 64 / 118, lh = c.h * 52 / 118;
    const SDL_Rect lb{c.x + pad, c.y + (c.h - lh) / 2, lw, lh};
    FillRoundedRect(r, lb, ui::radius::md, WithAlpha(T().textPrimary, 20));
    if (SDL_Texture* t = logo(r, s.logoPath)) drawFitted(r, t, SDL_Rect{lb.x + 4, lb.y + 4, lb.w - 8, lb.h - 8}, 255);
    const int tx = lb.x + lb.w + pad * 9 / 10, tw = std::max(0, c.x + c.w - pad - tx);
    TTF_Font* nf = ui::Font(ui::Style::Body, Weight::Bold);
    TTF_Font* sf = ui::Font(ui::Style::Caption);
    const int nh = TextHeight(nf), sh = TextHeight(sf), g = 4;
    const int y = c.y + (c.h - nh - g - sh) / 2;
    DrawText(r, nf, Ellipsize(nf, s.id, tw), tx, y, T().textPrimary);
    DrawText(r, sf, Ellipsize(sf, s.line, tw), tx, y + nh + g, lo());
}

void SitesScreen::render(SDL_Renderer* r, TTF_Font*) {
    const ui::LayoutInfo& L = ui::Layout();
    const int W = SCREEN_W, H = SCREEN_H, M = L.marginX, lift = ui::kGridLift;
    ui::Backdrop(r, nullptr);
    const SDL_Rect hr = ui::Header(r, SitesModel::SitesEyebrow(info_.sites.size(), info_.allGames), "Rom Sites", 0, kTapBack);

    const SitesModel::SitesMetrics sm = SitesModel::SitesLayoutFor(W - 2 * M, L.cls);
    const int heroTop = hr.y + hr.h + L.gap / 2;
    hero_.layout(SDL_Rect{M - lift, heroTop, W - 2 * M + 2 * lift, sm.heroH + 2 * lift}, W - 2 * M, sm.heroH, 0, 1);
    hero_.render(r, [&](int, SDL_Rect box, bool f) { drawHero(r, box, f && !inGrid_); });

    const int gridTop = heroTop + sm.heroH + 2 * lift;
    // A site this build lacks (Windows: FitGirl) is named under the cards, with why.
    static const std::string missing = Sites::MissingSitesNote();
    TTF_Font* nf = ui::Font(ui::Style::Caption);
    const int noteH = missing.empty() || !nf ? 0 : TextHeight(nf) + L.gap / 2;
    const int bottom = H - L.footerH - noteH;
    grid_.layout(SDL_Rect{M - lift, gridTop, W - 2 * M + 2 * lift, std::max(sm.grid.cardH, bottom - gridTop)}, sm.grid,
                 (int)info_.sites.size());
    grid_.render(r, [&](int i, SDL_Rect box, bool f) { drawSite(r, i, box, f && inGrid_); });
    if (noteH) DrawText(r, nf, Ellipsize(nf, missing, W - 2 * M), M, bottom + L.gap / 4, lo());

    ui::HintBar(r, {{"A", "Open"}, {"B", "Back"}});
}

void SitesScreen::handleInput(const SDL_Event& e, MenuSystem& menuSystem) {
    if (e.type != SDL_CONTROLLERBUTTONDOWN) return;
    if (e.cbutton.button == BUTTON_B) { menuSystem.popScreen(); return; }
    if (inGrid_) grid_.handle(e); else hero_.handle(e);
}

void SitesScreen::handleTap(int id, MenuSystem& menuSystem) {
    if (id == kTapBack) { menuSystem.popScreen(); return; }
    if (id == kTapAll) { inGrid_ = false; if (openAll_) openAll_(); return; }
    const int i = id - kTapSite;
    if (i < 0 || i >= (int)info_.sites.size()) return;
    inGrid_ = true;
    grid_.setFocused(i);
    if (openSite_) openSite_((size_t)i);
}

bool SitesScreen::scrollBy(int dy) { return grid_.scrollBy(dy); }
