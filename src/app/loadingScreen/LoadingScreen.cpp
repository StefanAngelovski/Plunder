// Loading: the kit's backdrop, a spinner in a glass disc, the message and an indeterminate
// progress bar, centred in the space above the footer (ui::Layout().footerH).
#include "include/LoadingScreen.h"
#include "../../ui/Components.h"
#include "../../ui/Layout.h"
#include "../../ui/Tokens.h"
#include "../../ui/Type.h"
#include "../../utils/include/Theme.h"

LoadingScreen::LoadingScreen(const std::string& msg) : message(msg) {}
void LoadingScreen::render(SDL_Renderer* renderer, TTF_Font* font) {
    (void)font;
    using namespace UiUtils;
    const ThemeColors& t = Theme::getInstance().colors();
    const ui::LayoutInfo& L = ui::Layout();
    ui::Backdrop(renderer, nullptr);
    TTF_Font* mf = ui::Font(ui::Style::Subheading);
    const int disc = ui::Kit().buttonH * 46 / 52;            // the disc's radius
    const int barW = ui::Kit().buttonH * 3, barH = ui::space::s1;
    const int blockH = 2 * disc + ui::space::s5 + TextHeight(mf) + ui::space::s4 + barH;
    const int cx = SCREEN_W / 2, top = (SCREEN_H - L.footerH - blockH) / 2, cy = top + disc;
    FillCircle(renderer, cx, cy, disc, ui::GlassFill());
    DrawSpinner(renderer, cx, cy, disc * 28 / 46, t.accentPrimary);
    const int ty = cy + disc + ui::space::s5;
    const std::string shown = Ellipsize(mf, message, SCREEN_W - 2 * L.marginX);
    DrawText(renderer, mf, shown, cx - TextWidth(mf, shown) / 2, ty, t.textPrimary);
    ui::Progress(renderer, SDL_Rect{cx - barW / 2, ty + TextHeight(mf) + ui::space::s4, barW, barH}, -1.0f);
}
void LoadingScreen::handleInput(const SDL_Event& e, MenuSystem& menuSystem) { (void)e; (void)menuSystem; /* ignore input */ }
