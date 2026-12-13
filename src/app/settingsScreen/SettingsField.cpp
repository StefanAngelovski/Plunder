#include "SettingsField.h"

#include "../../ui/Components.h"
#include "../../ui/Effects.h"
#include "../../ui/Tokens.h"
#include "../../ui/Type.h"
#include "../../utils/include/Theme.h"
#include "../../utils/include/Touch.h"
#include "../../utils/include/UiUtils.h"

using namespace UiUtils;

namespace SettingsField {

int Height() { return ui::Kit().buttonH * 7 / 8; }

std::string EllipsizeFront(TTF_Font* font, const std::string& text, int maxWidth) {
    if (TextWidth(font, text) <= maxWidth) return text;
    const std::string dots = "\xE2\x80\xA6";
    for (size_t start = 1; start < text.size(); ++start) {
        if ((text[start] & 0xC0) == 0x80) continue;   // don't cut inside a UTF-8 character
        std::string shown = dots + text.substr(start);
        if (TextWidth(font, shown) <= maxWidth) return shown;
    }
    return dots;
}

void Draw(SDL_Renderer* r, SDL_Rect f, const std::string& text, const std::string& placeholder, bool focused, bool editing,
          bool frontEllipsis, int touchId) {
    const ThemeColors& t = Theme::getInstance().colors();
    const SDL_Color lo = Mix(t.textSecondary, t.textPrimary, 0.45f);
    const bool ring = editing || (focused && !TouchMode());
    const int rad = ui::radius::md;
    if (ring && ui::EffectsOn()) DrawGlow(r, f, rad, 18, WithAlpha(t.accentPrimary, 90));
    FillRoundedRect(r, f, rad, WithAlpha(t.textPrimary, ring ? 30 : 20));
    StrokeRoundedRect(r, f, rad, 1, WithAlpha(t.textPrimary, 32));
    if (ring) DrawFocusRing(r, f, rad, t.accentPrimary, 3, 3);
    if (touchId >= 0) Touch::AddItem(f, touchId);
    TTF_Font* tf = ui::Font(ui::Style::Body);
    const int pad = f.h * 14 / 46 + ui::space::s1;
    const int maxW = f.w - 2 * pad - 4;
    const bool empty = text.empty();
    const std::string shown = empty ? placeholder : frontEllipsis ? EllipsizeFront(tf, text, maxW) : Ellipsize(tf, text, maxW);
    const int w = DrawText(r, tf, shown, f.x + pad, f.y + (f.h - TextHeight(tf)) / 2, empty ? lo : t.textPrimary);
    if (editing && (SDL_GetTicks() / 500) % 2 == 0)
        FillRoundedRect(r, SDL_Rect{f.x + pad + (empty ? 0 : w) + 2, f.y + f.h / 5, 2, f.h - 2 * (f.h / 5)}, 0, t.accentPrimary);
}

}  // namespace SettingsField
