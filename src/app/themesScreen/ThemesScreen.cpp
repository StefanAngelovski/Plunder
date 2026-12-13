// Settings -> Theme (see include/ThemesScreen.h), on the UI kit. The rows scroll inside the band
// above ui::Layout().footerH (R17): clipped to it, touch only on their visible part.
#include "include/ThemesScreen.h"

#include <algorithm>
#include <cstdio>
#include <iostream>
#include <json-c/json.h>
#include <sys/stat.h>

#include "../ControllerButtons.h"
#include "../menuApp/include/MenuSystem.h"
#include "../../platform/Platform.h"
#include "../../ui/Components.h"
#include "../../ui/Layout.h"
#include "../../ui/Tokens.h"
#include "../../ui/Type.h"
#include "../../utils/include/Theme.h"
#include "../../utils/include/Touch.h"
#include "../../utils/include/UiUtils.h"

using namespace UiUtils;

namespace {
constexpr int kTapBack = 100, kTapRow = 1000;   // row i: kTapRow + i

void clipTo(SDL_Renderer* r, SDL_Rect want, const SDL_Rect& band) {
    SDL_Rect both;
    if (!SDL_IntersectRect(&want, &band, &both)) both = SDL_Rect{want.x, want.y, 0, 0};
    SDL_RenderSetClipRect(r, &both);
}
void touchIn(const SDL_Rect& rect, const SDL_Rect& band, int id) {
    SDL_Rect both;
    if (SDL_IntersectRect(&rect, &band, &both)) Touch::AddItem(both, id);
}
}  // namespace

ThemesScreen::ThemesScreen(std::function<void()> onBack) : onBack_(std::move(onBack)) {
    themes_ = {
        {"default", ThemeName("default"), "Teal on deep green"},
        {"dark", ThemeName("dark"), "Indigo on near black"},
        {"wasp", ThemeName("wasp"), "Yellow on warm black"},
        {"ocean", ThemeName("ocean"), "Sky blue on navy"},
        {"sunset", ThemeName("sunset"), "Orange on plum"},
    };
    const std::string current = Theme::getInstance().getCurrentThemeId();
    for (size_t i = 0; i < themes_.size(); ++i) if (themes_[i].id == current) focus_ = (int)i;
}

std::string ThemesScreen::ThemeName(const std::string& id) {
    if (id == "dark") return "Dark";
    if (id == "wasp") return "Wasp";
    if (id == "ocean") return "Ocean";
    if (id == "sunset") return "Sunset";
    return "Plunder";
}

void ThemesScreen::apply(int i) {
    if (i < 0 || i >= (int)themes_.size()) return;
    focus_ = i;
    if (themes_[i].id == Theme::getInstance().getCurrentThemeId()) return;
    setCurrentTheme(themes_[i].id);
    Theme::getInstance().loadTheme(themes_[i].id);   // at once (the accent stays over it)
}

void ThemesScreen::back(MenuSystem& menuSystem) {
    if (onBack_) onBack_();
    else menuSystem.popScreen();
}

bool ThemesScreen::scrollBy(int dyPixels) {
    scroll_ = std::max(0.0f, std::min(maxScroll_, scroll_ - dyPixels));
    return true;
}

bool ThemesScreen::scrollToFraction(float fraction) {
    scroll_ = std::max(0.0f, std::min(maxScroll_, fraction * maxScroll_));
    return true;
}

void ThemesScreen::handleTap(int id, MenuSystem& menuSystem) {
    if (id == kTapBack) { back(menuSystem); return; }
    if (id >= kTapRow && id < kTapRow + (int)themes_.size()) {
        apply(id - kTapRow);
        reveal_ = true;
    }
}

void ThemesScreen::handleInput(const SDL_Event& e, MenuSystem& menuSystem) {
    if (e.type != SDL_CONTROLLERBUTTONDOWN) return;
    const int n = (int)themes_.size();
    switch (e.cbutton.button) {
        case BUTTON_B: back(menuSystem); return;
        case BUTTON_DPAD_DOWN: focus_ = std::min(n - 1, focus_ + 1); reveal_ = true; break;
        case BUTTON_DPAD_UP: focus_ = std::max(0, focus_ - 1); reveal_ = true; break;
        case BUTTON_A: apply(focus_); break;
        default: break;
    }
}

void ThemesScreen::render(SDL_Renderer* r, TTF_Font*) {
    const ui::LayoutInfo& L = ui::Layout();
    const ui::KitMetrics& kit = ui::Kit();
    const int W = SCREEN_W, H = SCREEN_H, M = L.marginX;
    if ((int)L.cls != lastCls_) { reveal_ = true; lastCls_ = (int)L.cls; }
    ui::Backdrop(r, nullptr);
    const std::string current = Theme::getInstance().getCurrentThemeId();
    const SDL_Rect hr = ui::Header(r, "Settings \xC2\xB7 " + ThemeName(current), "Theme", 0, kTapBack);
    const int top = hr.y + hr.h + L.gap;
    const SDL_Rect band{0, top, W, std::max(1, H - L.footerH - top)};

    const int rowH = kit.rowH, gap = ui::space::s3, inset = ui::space::s2;
    const int contentH = inset + (int)themes_.size() * (rowH + gap) - gap + inset;
    maxScroll_ = (float)std::max(0, contentH - band.h);
    if (reveal_) {
        scroll_ = ui::RevealScroll((float)(inset + focus_ * (rowH + gap)), (float)rowH, (float)band.h, (float)inset, scroll_, maxScroll_);
        reveal_ = false;
    }
    scroll_ = std::max(0.0f, std::min(scroll_, maxScroll_));
    const int off = (int)scroll_;

    // Trailing: the palette (4 dots) and, on the current theme, an "Active" chip.
    const int dot = kit.chipH * 18 / 32, dotGap = ui::space::s2;
    const int dotsW = 4 * dot + 3 * dotGap;
    const int chipW = ui::ChipWidth("Active");
    const int rowW = W - 2 * M;
    clipTo(r, band, band);
    for (size_t i = 0; i < themes_.size(); ++i) {
        const SDL_Rect row{M, band.y + inset + (int)i * (rowH + gap) - off, rowW, rowH};
        if (row.y + row.h < band.y || row.y > band.y + band.h) continue;
        const bool whole = row.y >= band.y && row.y + row.h <= band.y + band.h;
        const bool active = themes_[i].id == current;
        const int trailing = dotsW + ui::space::s4 + chipW;
        ui::ListRow(r, row, nullptr, themes_[i].name, themes_[i].line, {}, -1, (int)i == focus_, whole ? kTapRow + (int)i : -1, "",
                    trailing);
        if (!whole) touchIn(row, band, kTapRow + (int)i);
        const SDL_Rect text = ui::ListRowTextArea(row, false, {}, trailing);
        int x = text.x + text.w + 6;
        const int cy = row.y + row.h / 2;
        const ThemeColors c = Theme::preset(themes_[i].id);
        for (const SDL_Color& col : {c.background, c.cardBackground, c.accentPrimary, c.textPrimary}) {
            FillCircle(r, x + dot / 2, cy, dot / 2, col);
            StrokeRoundedRect(r, SDL_Rect{x, cy - dot / 2, dot, dot}, dot / 2, 1, ui::GlassBorder());
            x += dot + dotGap;
        }
        if (active) ui::Chip(r, row.x + row.w - ui::ListRowTextInset(row.h) - chipW, cy - kit.chipH / 2, "Active", true);
    }
    SDL_RenderSetClipRect(r, nullptr);
    if (maxScroll_ > 0) {
        const SDL_Rect track{W - M / 2 - 4, band.y, 8, band.h};
        DrawScrollbar(r, track.x, track.y, track.h, (float)band.h / contentH, scroll_ / maxScroll_);
        Touch::AddScrollbar(track);
    }
    ui::HintBar(r, {{"DPAD", "Move"}, {"A", "Use"}, {"B", "Back"}});
}

// Read the current theme from config file
std::string ThemesScreen::getCurrentTheme() { return Theme::getInstance().getCurrentThemeId(); }

// Write the current theme to config.json (read-modify-write through a temp file).
void ThemesScreen::setCurrentTheme(const std::string& themeId) {
    const std::string path = Platform::AppPath("config.json");
    json_object* cfg = json_object_from_file(path.c_str());
    struct stat st;
    if (!cfg && stat(path.c_str(), &st) == 0) return;   // exists but doesn't parse: leave it alone
    if (!cfg) cfg = json_object_new_object();
    if (!json_object_is_type(cfg, json_type_object)) { json_object_put(cfg); return; }
    json_object_object_add(cfg, "theme", json_object_new_string(themeId.c_str()));
    const std::string tmp = path + ".tmp";
    bool ok = json_object_to_file_ext(tmp.c_str(), cfg, JSON_C_TO_STRING_PRETTY) == 0;
    json_object_put(cfg);
    if (ok) ok = std::rename(tmp.c_str(), path.c_str()) == 0;
    if (!ok) { std::remove(tmp.c_str()); std::cerr << "[Themes] couldn't save the theme" << std::endl; }
}
