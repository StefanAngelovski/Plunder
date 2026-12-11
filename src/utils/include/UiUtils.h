#pragma once
#include <string>
#include <vector>
#include <sstream>
#include <cmath>
#include <SDL2/SDL.h>
#include <SDL2/SDL_ttf.h>

// ---------------------------------------------------------------------------
// UiUtils: drawing toolkit shared by every screen.
//
// - Text is anti-aliased (UTF-8, blended) and cached as textures, so drawing
//   the same label every frame is a single texture copy.
// - Fonts are opened once per (size, weight) via GetFont(); headings use real
//   larger font sizes instead of stretching a 20px texture.
// - Shapes (rounded fills, outlines, soft shadows, corner masks) are built
//   from small cached anti-aliased textures drawn as 9-slices, so they are
//   cheap on the device GPU and have smooth edges.
// - Components (background, header, button-hint footer, scrollbar, progress
//   bar, spinner, pills) give all screens one consistent look, coloured by the
//   active Theme.
// ---------------------------------------------------------------------------

namespace UiUtils {
    struct Color {
        uint8_t r, g, b, a;
        Color(uint8_t r = 0, uint8_t g = 0, uint8_t b = 0, uint8_t a = 255);
        Color(const SDL_Color& c);
        SDL_Color toSDLColor() const;
    };

    // The canvas size in layout units, set by SetScreenSize from the size class
    // (see ui::CanvasFor): 720 tall and ~1280 wide on 16:9 Handheld, 540 tall on
    // Compact, 720 wide and tall on Portrait.
    extern int SCREEN_W;
    extern int SCREEN_H;
    void SetScreenSize(int width, int height);
    void SetScreenWidth(int width);   // SetScreenSize with the current height (until callers are gone)
    // Drops everything rasterized at the old scale: fonts, text and shape textures. Call after the
    // size class (so SetUiScale) changes; fonts re-open on the next GetFont().
    void ResetScaleCaches();
    // A dialog's width: `preferred`, or less on narrow screens.
    int PanelWidth(int preferred);
    constexpr int MARGIN_X = 48;      // left/right page margin
    constexpr int HEADER_H = 104;     // content starts below this
    constexpr int FOOTER_H = 60;      // content ends above SCREEN_H - FOOTER_H

    // Pixels per layout unit (screen height / 720): 1.5 on a 1080p screen. Text
    // and shapes are rasterized at this scale so they stay sharp when SDL scales
    // the 720-unit layout up to the real screen. Set before the first GetFont().
    void SetUiScale(float scale);
    float UiScale();

    // --- Fonts ---------------------------------------------------------------
    // Plus Jakarta Sans, real weights (not synthesized bold).
    enum class Weight { Regular, Medium, SemiBold, Bold, ExtraBold };
    TTF_Font* GetFont(int size, Weight weight);
    TTF_Font* GetFont(int size, bool bold = false);   // bold = SemiBold
    void ShutdownFonts();
    int TextWidth(TTF_Font* font, const std::string& text);
    int TextHeight(TTF_Font* font);

    // --- Text (legacy API, now anti-aliased + cached) ------------------------
    void RenderTextCentered(SDL_Renderer* renderer, TTF_Font* font, const std::string& text, int x, int y, const Color& color);
    void RenderText(SDL_Renderer* renderer, TTF_Font* font, const std::string& text, int x, int y, const Color& color, float scale = 1.0f);
    void RenderTextRight(SDL_Renderer* renderer, TTF_Font* font, const std::string& text, int x, int y, const Color& color);
    void RenderTextWrapped(SDL_Renderer* renderer, TTF_Font* font, const std::string& text, int x, int y, int maxWidth, const Color& color);
    void RenderTextCenteredInBox(SDL_Renderer* renderer, TTF_Font* font, const std::string& text, const SDL_Rect& box, const Color& color);
    std::string ClampTextToLines(const std::string& text, TTF_Font* font, int maxWidth, int maxLines);

    // Text helpers
    // Draws text with its top-left at (x, y); returns drawn width.
    int DrawText(SDL_Renderer* renderer, TTF_Font* font, const std::string& text, int x, int y, SDL_Color color);
    // Truncates with an ellipsis so the text fits in maxWidth pixels.
    std::string Ellipsize(TTF_Font* font, const std::string& text, int maxWidth);
    // Greedy word wrap into lines no wider than maxWidth (keeps explicit newlines).
    std::vector<std::string> WrapText(TTF_Font* font, const std::string& text, int maxWidth);
    // "Atari 2600 (A2600) (1432)" -> name "Atari 2600 (A2600)", count "1432" (count empty if none).
    void SplitTrailingCount(const std::string& label, std::string& name, std::string& count);
    std::string StripTrailingCount(const std::string& label);

    // --- Colour helpers ------------------------------------------------------
    SDL_Color Mix(SDL_Color a, SDL_Color b, float t);
    SDL_Color WithAlpha(SDL_Color c, Uint8 a);
    SDL_Color Lighten(SDL_Color c, float t);   // toward white
    SDL_Color Darken(SDL_Color c, float t);    // toward black

    // --- Shapes ----------------------------------------------------------------
    void FillRoundedRect(SDL_Renderer* renderer, const SDL_Rect& rect, int radius, SDL_Color color);
    void StrokeRoundedRect(SDL_Renderer* renderer, const SDL_Rect& rect, int radius, int thickness, SDL_Color color);
    void DrawShadow(SDL_Renderer* renderer, const SDL_Rect& rect, int radius, int blur, Uint8 alpha, int offsetY = 6);
    // Paints `color` outside the rounded corners of rect: rounds the corners of
    // an image that sits on a solid surface of that colour.
    void MaskCorners(SDL_Renderer* renderer, const SDL_Rect& rect, int radius, SDL_Color color);
    void FillCircle(SDL_Renderer* renderer, int cx, int cy, int radius, SDL_Color color);
    void FillVerticalGradient(SDL_Renderer* renderer, const SDL_Rect& rect, SDL_Color top, SDL_Color bottom);
    void FillHorizontalGradient(SDL_Renderer* renderer, const SDL_Rect& rect, SDL_Color left, SDL_Color right);

    // --- Icons (Material Icons Round: anti-aliased like text) ----------------
    // codepoint: e.g. Icon::Play. Drawn centred on (cx, cy), `size` units tall.
    namespace Icon {
        constexpr Uint32 Play = 0xe037, Download = 0xf090, Delete = 0xe872, Back = 0xe5c4,
                         Layers = 0xe53b, Check = 0xe5ca, CheckCircle = 0xe86c, Pause = 0xe034,
                         Refresh = 0xe5d5, Gamepad = 0xea28, Calendar = 0xe935, Public = 0xe80b,
                         SdCard = 0xe623, Hub = 0xe9f4, Close = 0xe5cd, Tune = 0xe429, Search = 0xe8b6,
                         Fullscreen = 0xe5d0, Photos = 0xe413, Schedule = 0xe8b5, Downloading = 0xf001,
                         Language = 0xe894, Movie = 0xe02c, Category = 0xe574, ChevronLeft = 0xe5cb,
                         ChevronRight = 0xe5cc, Info = 0xe88e, Settings = 0xe8b8, Home = 0xe88a, ExitToApp = 0xe879;
    }
    void DrawIcon(SDL_Renderer* renderer, Uint32 codepoint, int cx, int cy, int size, SDL_Color color);

    // A soft, blurred copy of `src` (a few dozen pixels wide, drawn stretched with
    // linear filtering): frosted-glass backdrops. The caller owns the result;
    // nullptr when the renderer can't draw into textures.
    SDL_Texture* MakeBlurredTexture(SDL_Renderer* renderer, SDL_Texture* src, int smallWidth = 48);
    // `src` (the part in srcRect, or all of it), cropped to fill w x h units, with
    // transparent rounded corners: pictures that sit on any backdrop. Caller owns it.
    SDL_Texture* MakeRoundedTexture(SDL_Renderer* renderer, SDL_Texture* src, int w, int h, int radius);
    // A soft coloured glow around rect (buttons that light up).
    void DrawGlow(SDL_Renderer* renderer, const SDL_Rect& rect, int radius, int blur, SDL_Color color);
    // Legacy name kept for existing callers; now truly rounded and anti-aliased.
    void DrawRoundedRect(SDL_Renderer* renderer, const SDL_Rect& rect, int radius, SDL_Color color);

    // --- Components ------------------------------------------------------------
    // Themed full-screen background (gradient + soft accent glow).
    void DrawBackground(SDL_Renderer* renderer);
    // Page header: large title, optional subtitle below it, optional pill on the right.
    void DrawHeader(SDL_Renderer* renderer, const std::string& title, const std::string& subtitle = "", const std::string& rightPill = "");

    // Controller hint chips shown bottom-right ("A Select", "B Back", ...).
    // button: "A", "B", "X", "Y", "L", "R", "LR", "DPAD" or "MENU". Drawn in the style of ui::CurrentPadStyle().
    struct Hint { std::string button; std::string label; };
    void DrawHints(SDL_Renderer* renderer, const std::vector<Hint>& hints);
    // One button's glyph, `d` units tall (a disc, a pill for L/R/MENU, or the d-pad), its
    // left edge at x and centred on cy; HintGlyphWidth is how wide it is.
    void DrawHintGlyph(SDL_Renderer* renderer, const std::string& button, int x, int cy, int d = 28);
    int HintGlyphWidth(const std::string& button, int d = 28);
    // Small status text bottom-left of the footer (page info, loading, ...).
    void DrawFooterStatus(SDL_Renderer* renderer, const std::string& text, bool spinner = false);

    // Vertical scrollbar: viewFrac = visible/total, posFrac = 0..1 scroll position.
    void DrawScrollbar(SDL_Renderer* renderer, int x, int y, int h, float viewFrac, float posFrac);
    // progress < 0 draws an indeterminate (animated) bar.
    void DrawProgressBar(SDL_Renderer* renderer, const SDL_Rect& rect, float progress);
    void DrawSpinner(SDL_Renderer* renderer, int cx, int cy, int radius, SDL_Color color);
    // Rounded pill with text; returns its width. (x, y) is the top-left.
    int DrawPill(SDL_Renderer* renderer, TTF_Font* font, const std::string& text, int x, int y, SDL_Color bg, SDL_Color fg, int padX = 12, int height = 30);
    int PillWidth(TTF_Font* font, const std::string& text, int padX = 12);
    // Fade scrolled content into the background at the top/bottom edge of a list.
    void DrawEdgeFade(SDL_Renderer* renderer, int y, int h, bool fadeDown);
    // Dim the whole screen behind a modal.
    void DrawScrim(SDL_Renderer* renderer, Uint8 alpha = 170);
    // Elevated panel used for modals and content cards.
    void DrawPanel(SDL_Renderer* renderer, const SDL_Rect& rect, int radius = 20, bool elevated = true);
    // Focus ring drawn just outside rect.
    // Not drawn in touch mode: a selection highlight only helps with buttons.
    void DrawFocusRing(SDL_Renderer* renderer, const SDL_Rect& rect, int radius, SDL_Color color, int thickness = 3, int gap = 3);

    // Touch mode: the last input was a finger or mouse (MenuApplication sets it;
    // any button, stick or key turns it off). Screens hide their selection then.
    void SetTouchMode(bool touch);
    bool TouchMode();
}
