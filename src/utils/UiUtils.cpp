#include "include/UiUtils.h"
#include "include/Touch.h"
#include "../app/ControllerButtons.h"
#include "include/Theme.h"
#include "../ui/Effects.h"
#include "../ui/Glyphs.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <map>
#include <tuple>
#include <unordered_map>

namespace UiUtils {

int SCREEN_W = 1280;
int SCREEN_H = 720;

void SetScreenSize(int width, int height) { SCREEN_W = width; SCREEN_H = height; }
void SetScreenWidth(int width) { SetScreenSize(width, SCREEN_H); }
int PanelWidth(int preferred) { return std::min(preferred, SCREEN_W - 2 * MARGIN_X); }


// ============================================================================
// Colour
// ============================================================================
Color::Color(uint8_t r, uint8_t g, uint8_t b, uint8_t a) : r(r), g(g), b(b), a(a) {}
Color::Color(const SDL_Color& c) : r(c.r), g(c.g), b(c.b), a(c.a) {}
SDL_Color Color::toSDLColor() const { return {r, g, b, a}; }

static inline float clamp01(float v) { return v < 0.f ? 0.f : (v > 1.f ? 1.f : v); }

SDL_Color Mix(SDL_Color a, SDL_Color b, float t) {
    t = clamp01(t);
    return SDL_Color{
        (Uint8)(a.r + (b.r - a.r) * t), (Uint8)(a.g + (b.g - a.g) * t),
        (Uint8)(a.b + (b.b - a.b) * t), (Uint8)(a.a + (b.a - a.a) * t)};
}
SDL_Color WithAlpha(SDL_Color c, Uint8 a) { c.a = a; return c; }
SDL_Color Lighten(SDL_Color c, float t) { return Mix(c, SDL_Color{255, 255, 255, c.a}, t); }
SDL_Color Darken(SDL_Color c, float t) { return Mix(c, SDL_Color{0, 0, 0, c.a}, t); }

static const ThemeColors& T() { return Theme::getInstance().colors(); }

// ============================================================================
// Fonts
// ============================================================================
namespace {
// A font: its layout size and weight, and the pixel scale it was opened at.
struct FontEntry { int size; Weight weight; float scale; TTF_Font* font; };
std::vector<FontEntry> g_fonts;
float g_uiScale = 1.0f;
const char* kFallbackFontPath = "res/arial.ttf";

const char* fontFile(Weight w) {
    switch (w) {
        case Weight::Medium: return "res/PlusJakartaSans-Medium.ttf";
        case Weight::SemiBold: return "res/PlusJakartaSans-SemiBold.ttf";
        case Weight::Bold: return "res/PlusJakartaSans-Bold.ttf";
        case Weight::ExtraBold: return "res/PlusJakartaSans-ExtraBold.ttf";
        default: return "res/PlusJakartaSans-Regular.ttf";
    }
}

const FontEntry* fontInfo(TTF_Font* f) {
    for (auto& e : g_fonts) if (e.font == f) return &e;
    return nullptr;
}
float fontScale(TTF_Font* f) {
    const FontEntry* e = fontInfo(f);
    return e ? e->scale : 1.0f;
}
}  // namespace

void SetUiScale(float scale) { g_uiScale = std::max(0.5f, std::min(scale, 4.0f)); }
float UiScale() { return g_uiScale; }

TTF_Font* GetFont(int size, Weight weight) {
    if (size < 6) size = 6;
    for (auto& e : g_fonts) if (e.size == size && e.weight == weight && e.scale == g_uiScale) return e.font;
    const int px = (int)std::lround(size * g_uiScale);
    TTF_Font* f = TTF_OpenFont(fontFile(weight), px);
    if (!f) f = TTF_OpenFont(kFallbackFontPath, px);
    if (!f) return nullptr;
    TTF_SetFontHinting(f, TTF_HINTING_LIGHT);
    g_fonts.push_back({size, weight, g_uiScale, f});
    return f;
}

TTF_Font* GetFont(int size, bool bold) { return GetFont(size, bold ? Weight::SemiBold : Weight::Regular); }

void ShutdownFonts() {
    for (auto& e : g_fonts) TTF_CloseFont(e.font);
    g_fonts.clear();
}

int TextWidth(TTF_Font* font, const std::string& text) {
    if (!font || text.empty()) return 0;
    int w = 0, h = 0;
    TTF_SizeUTF8(font, text.c_str(), &w, &h);
    return (int)std::ceil(w / fontScale(font));
}

int TextHeight(TTF_Font* font) { return font ? (int)std::lround(TTF_FontHeight(font) / fontScale(font)) : 0; }

// ============================================================================
// Text texture cache
// ============================================================================
namespace {
// w / h: size in layout units; pw / ph: real pixels (w * the font's scale).
struct TextTex { SDL_Texture* tex; int w; int h; int pw; int ph; Uint32 lastUsed; };
std::unordered_map<std::string, TextTex> g_text;
constexpr size_t kTextCacheSoftLimit = 700;

void evictText(Uint32 now) {
    for (auto it = g_text.begin(); it != g_text.end();) {
        if (now - it->second.lastUsed > 2000) {
            SDL_DestroyTexture(it->second.tex);
            it = g_text.erase(it);
        } else {
            ++it;
        }
    }
    if (g_text.size() > kTextCacheSoftLimit) {
        for (auto& kv : g_text) SDL_DestroyTexture(kv.second.tex);
        g_text.clear();
    }
}

const TextTex* getText(SDL_Renderer* r, TTF_Font* f, const std::string& s, SDL_Color c, int wrap = 0) {
    if (!r || !f || s.empty()) return nullptr;
    char prefix[64];
    snprintf(prefix, sizeof(prefix), "%p|%02x%02x%02x|%d|", (void*)f, c.r, c.g, c.b, wrap);
    std::string key = prefix + s;
    Uint32 now = SDL_GetTicks();
    auto it = g_text.find(key);
    if (it != g_text.end()) { it->second.lastUsed = now; return &it->second; }
    if (g_text.size() >= kTextCacheSoftLimit) evictText(now);

    SDL_Color opaque{c.r, c.g, c.b, 255};
    const float fs = fontScale(f);
    SDL_Surface* surf = wrap > 0 ? TTF_RenderUTF8_Blended_Wrapped(f, s.c_str(), opaque, (int)std::lround(wrap * fs))
                                 : TTF_RenderUTF8_Blended(f, s.c_str(), opaque);
    if (!surf) return nullptr;
    SDL_Texture* tex = SDL_CreateTextureFromSurface(r, surf);
    TextTex entry{tex, (int)std::lround(surf->w / fs), (int)std::lround(surf->h / fs), surf->w, surf->h, now};
    SDL_FreeSurface(surf);
    if (!tex) return nullptr;
    SDL_SetTextureBlendMode(tex, SDL_BLENDMODE_BLEND);
    auto res = g_text.emplace(std::move(key), entry);
    return &res.first->second;
}

// Text lands on whole screen pixels at its real pixel size, so it isn't
// resampled (which blurs it) when the layout is scaled to the screen.
void blitText(SDL_Renderer* r, const TextTex* t, int x, int y, Uint8 alpha, int w = -1, int h = -1) {
    if (!t) return;
    SDL_SetTextureAlphaMod(t->tex, alpha);
    float sx = 1.0f, sy = 1.0f;
    SDL_RenderGetScale(r, &sx, &sy);
    if (sx <= 0.0f || sy <= 0.0f) sx = sy = 1.0f;
    SDL_FRect dst{std::round(x * sx) / sx, std::round(y * sy) / sy,
                  w < 0 ? t->pw / sx : (float)w, h < 0 ? t->ph / sy : (float)h};
    SDL_RenderCopyF(r, t->tex, nullptr, &dst);
}
}  // namespace

int DrawText(SDL_Renderer* renderer, TTF_Font* font, const std::string& text, int x, int y, SDL_Color color) {
    const TextTex* t = getText(renderer, font, text, color);
    if (!t) return 0;
    blitText(renderer, t, x, y, color.a);
    return t->w;
}

std::string Ellipsize(TTF_Font* font, const std::string& text, int maxWidth) {
    if (!font || TextWidth(font, text) <= maxWidth) return text;
    std::string s = text;
    while (!s.empty()) {
        // drop one UTF-8 code point
        size_t cut = s.size() - 1;
        while (cut > 0 && (static_cast<unsigned char>(s[cut]) & 0xC0) == 0x80) --cut;
        s.erase(cut);
        while (!s.empty() && s.back() == ' ') s.pop_back();
        if (TextWidth(font, s + "…") <= maxWidth) return s + "…";
    }
    return "…";
}

std::vector<std::string> WrapText(TTF_Font* font, const std::string& text, int maxWidth) {
    std::vector<std::string> lines;
    std::istringstream paragraphs(text);
    std::string paragraph;
    while (std::getline(paragraphs, paragraph)) {
        std::istringstream words(paragraph);
        std::string word, line;
        bool any = false;
        while (words >> word) {
            any = true;
            std::string test = line.empty() ? word : line + " " + word;
            if (!line.empty() && TextWidth(font, test) > maxWidth) {
                lines.push_back(line);
                line = word;
            } else {
                line = test;
            }
        }
        if (any) lines.push_back(line);
        else lines.push_back("");
    }
    return lines;
}

void SplitTrailingCount(const std::string& label, std::string& name, std::string& count) {
    name = label; count.clear();
    size_t end = label.find_last_not_of(' ');
    if (end == std::string::npos || label[end] != ')') return;
    size_t open = label.rfind('(', end);
    if (open == std::string::npos || open + 1 >= end) return;
    for (size_t i = open + 1; i < end; ++i) if (!std::isdigit((unsigned char)label[i])) return;
    count = label.substr(open + 1, end - open - 1);
    name = label.substr(0, open);
    while (!name.empty() && name.back() == ' ') name.pop_back();
}

std::string StripTrailingCount(const std::string& label) {
    std::string name, count;
    SplitTrailingCount(label, name, count);
    return name;
}

// ---- legacy text API ---------------------------------------------------------
void RenderTextCentered(SDL_Renderer* renderer, TTF_Font* font, const std::string& text, int x, int y, const Color& color) {
    const TextTex* t = getText(renderer, font, text, color.toSDLColor());
    if (t) blitText(renderer, t, x - t->w / 2, y - t->h / 2, color.a);
}

void RenderText(SDL_Renderer* renderer, TTF_Font* font, const std::string& text, int x, int y, const Color& color, float scale) {
    if (std::fabs(scale - 1.0f) > 0.01f) {
        // Render at a real larger size instead of stretching a small texture.
        if (const FontEntry* info = fontInfo(font)) {
            TTF_Font* scaled = GetFont((int)std::lround(info->size * scale), info->weight);
            if (scaled) font = scaled, scale = 1.0f;
        }
    }
    const TextTex* t = getText(renderer, font, text, color.toSDLColor());
    if (!t) return;
    if (scale == 1.0f) blitText(renderer, t, x, y, color.a);
    else blitText(renderer, t, x, y, color.a, (int)(t->w * scale), (int)(t->h * scale));
}

void RenderTextRight(SDL_Renderer* renderer, TTF_Font* font, const std::string& text, int x, int y, const Color& color) {
    const TextTex* t = getText(renderer, font, text, color.toSDLColor());
    if (t) blitText(renderer, t, x - t->w, y - t->h / 2, color.a);
}

void RenderTextWrapped(SDL_Renderer* renderer, TTF_Font* font, const std::string& text, int x, int y, int maxWidth, const Color& color) {
    const TextTex* t = getText(renderer, font, text, color.toSDLColor(), std::max(1, maxWidth));
    if (t) blitText(renderer, t, x, y, color.a);
}

void RenderTextCenteredInBox(SDL_Renderer* renderer, TTF_Font* font, const std::string& text, const SDL_Rect& box, const Color& color) {
    if (!font) return;
    std::vector<std::string> lines = WrapText(font, text, box.w);
    if (lines.size() > 2) {
        std::string rest = lines[1];
        for (size_t i = 2; i < lines.size(); ++i) rest += " " + lines[i];
        lines.resize(2);
        lines[1] = Ellipsize(font, rest, box.w);
    }
    for (auto& l : lines) l = Ellipsize(font, l, box.w);
    int lineH = TextHeight(font);
    int y = box.y + (box.h - lineH * (int)lines.size()) / 2;
    for (const auto& l : lines) {
        const TextTex* t = getText(renderer, font, l, color.toSDLColor());
        if (t) blitText(renderer, t, box.x + (box.w - t->w) / 2, y, color.a);
        y += lineH;
    }
}

std::string ClampTextToLines(const std::string& text, TTF_Font* font, int maxWidth, int maxLines) {
    if (!font || maxLines <= 0) return text;
    std::vector<std::string> lines = WrapText(font, text, maxWidth);
    if ((int)lines.size() <= maxLines) {
        std::string out;
        for (size_t i = 0; i < lines.size(); ++i) out += (i ? " " : "") + lines[i];
        return out;
    }
    std::string out;
    for (int i = 0; i < maxLines - 1; ++i) out += (i ? " " : "") + lines[i];
    std::string rest;
    for (size_t i = maxLines - 1; i < lines.size(); ++i) rest += (rest.empty() ? "" : " ") + lines[i];
    out += (out.empty() ? "" : " ") + Ellipsize(font, rest, maxWidth);
    return out;
}

// ============================================================================
// Shape textures (anti-aliased, generated once, drawn as 9-slices)
// ============================================================================
namespace {
enum ShapeKind { SK_FILL = 0, SK_RING = 1, SK_SHADOW = 2, SK_INVERSE = 3 };
struct ShapeTex { SDL_Texture* tex; int corner; float scale; };   // corner: in texture pixels
std::map<std::tuple<int, int, int>, ShapeTex> g_shapes;

const ShapeTex* getShape(SDL_Renderer* ren, int kind, int r, int p) {
    auto key = std::make_tuple(kind, r, p);
    auto it = g_shapes.find(key);
    if (it != g_shapes.end()) return &it->second;
    // Rasterized at the screen's pixel scale (the corner is K pixels, drawn K / scale units).
    const float us = g_uiScale;
    r = (int)std::lround(r * us);
    p = (int)std::lround(p * us);

    const int pad = (kind == SK_SHADOW) ? p : 0;
    const int K = r + pad;          // corner size in texture pixels
    const int S = 2 * K + 2;        // 2px stretchable middle
    SDL_Surface* s = SDL_CreateRGBSurfaceWithFormat(0, S, S, 32, SDL_PIXELFORMAT_ARGB8888);
    if (!s) return nullptr;
    const float c = S / 2.0f;
    const float half = (S - 2 * pad) / 2.0f;
    Uint32* px = static_cast<Uint32*>(s->pixels);
    for (int y = 0; y < S; ++y) {
        for (int x = 0; x < S; ++x) {
            float qx = std::fabs(x + 0.5f - c) - (half - r);
            float qy = std::fabs(y + 0.5f - c) - (half - r);
            float ox = std::max(qx, 0.f), oy = std::max(qy, 0.f);
            float d = std::sqrt(ox * ox + oy * oy) + std::min(std::max(qx, qy), 0.f) - r;
            float a = 0.f;
            switch (kind) {
                case SK_FILL: a = clamp01(0.5f - d); break;
                case SK_RING: a = clamp01(0.5f - d) * clamp01(0.5f + d + p); break;
                case SK_SHADOW: {
                    float t = clamp01((d + p * 0.35f) / (p * 1.35f));
                    a = 1.f - t * t * (3.f - 2.f * t);
                    break;
                }
                case SK_INVERSE: a = 1.f - clamp01(0.5f - d); break;
            }
            px[y * (s->pitch / 4) + x] = ((Uint32)(a * 255.f + 0.5f) << 24) | 0x00FFFFFFu;
        }
    }
    SDL_Texture* tex = SDL_CreateTextureFromSurface(ren, s);
    SDL_FreeSurface(s);
    if (!tex) return nullptr;
    SDL_SetTextureBlendMode(tex, SDL_BLENDMODE_BLEND);
    SDL_SetTextureScaleMode(tex, SDL_ScaleModeLinear);
    auto res = g_shapes.emplace(key, ShapeTex{tex, K, us});
    return &res.first->second;
}

enum NineParts { NP_CORNERS = 1, NP_EDGES = 2, NP_CENTER = 4, NP_ALL = 7 };

void drawNine(SDL_Renderer* ren, const ShapeTex* st, const SDL_Rect& d, SDL_Color c, int parts = NP_ALL) {
    if (!st || d.w <= 0 || d.h <= 0) return;
    const int K = st->corner;
    const int kUnits = (int)std::lround(K / st->scale);
    const int k = std::max(0, std::min(kUnits, std::min(d.w / 2, d.h / 2)));
    SDL_SetTextureColorMod(st->tex, c.r, c.g, c.b);
    SDL_SetTextureAlphaMod(st->tex, c.a);
    const int sx[3] = {0, K, K + 2}, sw[3] = {K, 2, K};
    const int dx[3] = {d.x, d.x + k, d.x + d.w - k}, dw[3] = {k, d.w - 2 * k, k};
    const int dy[3] = {d.y, d.y + k, d.y + d.h - k}, dh[3] = {k, d.h - 2 * k, k};
    for (int j = 0; j < 3; ++j) {
        for (int i = 0; i < 3; ++i) {
            bool corner = (i != 1 && j != 1), center = (i == 1 && j == 1);
            int part = corner ? NP_CORNERS : (center ? NP_CENTER : NP_EDGES);
            if (!(parts & part) || dw[i] <= 0 || dh[j] <= 0) continue;
            SDL_Rect src{sx[i], sx[j], sw[i], sw[j]};
            SDL_Rect dst{dx[i], dy[j], dw[i], dh[j]};
            SDL_RenderCopy(ren, st->tex, &src, &dst);
        }
    }
}

void fillRectBlend(SDL_Renderer* r, const SDL_Rect& rect, SDL_Color c) {
    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(r, c.r, c.g, c.b, c.a);
    SDL_RenderFillRect(r, &rect);
}
}  // namespace

void FillRoundedRect(SDL_Renderer* renderer, const SDL_Rect& rect, int radius, SDL_Color color) {
    if (rect.w <= 0 || rect.h <= 0) return;
    radius = std::min(radius, std::min(rect.w, rect.h) / 2);
    if (radius <= 0) { fillRectBlend(renderer, rect, color); return; }
    drawNine(renderer, getShape(renderer, SK_FILL, radius, 0), rect, color);
}

void StrokeRoundedRect(SDL_Renderer* renderer, const SDL_Rect& rect, int radius, int thickness, SDL_Color color) {
    if (rect.w <= 0 || rect.h <= 0 || thickness <= 0) return;
    radius = std::min(radius, std::min(rect.w, rect.h) / 2);
    if (radius < thickness) {
        SDL_Rect t{rect.x, rect.y, rect.w, thickness}, b{rect.x, rect.y + rect.h - thickness, rect.w, thickness};
        SDL_Rect l{rect.x, rect.y + thickness, thickness, rect.h - 2 * thickness}, r{rect.x + rect.w - thickness, rect.y + thickness, thickness, rect.h - 2 * thickness};
        fillRectBlend(renderer, t, color); fillRectBlend(renderer, b, color);
        fillRectBlend(renderer, l, color); fillRectBlend(renderer, r, color);
        return;
    }
    drawNine(renderer, getShape(renderer, SK_RING, radius, thickness), rect, color, NP_CORNERS | NP_EDGES);
}

void DrawShadow(SDL_Renderer* renderer, const SDL_Rect& rect, int radius, int blur, Uint8 alpha, int offsetY) {
    if (blur <= 0 || alpha == 0 || !ui::EffectsOn()) return;
    radius = std::max(0, std::min(radius, std::min(rect.w, rect.h) / 2));
    SDL_Rect d{rect.x - blur, rect.y - blur + offsetY, rect.w + 2 * blur, rect.h + 2 * blur};
    drawNine(renderer, getShape(renderer, SK_SHADOW, radius, blur), d, SDL_Color{0, 0, 0, alpha});
}

void DrawGlow(SDL_Renderer* renderer, const SDL_Rect& rect, int radius, int blur, SDL_Color color) {
    if (blur <= 0 || color.a == 0 || !ui::EffectsOn()) return;
    radius = std::max(0, std::min(radius, std::min(rect.w, rect.h) / 2));
    SDL_Rect d{rect.x - blur, rect.y - blur, rect.w + 2 * blur, rect.h + 2 * blur};
    drawNine(renderer, getShape(renderer, SK_SHADOW, radius, blur), d, color);
}

SDL_Texture* MakeRoundedTexture(SDL_Renderer* renderer, SDL_Texture* src, int w, int h, int radius) {
    if (!renderer || !src || w <= 0 || h <= 0 || !SDL_RenderTargetSupported(renderer)) return nullptr;
    int tw = 0, th = 0;
    if (SDL_QueryTexture(src, nullptr, nullptr, &tw, &th) != 0 || tw <= 0 || th <= 0) return nullptr;
    const float us = g_uiScale;
    const int pw = (int)std::lround(w * us), ph = (int)std::lround(h * us);
    SDL_Texture* out = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_TARGET, pw, ph);
    if (!out) return nullptr;
    SDL_Texture* prev = SDL_GetRenderTarget(renderer);
    SDL_SetRenderTarget(renderer, out);
    SDL_RenderSetScale(renderer, us, us);   // draw in units, like the screen
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);
    SDL_SetRenderDrawColor(renderer, 0, 0, 0, 0);
    SDL_RenderClear(renderer);
    // Crop to fill (centre).
    SDL_Rect crop{0, 0, tw, th};
    const float box = (float)w / h, img = (float)tw / th;
    if (img > box) { crop.w = (int)(th * box); crop.x = (tw - crop.w) / 2; }
    else { crop.h = (int)(tw / box); crop.y = (th - crop.h) / 2; }
    SDL_BlendMode srcBlend = SDL_BLENDMODE_BLEND;
    SDL_GetTextureBlendMode(src, &srcBlend);
    SDL_SetTextureBlendMode(src, SDL_BLENDMODE_NONE);
    SDL_SetTextureAlphaMod(src, 255);
    SDL_Rect all{0, 0, w, h};
    SDL_RenderCopy(renderer, src, &crop, &all);
    SDL_SetTextureBlendMode(src, srcBlend);
    // Cut the corners: alpha *= 1 - corner coverage.
    radius = std::min(radius, std::min(w, h) / 2);
    if (const ShapeTex* corner = radius > 0 ? getShape(renderer, SK_INVERSE, radius, 0) : nullptr) {
        const SDL_BlendMode cut = SDL_ComposeCustomBlendMode(
            SDL_BLENDFACTOR_ZERO, SDL_BLENDFACTOR_ONE_MINUS_SRC_ALPHA, SDL_BLENDOPERATION_ADD,
            SDL_BLENDFACTOR_ZERO, SDL_BLENDFACTOR_ONE_MINUS_SRC_ALPHA, SDL_BLENDOPERATION_ADD);
        SDL_SetTextureBlendMode(corner->tex, cut);
        drawNine(renderer, corner, all, SDL_Color{255, 255, 255, 255}, NP_CORNERS);
        SDL_SetTextureBlendMode(corner->tex, SDL_BLENDMODE_BLEND);
    }
    SDL_RenderSetScale(renderer, 1.0f, 1.0f);
    SDL_SetRenderTarget(renderer, prev);
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
    SDL_SetTextureBlendMode(out, SDL_BLENDMODE_BLEND);
    SDL_SetTextureScaleMode(out, SDL_ScaleModeLinear);
    return out;
}

void MaskCorners(SDL_Renderer* renderer, const SDL_Rect& rect, int radius, SDL_Color color) {
    radius = std::min(radius, std::min(rect.w, rect.h) / 2);
    if (radius <= 0) return;
    drawNine(renderer, getShape(renderer, SK_INVERSE, radius, 0), rect, color, NP_CORNERS);
}

void FillCircle(SDL_Renderer* renderer, int cx, int cy, int radius, SDL_Color color) {
    FillRoundedRect(renderer, SDL_Rect{cx - radius, cy - radius, radius * 2, radius * 2}, radius, color);
}

void DrawRoundedRect(SDL_Renderer* renderer, const SDL_Rect& rect, int radius, SDL_Color color) {
    FillRoundedRect(renderer, rect, radius, color);
}

namespace {
std::map<std::pair<Uint32, Uint32>, SDL_Texture*> g_gradients;
Uint32 packColor(SDL_Color c) { return (Uint32)c.r << 24 | (Uint32)c.g << 16 | (Uint32)c.b << 8 | c.a; }
}  // namespace

void FillVerticalGradient(SDL_Renderer* renderer, const SDL_Rect& rect, SDL_Color top, SDL_Color bottom) {
    auto key = std::make_pair(packColor(top), packColor(bottom));
    SDL_Texture* tex = nullptr;
    auto it = g_gradients.find(key);
    if (it != g_gradients.end()) {
        tex = it->second;
    } else {
        const int N = 256;
        SDL_Surface* s = SDL_CreateRGBSurfaceWithFormat(0, 1, N, 32, SDL_PIXELFORMAT_ARGB8888);
        if (!s) return;
        for (int y = 0; y < N; ++y) {
            SDL_Color c = Mix(top, bottom, y / float(N - 1));
            static_cast<Uint32*>(s->pixels)[y * (s->pitch / 4)] = (Uint32)c.a << 24 | (Uint32)c.r << 16 | (Uint32)c.g << 8 | c.b;
        }
        tex = SDL_CreateTextureFromSurface(renderer, s);
        SDL_FreeSurface(s);
        if (!tex) return;
        SDL_SetTextureBlendMode(tex, SDL_BLENDMODE_BLEND);
        SDL_SetTextureScaleMode(tex, SDL_ScaleModeLinear);
        if (g_gradients.size() > 32) {
            for (auto& kv : g_gradients) SDL_DestroyTexture(kv.second);
            g_gradients.clear();
        }
        g_gradients[key] = tex;
    }
    SDL_RenderCopy(renderer, tex, nullptr, &rect);
}

// ============================================================================
// Components
// ============================================================================
void FillHorizontalGradient(SDL_Renderer* renderer, const SDL_Rect& rect, SDL_Color left, SDL_Color right) {
    // A vertical gradient texture drawn rotated a quarter turn.
    auto key = std::make_pair(packColor(left) ^ 0x5a5a5a5au, packColor(right) ^ 0xa5a5a5a5u);
    SDL_Texture* tex = nullptr;
    auto it = g_gradients.find(key);
    if (it != g_gradients.end()) {
        tex = it->second;
    } else {
        const int N = 256;
        SDL_Surface* s = SDL_CreateRGBSurfaceWithFormat(0, N, 1, 32, SDL_PIXELFORMAT_ARGB8888);
        if (!s) return;
        for (int x = 0; x < N; ++x) {
            SDL_Color c = Mix(left, right, x / float(N - 1));
            static_cast<Uint32*>(s->pixels)[x] = (Uint32)c.a << 24 | (Uint32)c.r << 16 | (Uint32)c.g << 8 | c.b;
        }
        tex = SDL_CreateTextureFromSurface(renderer, s);
        SDL_FreeSurface(s);
        if (!tex) return;
        SDL_SetTextureBlendMode(tex, SDL_BLENDMODE_BLEND);
        SDL_SetTextureScaleMode(tex, SDL_ScaleModeLinear);
        if (g_gradients.size() > 32) {
            for (auto& kv : g_gradients) SDL_DestroyTexture(kv.second);
            g_gradients.clear();
        }
        g_gradients[key] = tex;
    }
    SDL_RenderCopy(renderer, tex, nullptr, &rect);
}

// ---- Icons ----------------------------------------------------------------------------
namespace {
std::vector<std::pair<int, TTF_Font*>> g_iconFonts;   // pixel size -> font
TTF_Font* iconFont(int px) {
    for (auto& e : g_iconFonts) if (e.first == px) return e.second;
    TTF_Font* f = TTF_OpenFont("res/MaterialIconsRound-Regular.otf", px);
    if (f) g_iconFonts.push_back({px, f});
    return f;
}
}  // namespace

void DrawIcon(SDL_Renderer* renderer, Uint32 codepoint, int cx, int cy, int size, SDL_Color color) {
    const int px = (int)std::lround(size * g_uiScale);
    TTF_Font* f = iconFont(px);
    if (!f) return;
    // Cached like text, keyed by the glyph as UTF-8.
    char utf8[5] = {};
    if (codepoint < 0x10000) {
        utf8[0] = (char)(0xE0 | (codepoint >> 12));
        utf8[1] = (char)(0x80 | ((codepoint >> 6) & 0x3F));
        utf8[2] = (char)(0x80 | (codepoint & 0x3F));
    }
    char prefix[64];
    snprintf(prefix, sizeof(prefix), "icon%p|%02x%02x%02x|", (void*)f, color.r, color.g, color.b);
    const std::string key = std::string(prefix) + utf8;
    Uint32 now = SDL_GetTicks();
    auto it = g_text.find(key);
    if (it == g_text.end()) {
        if (g_text.size() >= kTextCacheSoftLimit) evictText(now);
        SDL_Surface* surf = TTF_RenderUTF8_Blended(f, utf8, SDL_Color{color.r, color.g, color.b, 255});
        if (!surf) return;
        SDL_Texture* tex = SDL_CreateTextureFromSurface(renderer, surf);
        TextTex entry{tex, (int)std::lround(surf->w / g_uiScale), (int)std::lround(surf->h / g_uiScale), surf->w, surf->h, now};
        SDL_FreeSurface(surf);
        if (!tex) return;
        SDL_SetTextureBlendMode(tex, SDL_BLENDMODE_BLEND);
        it = g_text.emplace(key, entry).first;
    }
    it->second.lastUsed = now;
    blitText(renderer, &it->second, cx - it->second.w / 2, cy - it->second.h / 2, color.a);
}

// ---- Blur ---------------------------------------------------------------------------------
SDL_Texture* MakeBlurredTexture(SDL_Renderer* renderer, SDL_Texture* src, int smallWidth) {
    if (!renderer || !src || !SDL_RenderTargetSupported(renderer) || !ui::EffectsOn()) return nullptr;
    int w = 0, h = 0;
    if (SDL_QueryTexture(src, nullptr, nullptr, &w, &h) != 0 || w <= 0 || h <= 0) return nullptr;
    SDL_Texture* prevTarget = SDL_GetRenderTarget(renderer);
    SDL_ScaleMode prevMode = SDL_ScaleModeLinear;
    SDL_GetTextureScaleMode(src, &prevMode);
    SDL_SetTextureScaleMode(src, SDL_ScaleModeLinear);
    // Halve step by step (each step averages 2x2 pixels: a real box filter), then
    // grow back up in small steps (below) so the final upscale is smooth.
    SDL_Texture* cur = src;
    auto step = [&](int nw, int nh) -> bool {
        SDL_Texture* t = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_TARGET, nw, nh);
        if (!t) return false;
        SDL_SetTextureScaleMode(t, SDL_ScaleModeLinear);
        SDL_SetTextureBlendMode(t, SDL_BLENDMODE_NONE);
        SDL_SetRenderTarget(renderer, t);
        SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
        SDL_RenderClear(renderer);
        SDL_SetTextureBlendMode(cur, SDL_BLENDMODE_NONE);
        SDL_RenderCopy(renderer, cur, nullptr, nullptr);
        if (cur != src) SDL_DestroyTexture(cur);
        cur = t;
        return true;
    };
    SDL_BlendMode srcBlend = SDL_BLENDMODE_BLEND;
    SDL_GetTextureBlendMode(src, &srcBlend);
    bool ok = true;
    while (ok && w > smallWidth * 2) {
        w = std::max(1, w / 2);
        h = std::max(1, h / 2);
        ok = step(w, h);
    }
    // Grow back in 2x steps (each a bilinear pass) to a few hundred pixels: one big stretch
    // leaves soft squares, small steps give a smooth blur. The last stretch to the screen is small.
    do {
        w *= 2;
        h *= 2;
        ok = step(w, h);
    } while (ok && w * 2 <= 640);
    SDL_SetRenderTarget(renderer, prevTarget);
    SDL_SetTextureBlendMode(src, srcBlend);
    SDL_SetTextureScaleMode(src, prevMode);
    if (!ok || cur == src) {
        if (cur != src) SDL_DestroyTexture(cur);
        return nullptr;
    }
    SDL_SetTextureBlendMode(cur, SDL_BLENDMODE_BLEND);
    return cur;
}

namespace {
// PlayStation face buttons: a shape in its colour on a dark disc, drawn with primitives.
// d = the glyph's diameter (28 in the classic footer); sizes scale from that.
void drawShape(SDL_Renderer* r, Uint32 icon, int cx, int cy, SDL_Color c, int d) {
    const int s = 5 * d / 28;   // half size
    switch (icon) {
        case ui::kGlyphCross:
            for (int k = -1; k <= 1; ++k) {
                SDL_SetRenderDrawColor(r, c.r, c.g, c.b, 255);
                SDL_RenderDrawLine(r, cx - s + k, cy - s, cx + s + k, cy + s);
                SDL_RenderDrawLine(r, cx - s + k, cy + s, cx + s + k, cy - s);
            }
            break;
        case ui::kGlyphCircle:
            FillCircle(r, cx, cy, s + 1, c);
            FillCircle(r, cx, cy, s - 2, SDL_Color{34, 38, 48, 255});
            break;
        case ui::kGlyphSquare:
            FillRoundedRect(r, SDL_Rect{cx - s, cy - s, 2 * s, 2 * s}, 1, c);
            FillRoundedRect(r, SDL_Rect{cx - s + 2, cy - s + 2, 2 * s - 4, 2 * s - 4}, 0, SDL_Color{34, 38, 48, 255});
            break;
        case ui::kGlyphTriangle: {
            SDL_SetRenderDrawColor(r, c.r, c.g, c.b, 255);
            const int top = cy - s - 1, bot = cy + s;
            for (int k = 0; k < 2; ++k) {
                SDL_RenderDrawLine(r, cx, top + k, cx - s - 1, bot);
                SDL_RenderDrawLine(r, cx, top + k, cx + s + 1, bot);
                SDL_RenderDrawLine(r, cx - s - 1, bot - k, cx + s + 1, bot - k);
            }
            break;
        }
        default: break;
    }
}
}  // namespace

int HintGlyphWidth(const std::string& b, int d) {
    if (b == "A" || b == "B" || b == "X" || b == "Y" || b == "DPAD") return d;
    if (b == "LR") return 50 * d / 28;
    if (b == "MENU") return 52 * d / 28;
    if (b == "START") return 56 * d / 28;
    return 36 * d / 28;  // L / R / anything else as a pill
}

void DrawHintGlyph(SDL_Renderer* r, const std::string& b, int x, int cy, int d) {
    const ThemeColors& t = T();
    const ui::Glyph g = ui::GlyphFor(ui::CurrentPadStyle(), b);
    const int rad = d / 2;
    if (g.fill.a && g.icon != ui::kGlyphNone) {
        FillCircle(r, x + rad, cy, rad, SDL_Color{34, 38, 48, 255});
        drawShape(r, g.icon, x + rad, cy, g.fill, d);
        return;
    }
    if (g.fill.a) {
        FillCircle(r, x + rad, cy, rad, g.fill);
        RenderTextCentered(r, GetFont(15 * d / 28, true), g.text, x + rad, cy, Color(255, 255, 255));
        return;
    }
    if (b == "DPAD") {
        SDL_Color c = t.textPrimary;
        FillRoundedRect(r, SDL_Rect{x + 3 * d / 28, cy - 4 * d / 28, 22 * d / 28, 8 * d / 28}, 2, c);
        FillRoundedRect(r, SDL_Rect{x + 10 * d / 28, cy - 11 * d / 28, 8 * d / 28, 22 * d / 28}, 2, c);
        return;
    }
    int w = HintGlyphWidth(b, d);
    FillRoundedRect(r, SDL_Rect{x, cy - 13 * d / 28, w, 26 * d / 28}, 8 * d / 28, Lighten(t.cardBackground, 0.12f));
    RenderTextCentered(r, GetFont(14 * d / 28, true), g.text, x + w / 2, cy, Color(t.textPrimary));
}

void DrawScrollbar(SDL_Renderer* renderer, int x, int y, int h, float viewFrac, float posFrac) {
    const ThemeColors& t = T();
    viewFrac = clamp01(viewFrac);
    posFrac = clamp01(posFrac);
    const int w = 8;   // thick enough to see and grab
    FillRoundedRect(renderer, SDL_Rect{x - 1, y, w, h}, w / 2, WithAlpha(t.textSecondary, 40));
    int th = std::max(36, (int)(h * viewFrac));
    int ty = y + (int)((h - th) * posFrac);
    FillRoundedRect(renderer, SDL_Rect{x - 1, ty, w, th}, w / 2, t.accentPrimary);
}

void DrawSpinner(SDL_Renderer* renderer, int cx, int cy, int radius, SDL_Color color) {
    const int n = 10;
    const float twoPi = 2.f * (float)M_PI;
    float head = std::fmod(SDL_GetTicks() / 1000.f * 1.25f, 1.f) * twoPi;
    int dot = std::max(2, radius / 4);
    for (int i = 0; i < n; ++i) {
        float a = i * twoPi / n;
        float behind = std::fmod(head - a + twoPi * 2, twoPi) / twoPi;  // 0 = at head
        float alpha = std::pow(1.f - behind, 1.6f);
        alpha = 0.12f + 0.88f * alpha;
        int x = cx + (int)std::lround(std::sin(a) * (radius - dot));
        int y = cy - (int)std::lround(std::cos(a) * (radius - dot));
        FillCircle(renderer, x, y, dot, WithAlpha(color, (Uint8)(color.a * alpha)));
    }
}

void DrawScrim(SDL_Renderer* renderer, Uint8 alpha) {
    SDL_Color c = Darken(T().backgroundDark, 0.5f);
    fillRectBlend(renderer, SDL_Rect{0, 0, SCREEN_W, SCREEN_H}, WithAlpha(c, alpha));
}

void DrawPanel(SDL_Renderer* renderer, const SDL_Rect& rect, int radius, bool elevated) {
    const ThemeColors& t = T();
    if (elevated) DrawShadow(renderer, rect, radius, 34, 150, 14);
    FillRoundedRect(renderer, rect, radius, WithAlpha(t.cardBackground, 255));
    StrokeRoundedRect(renderer, rect, radius, 1, WithAlpha(t.textPrimary, 20));
}

namespace { bool g_touchMode = false; }
void SetTouchMode(bool touch) { g_touchMode = touch; }
bool TouchMode() { return g_touchMode; }
namespace { bool g_padConnected = true; }
void SetPadConnected(bool connected) { g_padConnected = connected; }
bool PadConnected() { return g_padConnected; }

void DrawFocusRing(SDL_Renderer* renderer, const SDL_Rect& rect, int radius, SDL_Color color, int thickness, int gap) {
    if (g_touchMode) return;
    int o = gap + thickness;
    StrokeRoundedRect(renderer, SDL_Rect{rect.x - o, rect.y - o, rect.w + 2 * o, rect.h + 2 * o}, radius + o, thickness, color);
}

void ResetScaleCaches() {
    for (auto& kv : g_text) SDL_DestroyTexture(kv.second.tex);
    g_text.clear();
    for (auto& kv : g_shapes) SDL_DestroyTexture(kv.second.tex);
    g_shapes.clear();
    for (auto& kv : g_gradients) SDL_DestroyTexture(kv.second);
    g_gradients.clear();
    ShutdownFonts();
}

}  // namespace UiUtils
