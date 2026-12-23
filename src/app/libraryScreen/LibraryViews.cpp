// The Library's Grid and Carousel views (LibraryScreen.h): the tab's games as covers. Drawn in
// the band under the tabs; touch ids as the list's rows (index * 10), so taps work the same.
#include "include/LibraryScreen.h"

#include <algorithm>
#include <cmath>

#include "../../downloads/Downloads.h"
#include "../../art/CoverShape.h"
#include "../../stores/StoreLibrary.h"
#include "../../ui/Components.h"
#include "../../ui/Layout.h"
#include "../../ui/Tokens.h"
#include "../../ui/Type.h"
#include "../../utils/include/Theme.h"
#include "../../utils/include/Touch.h"
#include "../../utils/include/UiUtils.h"

using namespace UiUtils;

namespace {
const std::string kSep = "  \xC2\xB7  ";
}  // namespace

// The line under a cover: the store and whether it's installed, or the console a download is for.
std::string LibraryScreen::itemSubtitle(const Item& item, size_t index) const {
    if (item.st) {
        const Stores::StoreGame& g = *item.st;
        return Stores::StoreName(g.store) + kSep + (g.installed ? "Installed" : "Not installed");
    }
    const Downloads::InstalledGame& g = *item.dl;
    if (isRemoving(g.gameUrl)) return "Removing\xE2\x80\xA6";
    std::string sub = !g.consoleName.empty() ? g.consoleName : g.site;
    if (index < sizes_.size() && sizes_[index] > 0) sub += kSep + Downloads::HumanSize(sizes_[index]);
    return sub;
}

// ---- Grid: covers in rows, scrolled so the focused one shows -------------------------------
void LibraryScreen::renderGrid(SDL_Renderer* r, const SDL_Rect& band, int focusIdx, bool dialogOpen) {
    const ui::LayoutInfo& L = ui::Layout();
    const int M = L.marginX, W = band.w;
    const int gap = ui::space::s4;
    const int avail = W - 2 * M;
    // The card width for the card size (S M L, the setting the other grids use; M is the
    // Library's own width from before), then more columns while a whole card (a tall cover)
    // would not fit in the band.
    const Art::CardSize size = Art::CurrentCardSize();
    const bool portrait = L.cls == ui::SizeClass::Portrait;
    int targetW = size == Art::CardSize::Small ? 120 : size == Art::CardSize::Big ? 210 : 160;
    if (portrait) targetW = size == Art::CardSize::Small ? 110 : size == Art::CardSize::Big ? 200 : 150;
    else if (L.cls == ui::SizeClass::TV) targetW = targetW * 19 / 16;
    const int inset = ui::space::s3;
    gridCols_ = std::max(2, (avail + gap) / (targetW + gap));
    auto heightAt = [&](int cols) { return (avail - gap * (cols - 1)) / cols * 3 / 2 + ui::CardTextHeight(true); };
    while (gridCols_ < 12 && heightAt(gridCols_) > band.h - 2 * inset) ++gridCols_;
    const int cardW = (avail - gap * (gridCols_ - 1)) / gridCols_;
    const int cardH = cardW * 3 / 2 + ui::CardTextHeight(true);
    const int rowStep = cardH + gap;
    const int rows = ((int)games_.size() + gridCols_ - 1) / gridCols_;
    const int contentH = inset * 2 + rows * rowStep - gap;
    maxScroll_ = (float)std::max(0, contentH - band.h);
    if (reveal_ && focusIdx >= 0) {
        const int top = inset + (focusIdx / gridCols_) * rowStep;
        scroll_ = ui::RevealScroll((float)top, (float)cardH, (float)band.h, (float)inset, scroll_, maxScroll_);
        reveal_ = false;
    }
    scroll_ = std::max(0.0f, std::min(scroll_, maxScroll_));
    const int off = (int)scroll_;
    ui::ClipTo(r, band, band);
    for (size_t i = 0; i < games_.size(); ++i) {
        const int col = (int)i % gridCols_, row = (int)i / gridCols_;
        const SDL_Rect box{M + col * (cardW + gap), band.y + inset + row * rowStep - off, cardW, cardH};
        if (box.y + box.h < band.y || box.y > band.y + band.h) continue;
        std::string key;
        SDL_Texture* tex = coverFor(r, games_[i], key);
        const bool whole = box.y >= band.y && box.y + box.h <= band.y + band.h;
        ui::Card(r, box, tex, games_[i].title(), itemSubtitle(games_[i], i), (int)i == focusIdx && !dialogOpen,
                 whole && !dialogOpen ? (int)i * 10 : -1, key);
        if (!whole && !dialogOpen) ui::TouchIn(box, band, (int)i * 10);
    }
    SDL_RenderSetClipRect(r, nullptr);
    if (maxScroll_ > 0) {
        const SDL_Rect track{W - M / 2 - 4, band.y, 8, band.h};
        DrawScrollbar(r, track.x, track.y, track.h, (float)band.h / contentH, scroll_ / maxScroll_);
        Touch::AddScrollbar(track);
    }
}

// ---- Carousel: big covers in a row, the chosen one in the middle; they glide to a new choice --
void LibraryScreen::renderCarousel(SDL_Renderer* r, const SDL_Rect& band, int focusIdx, bool dialogOpen) {
    const ThemeColors& t = Theme::getInstance().colors();
    const ui::LayoutInfo& L = ui::Layout();
    const int W = band.w;
    maxScroll_ = 0;
    if (focusIdx < 0) return;

    // Ease toward the focus: about a fifth of a second for one step, frame-rate independent.
    const Uint32 now = SDL_GetTicks();
    if (carouselAt_ == 0 || std::fabs(carouselPos_ - focusIdx) > 8) carouselPos_ = (float)focusIdx;
    else {
        const float dt = std::min(0.1f, (now - carouselAt_) / 1000.0f);
        carouselPos_ += ((float)focusIdx - carouselPos_) * (1.0f - std::exp(-dt * 14.0f));
        if (std::fabs(carouselPos_ - focusIdx) < 0.002f) carouselPos_ = (float)focusIdx;
    }
    carouselAt_ = now;

    TTF_Font* tf = ui::Font(ui::Style::Title);
    TTF_Font* sf = ui::Font(ui::Style::Body);
    const int textH = TextHeight(tf) + TextHeight(sf) + ui::space::s4;
    // The middle cover: as tall as the band allows under the title, 2:3 (Portrait: most of the
    // width); covers and title centred in the band.
    const bool portrait = L.cls == ui::SizeClass::Portrait;
    const int coverH = std::max(120, std::min(band.h - textH - ui::space::s6 * 2, (int)(W * (portrait ? 1.0f : 0.6f))));
    const int coverW = coverH * 2 / 3;
    const int groupTop = band.y + std::max(ui::space::s5, (band.h - coverH - textH) / 2);
    const int cy = groupTop + coverH / 2;
    const float step = coverW * 0.78f + ui::space::s4;

    // Farthest first, so nearer covers overlap them.
    std::vector<std::pair<float, int>> order;
    for (int i = 0; i < (int)games_.size(); ++i) {
        const float d = i - carouselPos_;
        const float x = W / 2.0f + d * step;
        if (x + coverW < -coverW || x - coverW > W + coverW) continue;
        order.push_back({std::fabs(d), i});
    }
    std::sort(order.begin(), order.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    ui::ClipTo(r, band, band);
    for (const auto& [dist, i] : order) {
        // Smaller and fainter away from the middle; sizes in steps of 5% (the rounded copies are cached by size).
        float scale = std::max(0.5f, 1.0f - 0.2f * std::min(dist, 2.5f));
        scale = std::round(scale * 20.0f) / 20.0f;
        const int w = (int)(coverW * scale), h = (int)(coverH * scale);
        const float d = i - carouselPos_;
        const int x = (int)(W / 2.0f + d * step) - w / 2;
        const SDL_Rect box{band.x + x, cy - h / 2, w, h};
        std::string key;
        SDL_Texture* tex = coverFor(r, games_[i], key);
        const bool centre = i == focusIdx && dist < 0.5f;
        ui::Card(r, box, tex, "", "", centre && !dialogOpen, dialogOpen ? -1 : i * 10, key);
        // The far ones fade into the backdrop.
        const Uint8 fade = (Uint8)std::min(170.0f, dist * 70.0f);
        if (fade > 4) {
            SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
            const SDL_Rect art = ui::CardArtRect(box, false, false, false);
            FillRoundedRect(r, art, ui::CardRadius(art), SDL_Color{t.background.r, t.background.g, t.background.b, fade});
        }
    }
    SDL_RenderSetClipRect(r, nullptr);

    // The chosen game's name and its line, under the covers; "3 of 12" beside it.
    const Item& item = games_[focusIdx];
    int ty = cy + coverH / 2 + ui::space::s4;
    const int textW = W - 2 * L.marginX;
    RenderTextCentered(r, tf, Ellipsize(tf, item.title(), textW), W / 2, ty + TextHeight(tf) / 2, Color(t.textPrimary));
    ty += TextHeight(tf);
    const std::string sub = itemSubtitle(item, (size_t)focusIdx) + kSep + std::to_string(focusIdx + 1) + " of " +
                            std::to_string(games_.size());
    RenderTextCentered(r, sf, Ellipsize(sf, sub, textW), W / 2, ty + TextHeight(sf) / 2, Color(t.textSecondary));
}
