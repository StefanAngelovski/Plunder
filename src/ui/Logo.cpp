#include "Logo.h"
#include <SDL2/SDL_image.h>
#include "Components.h"
#include "Layout.h"
#include "Type.h"
#include "../platform/Platform.h"
#include "../utils/include/Theme.h"
#include "../utils/include/UiUtils.h"

namespace ui {
using namespace UiUtils;

void DrawLogo(SDL_Renderer* r, const SDL_Rect& box) {
    // Loaded once for the renderer's life (one renderer for the app's).
    static SDL_Texture* logo = nullptr;
    static bool tried = false;
    if (!tried) {
        tried = true;
        logo = IMG_LoadTexture(r, Platform::AppPath("res/logo.png").c_str());
        if (logo) SDL_SetTextureScaleMode(logo, SDL_ScaleModeBest);
    }
    if (logo) {
        SDL_RenderCopy(r, logo, nullptr, &box);
        return;
    }
    const SDL_Color accent = Theme::getInstance().colors().accentPrimary;
    FillRoundedRect(r, box, box.h * 9 / 34, Mix(accent, SDL_Color{255, 255, 255, 255}, 0.12f));
    TTF_Font* f = GetFont(box.h / 2, Weight::ExtraBold);
    DrawText(r, f, "P", box.x + (box.w - TextWidth(f, "P")) / 2, box.y + (box.h - TextHeight(f)) / 2, SDL_Color{4, 32, 28, 255});
}
}  // namespace ui
