#include "DownloadsOverlay.h"

#include <deque>
#include <string>

#include "../../downloads/Downloads.h"
#include "../../utils/include/Theme.h"
#include "../../utils/include/Touch.h"
#include "../../utils/include/UiUtils.h"

namespace DownloadsOverlay {
namespace {
std::deque<std::string> g_toasts;   // titles waiting to be shown
Uint32 g_toastStart = 0;
const Uint32 kToastMs = 3000;

void drawPill(SDL_Renderer* renderer, const Downloads::Summary& s) {
    using namespace UiUtils;
    const ThemeColors& t = Theme::getInstance().colors();
    std::string text = (s.active == 1 ? std::string("1 download") : std::to_string(s.active) + " downloads");
    if (s.percent >= 0) text += " \xC2\xB7 " + std::to_string(s.percent) + "%";
    TTF_Font* f = GetFont(15, true);
    const int h = 28, w = PillWidth(f, text, 12);
    const int x = SCREEN_W - MARGIN_X - w, y = 6;
    DrawPill(renderer, f, text, x, y, WithAlpha(t.accentPrimary, 225), t.backgroundDark, 12, h);
    Touch::AddButton(SDL_Rect{x - 8, 0, w + 16, h + 12}, kOpenDownloadsButton);
}

void drawToast(SDL_Renderer* renderer, const std::string& title, float alpha) {
    using namespace UiUtils;
    const ThemeColors& t = Theme::getInstance().colors();
    TTF_Font* f = GetFont(17, true);
    std::string text = Ellipsize(f, "Saved: " + title, SCREEN_W * 2 / 3);
    const int w = TextWidth(f, text) + 48, h = 46;
    SDL_Rect box{(SCREEN_W - w) / 2, SCREEN_H - FOOTER_H - h - 14, w, h};
    Uint8 a = (Uint8)(alpha * 255);
    DrawShadow(renderer, box, h / 2, 18, (Uint8)(alpha * 120), 6);
    FillRoundedRect(renderer, box, h / 2, WithAlpha(t.cardBackground, (Uint8)(alpha * 245)));
    StrokeRoundedRect(renderer, box, h / 2, 2, WithAlpha(t.accentPrimary, (Uint8)(alpha * 200)));
    SDL_Color fg = t.textPrimary;
    fg.a = a;
    RenderTextCenteredInBox(renderer, f, text, box, Color(fg));
}
}  // namespace

void Draw(SDL_Renderer* renderer) {
    Downloads::Queue* q = Downloads::App();
    if (!q) return;
    Downloads::Summary s = q->summary();
    if (s.active > 0) drawPill(renderer, s);

    for (auto& title : q->takeFinishedTitles()) g_toasts.push_back(title);
    if (g_toasts.empty()) return;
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
