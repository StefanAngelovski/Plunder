#include "DownloadsOverlay.h"

#include <algorithm>
#include <deque>
#include <string>

#include "../../downloads/Downloads.h"
#include "../../ui/Components.h"
#include "../../ui/Layout.h"
#include "../../ui/Tokens.h"
#include "../../ui/Type.h"
#include "../../utils/include/Theme.h"
#include "../../utils/include/Touch.h"
#include "../../utils/include/UiUtils.h"

namespace DownloadsOverlay {
namespace {
std::deque<std::string> g_toasts;   // titles waiting to be shown
Uint32 g_toastStart = 0;
const Uint32 kToastMs = 3000;
bool g_toastPinned = false;   // the screenshot harness's: stays, fully shown

// The kit's pill with a glowing dot, top right above ui::kOverlayPillBottom (other screens keep their
// right-hand controls below it) and no wider than ui::kOverlayPillReserve.
void drawPill(SDL_Renderer* renderer, const Downloads::Summary& s) {
    const ThemeColors& t = Theme::getInstance().colors();
    const std::string dot = " \xC2\xB7 ";
    const std::string pct = s.percent >= 0 ? dot + std::to_string(s.percent) + "%" : "";
    std::string text = (s.active == 1 ? std::string("1 download") : std::to_string(s.active) + " downloads") + pct;
    // Too wide for the reserved corner: just the number and the percent.
    if (ui::PillWidth(text, t.accentPrimary) > ui::kOverlayPillReserve) text = std::to_string(s.active) + pct;
    const int w = ui::PillWidth(text, t.accentPrimary), h = ui::Kit().pillH;
    const int x = UiUtils::SCREEN_W - ui::Layout().marginX - w, y = std::max(0, ui::kOverlayPillBottom - h - ui::space::s1);
    ui::Pill(renderer, x, y, text, t.accentPrimary);
    Touch::AddButton(SDL_Rect{x - ui::space::s2, 0, w + 2 * ui::space::s2, ui::kOverlayPillBottom + ui::space::s2}, kOpenDownloadsButton);
}

// "Saved: <game>": a glass capsule with a tick, centred above the footer (the hints, the
// portrait tab bar), in the kit's sizes. Fades in and out (alpha 0..1).
void drawToast(SDL_Renderer* renderer, const std::string& title, float alpha) {
    using namespace UiUtils;
    const ThemeColors& t = Theme::getInstance().colors();
    const ui::LayoutInfo& L = ui::Layout();
    TTF_Font* f = ui::Font(ui::Style::Body, Weight::SemiBold);
    const int h = ui::Kit().buttonH, icon = h * 2 / 5, padX = h / 2;
    const std::string text = Ellipsize(f, "Saved: " + title, std::min(SCREEN_W * 2 / 3, SCREEN_W - 2 * L.marginX - 2 * padX - icon - ui::space::s2));
    const int w = padX + icon + ui::space::s2 + TextWidth(f, text) + padX;
    const SDL_Rect box{(SCREEN_W - w) / 2, SCREEN_H - L.footerH - h - ui::space::s3, w, h};
    auto fade = [alpha](SDL_Color c) { c.a = (Uint8)(c.a * alpha); return c; };
    DrawShadow(renderer, box, h / 2, 18, (Uint8)(alpha * 120), 6);
    FillRoundedRect(renderer, box, h / 2, fade(ui::PanelFill()));
    StrokeRoundedRect(renderer, box, h / 2, 1, fade(WithAlpha(t.accentPrimary, 200)));
    DrawIcon(renderer, Icon::CheckCircle, box.x + padX + icon / 2, box.y + h / 2, icon, fade(t.accentPrimary));
    DrawText(renderer, f, text, box.x + padX + icon + ui::space::s2, box.y + (h - TextHeight(f)) / 2, fade(t.textPrimary));
}
}  // namespace

void ShowToastForScreenshot(const std::string& title) {
    g_toasts.push_front(title);
    g_toastPinned = true;
}

void Draw(SDL_Renderer* renderer) {
    Downloads::Queue* q = Downloads::App();
    if (!q) return;
    Downloads::Summary s = q->summary();
    if (s.active > 0 && ui::Layout().topBarH == 0) drawPill(renderer, s);   // a PC window: the top bar shows it

    for (auto& title : q->takeFinishedTitles()) g_toasts.push_back(title);
    if (g_toasts.empty()) return;
    if (g_toastPinned) { drawToast(renderer, g_toasts.front(), 1.0f); return; }
    Uint32 now = SDL_GetTicks();
    if (g_toastStart == 0) g_toastStart = now;
    Uint32 age = now - g_toastStart;
    if (age >= kToastMs) {
        g_toasts.pop_front();
        g_toastStart = g_toasts.empty() ? 0 : now;
        if (g_toasts.empty()) return;
        age = 0;
    }
    float alpha = 1.0f;
    if (age < 200) alpha = age / 200.0f;
    else if (age > kToastMs - 400) alpha = (kToastMs - age) / 400.0f;
    drawToast(renderer, g_toasts.front(), alpha);
}
}  // namespace DownloadsOverlay
