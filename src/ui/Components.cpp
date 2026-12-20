#include "Components.h"
#include <algorithm>
#include <cmath>
#include "Effects.h"
#include "Layout.h"
#include "Tokens.h"
#include "Type.h"
#include "../utils/include/Theme.h"
#include "../utils/include/Touch.h"
#include "../app/ControllerButtons.h"

namespace ui {
using namespace UiUtils;

// ===================== Sizes, fonts, colours ===================== //
namespace {

const ThemeColors& T() { return Theme::getInstance().colors(); }

// A style's size with another weight, plus `delta` units.
TTF_Font* fontOf(Style style, Weight weight, int delta = 0) {
    return GetFont(SpecFor(style, Layout().cls).size + delta, weight);
}
TTF_Font* buttonFont(int h) {
    // Big buttons read like the game page's (19 at 56); the small row buttons like a label.
    return h >= Kit().buttonH ? fontOf(Style::Body, Weight::SemiBold, 1) : fontOf(Style::Label, Weight::SemiBold, 1);
}

SDL_Color hi() { return T().textPrimary; }
// Labels: soft white (textPrimary at ~68%), never grey caps.
SDL_Color soft() { return WithAlpha(T().textPrimary, 173); }
// Second lines (sizes, speeds, explanations): the game page's "lo".
SDL_Color lo() { return Mix(T().textSecondary, T().textPrimary, 0.45f); }
constexpr SDL_Color kRed{239, 93, 93, 255};
constexpr SDL_Color kWhite{255, 255, 255, 255};
constexpr SDL_Color kInk{14, 18, 22, 255};   // text on light fills

SDL_Color onFill(SDL_Color fill) { return IsLight(fill) ? kInk : kWhite; }
bool showFocus(bool focused) { return focused && !TouchMode(); }
void addTouch(const SDL_Rect& r, int id) { if (id >= 0) Touch::AddItem(r, id); }
int classRadius(int handheld) {
    const SizeClass c = Layout().cls;
    return c == SizeClass::TV ? handheld * 6 / 5 : handheld;
}

// Clip to `r` inside whatever clip the caller has set; restore() puts theirs back.
struct ClipScope {
    SDL_Renderer* r;
    bool had;
    SDL_Rect old{};
    ClipScope(SDL_Renderer* rr, SDL_Rect want) : r(rr), had(SDL_RenderIsClipEnabled(rr)) {
        if (had) {
            SDL_RenderGetClipRect(r, &old);
            SDL_Rect both;
            if (!SDL_IntersectRect(&old, &want, &both)) both = SDL_Rect{want.x, want.y, 0, 0};
            want = both;
        }
        SDL_RenderSetClipRect(r, &want);
    }
    ~ClipScope() { SDL_RenderSetClipRect(r, had ? &old : nullptr); }
};

// ===================== Texture copies (rounded covers, blurred backdrops) ===================== //
// Each copy is known by the caller's key (a cover's URL or path) when it gives one:
// the same key always means the same picture, so a texture freed and another made at
// the same address can't bring back the old picture. Without a key the pointer is all
// there is, so those copies are remade every kKeylessRefreshMs (a reused address shows
// the old picture for at most that long). Failed copies (no render targets, out of
// memory) are tried again after kRetryMs, not every frame.
struct Copy {
    std::string key;    // "" = known by the pointer only
    SDL_Texture* src;
    int w, h, radius;   // radius < 0: the blurred copy
    float scale;
    SDL_Texture* out;   // nullptr: making it failed
    Uint32 made, used;
};
std::vector<Copy> g_copies;
constexpr Uint32 kCopyTtlMs = 4000, kKeylessRefreshMs = 2000, kRetryMs = 1000;
constexpr size_t kMaxCopies = 160;

void dropCopy(size_t i) {
    if (g_copies[i].out) SDL_DestroyTexture(g_copies[i].out);
    g_copies.erase(g_copies.begin() + i);
}

void prune(Uint32 now) {
    for (size_t i = 0; i < g_copies.size();) {
        if (now - g_copies[i].used > kCopyTtlMs || g_copies.size() > kMaxCopies) dropCopy(i);
        else ++i;
    }
}

SDL_Texture* makeCopy(SDL_Renderer* r, SDL_Texture* src, int w, int h, int radius) {
    // Backdrops: shrunk to 16 pixels across before the blur, so a small cover stretched over the
    // screen reads as a wash of its colours, not as a blown-up picture.
    return radius >= 0 ? MakeRoundedTexture(r, src, w, h, radius) : MakeBlurredTexture(r, src, 16);
}

// The kit's copy of src: rounded to w x h (radius >= 0) or blurred (radius < 0).
SDL_Texture* copyOf(SDL_Renderer* r, SDL_Texture* src, int w, int h, int radius, const std::string& key) {
    const Uint32 now = SDL_GetTicks();
    const float scale = UiScale();
    for (auto& c : g_copies) {
        if (c.key != key || c.w != w || c.h != h || c.radius != radius) continue;
        if (key.empty() && c.src != src) continue;
        const bool stale = c.src != src                                   // same key, a new texture
                           || (radius >= 0 && c.scale != scale)           // rasterized at the old scale
                           || (key.empty() && now - c.made > kKeylessRefreshMs)
                           || (!c.out && now - c.made > kRetryMs);
        if (stale) {
            if (c.out) SDL_DestroyTexture(c.out);
            c.out = makeCopy(r, src, w, h, radius);
            c.src = src;
            c.scale = scale;
            c.made = now;
        }
        c.used = now;
        return c.out;
    }
    prune(now);
    SDL_Texture* out = makeCopy(r, src, w, h, radius);
    g_copies.push_back({key, src, w, h, radius, scale, out, now, now});
    return out;
}

}  // namespace

const KitMetrics& Kit() {
    static KitMetrics m{};
    static int cls = -1;
    if (cls != (int)Layout().cls) {
        cls = (int)Layout().cls;
        m = KitFor(Layout().cls);
    }
    return m;
}

bool IsLight(SDL_Color c) { return (c.r * 299 + c.g * 587 + c.b * 114) / 1000 > 160; }

void DrawFill(SDL_Renderer* r, SDL_Texture* tex, const SDL_Rect& box, Uint8 alpha) {
    int tw = 0, th = 0;
    if (!tex || SDL_QueryTexture(tex, nullptr, nullptr, &tw, &th) != 0 || tw <= 0 || th <= 0 || box.w <= 0 || box.h <= 0) return;
    SDL_Rect crop{0, 0, tw, th};
    const float want = (float)box.w / box.h, have = (float)tw / th;
    if (have > want) { crop.w = std::max(1, (int)(th * want)); crop.x = (tw - crop.w) / 2; }
    else { crop.h = std::max(1, (int)(tw / want)); crop.y = (th - crop.h) / 2; }
    SDL_SetTextureAlphaMod(tex, alpha);
    SDL_RenderCopy(r, tex, &crop, &box);
    SDL_SetTextureAlphaMod(tex, 255);
}

void ClipTo(SDL_Renderer* r, SDL_Rect want, const SDL_Rect& band) {
    SDL_Rect both;
    if (!SDL_IntersectRect(&want, &band, &both)) both = SDL_Rect{want.x, want.y, 0, 0};
    SDL_RenderSetClipRect(r, &both);
}

void TouchIn(const SDL_Rect& rect, const SDL_Rect& band, int id) {
    SDL_Rect both;
    if (SDL_IntersectRect(&rect, &band, &both)) Touch::AddItem(both, id);
}

void ForgetTexture(SDL_Texture* tex) {
    for (size_t i = 0; i < g_copies.size();) {
        if (g_copies[i].src == tex) dropCopy(i);
        else ++i;
    }
}

void ForgetAllCopies() {
    while (!g_copies.empty()) dropCopy(g_copies.size() - 1);
}

// ===================== Backdrop and header ===================== //
void Backdrop(SDL_Renderer* r, SDL_Texture* art, const std::string& key) {
    const ThemeColors& t = T();
    const int W = SCREEN_W, H = SCREEN_H;
    const SDL_Color dark = t.backgroundDark;
    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(r, dark.r, dark.g, dark.b, 255);
    SDL_RenderClear(r);
    SDL_Texture* blur = art && EffectsOn() ? copyOf(r, art, 0, 0, -1, key) : nullptr;
    if (blur) {
        DrawFill(r, blur, SDL_Rect{-40, -40, W + 80, H + 80}, 255);
        // The mockups' shade: see-through at the top, solid at the bottom.
        FillVerticalGradient(r, SDL_Rect{0, 0, W, H * 55 / 100}, WithAlpha(dark, 100), WithAlpha(dark, 210));
        FillVerticalGradient(r, SDL_Rect{0, H * 55 / 100, W, H - H * 55 / 100}, WithAlpha(dark, 210), WithAlpha(dark, 255));
        return;
    }
    // The theme's gradient, lit from the top right like the Settings mockup.
    FillVerticalGradient(r, SDL_Rect{0, 0, W, H}, Mix(t.background, dark, 0.35f), dark);
    DrawGlow(r, SDL_Rect{W * 60 / 100, -H * 45 / 100, W * 55 / 100, H * 60 / 100}, 200, 220, WithAlpha(t.accentPrimary, 26));
}

SDL_Rect Header(SDL_Renderer* r, const std::string& eyebrow, const std::string& title, int rightReserve, int backTouchId) {
    const LayoutInfo& L = Layout();
    const int M = L.marginX;
    // Portrait is too narrow for the title to share the top line with the global downloads pill:
    // the title starts below it, the eyebrow beside it (left of the pill).
    const bool portrait = L.cls == SizeClass::Portrait;
    TTF_Font* ef = Font(Style::Label);
    // A PC window, and a phone held upright: a slimmer header (the content needs the room).
    TTF_Font* tf = Font(L.desktop || portrait ? Style::Headline : Style::Title);
    const int eyebrowH = eyebrow.empty() ? 0 : TextHeight(ef) + 2;
    const int top = portrait ? std::max(ui::space::s2, kOverlayPillBottom - eyebrowH) : L.headerH * 26 / 104;
    const int titleH = TextHeight(tf) * 85 / 100;   // the visible text: the line box has room for descenders
    // Back chevron: on Portrait, and in touch mode where the hint bar (and its B) is hidden.
    int x = M;
    if (backTouchId >= 0 && (portrait || TouchMode())) {
        const int d = 40, cx = M + d / 2, cy = top + eyebrowH + titleH / 2 + 2;
        FillCircle(r, cx, cy, d / 2, WithAlpha(hi(), 30));
        StrokeRoundedRect(r, SDL_Rect{cx - d / 2, cy - d / 2, d, d}, d / 2, 1, WithAlpha(hi(), 40));
        DrawIcon(r, Icon::ChevronLeft, cx, cy, 30, hi());
        Touch::AddItem(SDL_Rect{cx - 26, cy - 26, 52, 52}, backTouchId);   // a finger-sized target
        x = M + d + 14;
    }
    const int w = std::max(0, SCREEN_W - M - x - std::max(0, rightReserve));
    int y = top;
    if (!eyebrow.empty()) {
        // The eyebrow line also stays clear of the global downloads pill (top right).
        const int ew = std::min(w, SCREEN_W - M - x - kOverlayPillReserve);
        DrawText(r, ef, Ellipsize(ef, eyebrow, std::max(0, ew)), x, y, soft());
        y += eyebrowH;
    }
    DrawText(r, tf, Ellipsize(tf, title, w), x, y, hi());
    y += titleH;
    return SDL_Rect{x, top, w, y - top};
}

// ===================== Buttons ===================== //
namespace {
SDL_Color toneOf(ButtonKind kind) { return kind == ButtonKind::Danger ? kRed : T().accentPrimary; }
bool squareButton(ButtonKind kind, Uint32 icon, const std::string& label) {
    return kind == ButtonKind::Icon || (label.empty() && icon);
}
int naturalWidth(int h, ButtonKind kind, Uint32 icon, const std::string& label) {
    if (squareButton(kind, icon, label)) return h;
    const int padX = h / 2 - 2;
    const int iconW = icon ? h / 2 + h / 5 : 0;
    return 2 * padX + iconW + TextWidth(buttonFont(h), label);
}

// Any button: h tall, w wide (0 = natural width).
SDL_Rect drawButton(SDL_Renderer* r, int x, int y, int w, int h, ButtonKind kind, Uint32 icon, const std::string& label,
                    bool focused, int touchId, float progress) {
    const bool sq = squareButton(kind, icon, label);
    if (w <= 0) w = naturalWidth(h, kind, icon, label);
    const SDL_Rect b{x, y, w, h};
    const int rad = h * 9 / 28;   // 18 at the game page's 56
    const bool f = showFocus(focused);
    const bool toned = kind == ButtonKind::Primary || kind == ButtonKind::Danger;
    const SDL_Color tone = toneOf(kind);
    SDL_Color fg = hi();
    if (toned) {
        // Primary glows a little always (the game page's Download), Danger only when focused.
        const Uint8 glow = f ? 150 : kind == ButtonKind::Primary ? 80 : 0;
        if (glow) DrawGlow(r, b, rad, h / 2, WithAlpha(tone, glow));
        if (progress >= 0) {
            FillRoundedRect(r, b, rad, WithAlpha(tone, 80));
            if (progress > 0) {
                ClipScope clip(r, SDL_Rect{b.x, b.y, (int)(b.w * std::min(1.0f, progress)), b.h});
                FillRoundedRect(r, b, rad, tone);
            }
        } else {
            FillRoundedRect(r, b, rad, tone);
        }
        StrokeRoundedRect(r, b, rad, 1, WithAlpha(kWhite, 60));
        fg = onFill(tone);
    } else {
        FillRoundedRect(r, b, rad, WithAlpha(hi(), f ? 70 : 30));
        if (progress > 0) {
            ClipScope clip(r, SDL_Rect{b.x, b.y, (int)(b.w * std::min(1.0f, progress)), b.h});
            FillRoundedRect(r, b, rad, WithAlpha(T().accentPrimary, 110));
        }
        StrokeRoundedRect(r, b, rad, 1, WithAlpha(hi(), 40));
    }
    if (f) DrawFocusRing(r, b, rad, hi(), 3, 4);
    const int iconSize = h / 2;
    if (sq) {
        if (icon) DrawIcon(r, icon, b.x + b.w / 2, b.y + b.h / 2, iconSize, fg);
    } else {
        TTF_Font* bf = buttonFont(h);
        const int gap = icon ? h / 5 : 0;
        const int inner = (icon ? iconSize + gap : 0) + TextWidth(bf, label);
        const int sx = b.x + std::max(h / 2 - 2, (b.w - inner) / 2);
        if (icon) DrawIcon(r, icon, sx + iconSize / 2, b.y + b.h / 2, iconSize, fg);
        const int tx = sx + (icon ? iconSize + gap : 0);
        DrawText(r, bf, Ellipsize(bf, label, b.x + b.w - (h / 2 - 2) - tx), tx, b.y + (b.h - TextHeight(bf)) / 2, fg);
    }
    addTouch(b, touchId);
    return b;
}
}  // namespace

SDL_Rect Button(SDL_Renderer* r, int x, int y, ButtonKind kind, Uint32 icon, const std::string& label, bool focused,
                int touchId, float progress, int width) {
    return drawButton(r, x, y, std::max(0, width), Kit().buttonH, kind, icon, label, focused, touchId, progress);
}

int ButtonWidth(ButtonKind kind, Uint32 icon, const std::string& label) {
    return naturalWidth(Kit().buttonH, kind, icon, label);
}

// ===================== Segmented ===================== //
namespace {
constexpr int kSegPad = 4, kSegGap = 2;
int segOptionW(TTF_Font* f, const std::string& o, int innerH) {
    return std::max(innerH + 4, TextWidth(f, o) + 2 * (innerH * 12 / 32));
}
}  // namespace

int SegmentedWidth(const std::vector<std::string>& options) {
    TTF_Font* f = Font(Style::Label);
    const int innerH = Kit().segmentedH - 2 * kSegPad;
    int w = 2 * kSegPad;
    for (size_t i = 0; i < options.size(); ++i) w += segOptionW(f, options[i], innerH) + (i ? kSegGap : 0);
    return w;
}

SDL_Rect Segmented(SDL_Renderer* r, int x, int y, const std::vector<std::string>& options, int selected, bool focused,
                   int focusedOption, int touchIdBase) {
    const int h = Kit().segmentedH, innerH = h - 2 * kSegPad;
    const SDL_Rect track{x, y, SegmentedWidth(options), h};
    const int rad = h * 12 / 40, innerRad = innerH * 9 / 32;
    const bool f = showFocus(focused);
    FillRoundedRect(r, track, rad, SDL_Color{0, 0, 0, 90});
    StrokeRoundedRect(r, track, rad, 1, f ? WithAlpha(T().accentPrimary, 150) : WithAlpha(hi(), 22));
    TTF_Font* font = Font(Style::Label);
    TTF_Font* bold = fontOf(Style::Label, Weight::Bold);
    int ox = x + kSegPad;
    for (int i = 0; i < (int)options.size(); ++i) {
        const SDL_Rect o{ox, y + kSegPad, segOptionW(font, options[i], innerH), innerH};
        const bool on = i == selected, cursor = f && i == focusedOption;
        if (on) FillRoundedRect(r, o, innerRad, T().accentPrimary);
        else if (cursor) FillRoundedRect(r, o, innerRad, WithAlpha(hi(), 40));
        if (cursor) DrawFocusRing(r, o, innerRad, hi(), 2, 2);
        TTF_Font* tf = on ? bold : font;
        const SDL_Color c = on ? onFill(T().accentPrimary) : Mix(T().textSecondary, hi(), 0.6f);
        DrawText(r, tf, options[i], o.x + (o.w - TextWidth(tf, options[i])) / 2, o.y + (o.h - TextHeight(tf)) / 2, c);
        if (touchIdBase >= 0) Touch::AddItem(o, touchIdBase + i);
        ox += o.w + kSegGap;
    }
    return track;
}

// ===================== Toggle ===================== //
// The Settings mockup's switch: 46 x 26 beside a 40-unit segmented control.
int ToggleHeight() { return Kit().segmentedH * 26 / 40; }
int ToggleWidth() { return ToggleHeight() * 46 / 26; }

SDL_Rect Toggle(SDL_Renderer* r, int x, int y, bool on, bool focused, int touchId) {
    const int h = ToggleHeight(), w = ToggleWidth();
    const SDL_Rect track{x, y, w, h};
    const bool f = showFocus(focused);
    const SDL_Color accent = T().accentPrimary;
    if (on) {
        if (f && EffectsOn()) DrawGlow(r, track, h / 2, h / 2, WithAlpha(accent, 120));
        FillRoundedRect(r, track, h / 2, accent);
    } else {
        FillRoundedRect(r, track, h / 2, WithAlpha(hi(), 46));
        StrokeRoundedRect(r, track, h / 2, 1, WithAlpha(hi(), 30));
    }
    if (f) DrawFocusRing(r, track, h / 2, hi(), 2, 3);
    const int pad = std::max(2, h * 3 / 26), knob = h - 2 * pad;
    const int kx = on ? x + w - pad - knob : x + pad;
    FillCircle(r, kx + knob / 2, y + h / 2, knob / 2, kWhite);
    // A finger-sized target, even though the switch is small.
    if (touchId >= 0) Touch::AddItem(SDL_Rect{x - space::s2, y - space::s3, w + 2 * space::s2, h + 2 * space::s3}, touchId);
    return track;
}

// ===================== Chips, pills, progress ===================== //
namespace {
int chipPad(int h) { return h * 15 / 32; }
int chipIcon(int h) { return h * 18 / 32; }   // the icon after the label, and its gap
}  // namespace

int ChipWidth(const std::string& label, Uint32 icon) {
    const int h = Kit().chipH;
    return TextWidth(Font(Style::Label), label) + 2 * chipPad(h) + (icon ? chipIcon(h) : 0);
}

SDL_Rect Chip(SDL_Renderer* r, int x, int y, const std::string& label, bool selected, bool focused, int touchId, Uint32 icon) {
    const int h = Kit().chipH;
    const SDL_Rect c{x, y, ChipWidth(label, icon), h};
    const bool f = showFocus(focused);
    const SDL_Color accent = T().accentPrimary;
    TTF_Font* font = Font(Style::Label);
    if (selected) {
        FillRoundedRect(r, c, h / 2, accent);
    } else {
        FillRoundedRect(r, c, h / 2, WithAlpha(hi(), f ? 60 : 28));
        StrokeRoundedRect(r, c, h / 2, 1, WithAlpha(hi(), 30));
    }
    if (f) DrawFocusRing(r, c, h / 2, hi(), 2, 3);
    const SDL_Color fg = selected ? onFill(accent) : hi();
    const int tw = TextWidth(font, label);
    const int tx = icon ? c.x + chipPad(h) : c.x + (c.w - tw) / 2;
    DrawText(r, font, label, tx, c.y + (h - TextHeight(font)) / 2, fg);
    if (icon) DrawIcon(r, icon, tx + tw + chipIcon(h) / 2 + 1, c.y + h / 2, chipIcon(h), WithAlpha(fg, 200));
    addTouch(c, touchId);
    return c;
}

namespace {
struct PillParts { int padX, dot, gap, icon; };
PillParts pillParts() {
    const int h = Kit().pillH;
    return {h * 14 / 34, std::max(6, h * 8 / 34), h * 9 / 34, h * 16 / 34};
}
}  // namespace

int PillWidth(const std::string& text, SDL_Color dot, Uint32 icon) {
    const PillParts p = pillParts();
    return 2 * p.padX + TextWidth(Font(Style::Label), text) + (dot.a ? p.dot + p.gap : 0) + (icon ? p.icon + 4 : 0);
}

SDL_Rect Pill(SDL_Renderer* r, int x, int y, const std::string& text, SDL_Color dot, Uint32 icon, bool focused, int touchId) {
    const int h = Kit().pillH;
    const PillParts p = pillParts();
    const SDL_Rect b{x, y, PillWidth(text, dot, icon), h};
    const bool f = showFocus(focused);
    FillRoundedRect(r, b, h / 2, WithAlpha(hi(), f ? 56 : 20));
    StrokeRoundedRect(r, b, h / 2, 1, WithAlpha(hi(), 28));
    if (f) DrawFocusRing(r, b, h / 2, hi(), 2, 3);
    int cx = b.x + p.padX;
    const int cy = b.y + h / 2;
    if (dot.a) {
        const SDL_Rect d{cx, cy - p.dot / 2, p.dot, p.dot};
        DrawGlow(r, d, p.dot / 2, p.dot, WithAlpha(dot, 170));
        FillCircle(r, cx + p.dot / 2, cy, p.dot / 2, dot);
        cx += p.dot + p.gap;
    }
    TTF_Font* font = Font(Style::Label);
    cx += DrawText(r, font, text, cx, cy - TextHeight(font) / 2, hi());
    if (icon) DrawIcon(r, icon, cx + 4 + p.icon / 2, cy, p.icon, hi());
    addTouch(b, touchId);
    return b;
}

void Progress(SDL_Renderer* r, SDL_Rect rect, float progress) {
    const SDL_Color accent = T().accentPrimary;
    const int rad = rect.h / 2;
    FillRoundedRect(r, rect, rad, WithAlpha(hi(), 30));
    SDL_Rect fill = rect;
    if (progress < 0) {
        const float phase = (SDL_GetTicks() % 1600) / 1600.f;
        fill.w = std::max(rect.h, rect.w / 3);
        const float pos = 0.5f - 0.5f * std::cos(phase * 2.f * (float)M_PI);
        fill.x = rect.x + (int)((rect.w - fill.w) * pos);
    } else {
        const int w = (int)(rect.w * std::min(1.0f, progress));
        if (w <= 0) return;
        fill.w = std::max(w, rect.h);
    }
    DrawGlow(r, fill, rad, std::max(4, rect.h + 2), WithAlpha(accent, 90));
    FillRoundedRect(r, fill, rad, accent);
}

// ===================== Card ===================== //
int CardTextHeight(bool withSubtitle) {
    const int titleH = TextHeight(fontOf(Style::Label, Weight::Bold, 1));
    return 8 + titleH + (withSubtitle ? TextHeight(Font(Style::Caption)) : 0);
}

SDL_Rect CardArtRect(SDL_Rect box, bool withTitle, bool withSubtitle, bool focused) {
    const int strip = withTitle ? CardTextHeight(withSubtitle) : 0;
    return SDL_Rect{box.x, box.y - (showFocus(focused) ? 4 : 0), box.w, std::max(1, box.h - strip)};
}

int CardRadius(SDL_Rect c) { return std::min(classRadius(radius::md), std::min(c.w, c.h) / 6); }

SDL_Rect Card(SDL_Renderer* r, SDL_Rect box, SDL_Texture* cover, const std::string& title, const std::string& subtitle,
              bool focused, int touchId, const std::string& key, SDL_Texture* noCoverLogo) {
    const bool f = showFocus(focused);
    const SDL_Color accent = T().accentPrimary;
    SDL_Rect c = CardArtRect(box, !title.empty(), !subtitle.empty(), focused);
    const int rad = CardRadius(c);
    DrawShadow(r, c, rad, 18, f ? 150 : 110, 8);
    if (f) DrawGlow(r, c, rad, 26, WithAlpha(accent, 140));
    // Dimmed a touch unless focused (the mockups' 0.85), so the focused one stands out.
    const Uint8 alpha = f || TouchMode() ? 255 : 220;
    SDL_Texture* rounded = cover ? copyOf(r, cover, c.w, c.h, rad, key) : nullptr;
    if (rounded) {
        SDL_SetTextureAlphaMod(rounded, alpha);
        SDL_RenderCopy(r, rounded, nullptr, &c);
        SDL_SetTextureAlphaMod(rounded, 255);
    } else if (cover) {
        DrawFill(r, cover, c, alpha);   // no render targets: square corners
    } else {
        FillRoundedRect(r, c, rad, WithAlpha(hi(), 22));
        int lw = 0, lh = 0;
        if (noCoverLogo) SDL_QueryTexture(noCoverLogo, nullptr, nullptr, &lw, &lh);
        if (lw > 0 && lh > 0) {
            const float scale = std::min(c.w * 0.75f / lw, c.h * 0.5f / lh);
            const SDL_Rect d{0, 0, (int)(lw * scale), (int)(lh * scale)};
            const SDL_Rect dst{c.x + (c.w - d.w) / 2, c.y + (c.h - d.h) / 2, d.w, d.h};
            SDL_SetTextureAlphaMod(noCoverLogo, 170);
            SDL_RenderCopy(r, noCoverLogo, nullptr, &dst);
            SDL_SetTextureAlphaMod(noCoverLogo, 255);
        } else {
            DrawIcon(r, Icon::Gamepad, c.x + c.w / 2, c.y + c.h / 2, std::max(16, std::min(c.w, c.h) / 3), WithAlpha(hi(), 90));
        }
    }
    StrokeRoundedRect(r, c, rad, 1, WithAlpha(hi(), 30));
    if (f) DrawFocusRing(r, c, rad, accent, 3, 3);
    if (!title.empty()) {
        TTF_Font* tf = fontOf(Style::Label, f ? Weight::Bold : Weight::SemiBold, 1);
        int ty = c.y + c.h + 8;
        DrawText(r, tf, Ellipsize(tf, title, box.w), box.x, ty, hi());
        if (!subtitle.empty()) {
            TTF_Font* sf = Font(Style::Caption);
            ty += TextHeight(tf);
            DrawText(r, sf, Ellipsize(sf, subtitle, box.w), box.x, ty, lo());
        }
    }
    addTouch(box, touchId);
    return SDL_Rect{box.x, c.y, box.w, box.y + box.h - c.y};
}

// A picture with the card's rounded corners, shadow and edge, never dimmed (a hero's cover).
SDL_Rect Picture(SDL_Renderer* r, SDL_Rect box, SDL_Texture* tex, const std::string& key) {
    const int rad = CardRadius(box);
    DrawShadow(r, box, rad, 18, 110, 8);
    if (SDL_Texture* rounded = tex ? copyOf(r, tex, box.w, box.h, rad, key) : nullptr) SDL_RenderCopy(r, rounded, nullptr, &box);
    else if (tex) DrawFill(r, tex, box, 255);
    else FillRoundedRect(r, box, rad, WithAlpha(hi(), 22));
    StrokeRoundedRect(r, box, rad, 1, WithAlpha(hi(), 30));
    return box;
}

// ===================== Tile ===================== //
SDL_Rect Tile(SDL_Renderer* r, SDL_Rect box, bool focused, int touchId) {
    const bool f = showFocus(focused);
    const SDL_Color accent = T().accentPrimary;
    SDL_Rect c{box.x, box.y - (f ? space::s1 : 0), box.w, box.h};
    const int rad = std::min(classRadius(radius::lg), c.h / 3);
    if (f) {
        DrawGlow(r, c, rad, 26, WithAlpha(accent, 140));
        FillRoundedRect(r, c, rad, Mix(WithAlpha(T().backgroundDark, 200), WithAlpha(accent, 200), 0.12f));
        StrokeRoundedRect(r, c, rad, 1, WithAlpha(accent, 180));
        DrawFocusRing(r, c, rad, accent, 3, 3);
    } else {
        FillRoundedRect(r, c, rad, WithAlpha(hi(), 18));
        StrokeRoundedRect(r, c, rad, 1, WithAlpha(hi(), 26));
    }
    addTouch(box, touchId);
    return c;
}

// ===================== List row ===================== //
int ListRowTextInset(int rowH) { return rowH * 18 / 76; }

int ListRowPad(int rowH) { return rowH * 10 / 76; }
int ListRowBarHeight(int rowH) { return rowH + rowH * 12 / 76; }

namespace {
int rowButtonH(int rowH) { return std::min(Kit().smallButtonH, rowH - 2 * ListRowPad(rowH)); }
}  // namespace

SDL_Rect ListRowTextArea(SDL_Rect rect, bool hasIcon, const std::vector<std::string>& buttons, int trailingW) {
    const int pad = ListRowPad(rect.h);
    int tx = rect.x + ListRowTextInset(rect.h);
    if (hasIcon) tx = rect.x + pad + (rect.h - 2 * pad) + rect.h * 16 / 76;
    int right = rect.x + rect.w - ListRowTextInset(rect.h);
    for (int i = (int)buttons.size() - 1; i >= 0; --i)
        right -= naturalWidth(rowButtonH(rect.h), ButtonKind::Secondary, 0, buttons[i]) + 10;
    if (trailingW > 0) right -= trailingW + (buttons.empty() ? 0 : 10);
    return SDL_Rect{tx, rect.y, std::max(0, right - 6 - tx), rect.h};
}

SDL_Rect ListRow(SDL_Renderer* r, SDL_Rect rect, SDL_Texture* icon, const std::string& title, const std::string& sub,
                 const std::vector<std::string>& buttons, int focusedButton, bool focused, int touchIdBase,
                 const std::string& key, int trailingW, SDL_Color subColor, Uint32 subIcon) {
    const bool f = showFocus(focused);
    const bool onRow = f && (focusedButton < 0 || focusedButton >= (int)buttons.size());
    const SDL_Color accent = T().accentPrimary;
    const int rad = std::min(classRadius(radius::lg), rect.h / 3);
    if (onRow) {
        DrawGlow(r, rect, rad, 22, WithAlpha(accent, 75));
        FillRoundedRect(r, rect, rad, Mix(WithAlpha(T().backgroundDark, 200), WithAlpha(accent, 200), 0.12f));
        StrokeRoundedRect(r, rect, rad, 2, WithAlpha(accent, 180));
    } else {
        // The cursor on one of its buttons: the row stays lifted, the button shows the ring.
        FillRoundedRect(r, rect, rad, WithAlpha(hi(), f ? 24 : 15));
        StrokeRoundedRect(r, rect, rad, 1, WithAlpha(hi(), f ? 40 : 20));
    }
    addTouch(rect, touchIdBase);

    const int pad = ListRowPad(rect.h);
    if (icon) {
        const int s = rect.h - 2 * pad;
        const SDL_Rect ir{rect.x + pad, rect.y + pad, s, s};
        const int irad = classRadius(radius::md) - 2;
        if (SDL_Texture* rounded = copyOf(r, icon, s, s, irad, key)) SDL_RenderCopy(r, rounded, nullptr, &ir);
        else DrawFill(r, icon, ir, 255);
    }
    // Trailing buttons, right to left.
    const int bh = rowButtonH(rect.h);
    int right = rect.x + rect.w - ListRowTextInset(rect.h);
    for (int i = (int)buttons.size() - 1; i >= 0; --i) {
        const int bw = naturalWidth(bh, ButtonKind::Secondary, 0, buttons[i]);
        right -= bw;
        drawButton(r, right, rect.y + (rect.h - bh) / 2, bw, bh, ButtonKind::Secondary, 0, buttons[i],
                   f && i == focusedButton, touchIdBase >= 0 ? touchIdBase + 1 + i : -1, -1);
        right -= 10;
    }
    const SDL_Rect area = ListRowTextArea(rect, icon != nullptr, buttons, trailingW);
    const int tx = area.x, textW = area.w;
    TTF_Font* tf = fontOf(Style::Body, Weight::Bold);
    TTF_Font* sf = Font(Style::Caption);
    const int th = TextHeight(tf), sh = sub.empty() ? 0 : TextHeight(sf) + 2;
    int ty = rect.y + (rect.h - th - sh) / 2;
    DrawText(r, tf, Ellipsize(tf, title, textW), tx, ty, hi());
    if (!sub.empty()) {
        const SDL_Color sc = subColor.a > 0 ? subColor : lo();
        int sx = tx, sw = textW;
        if (subIcon) {
            const int d = TextHeight(sf);
            DrawIcon(r, subIcon, tx + d / 2, ty + th + 2 + d / 2, d, sc);
            sx += d + 4;
            sw -= d + 4;
        }
        DrawText(r, sf, Ellipsize(sf, sub, std::max(0, sw)), sx, ty + th + 2, sc);
    }
    return rect;
}

// ===================== Dialog ===================== //
SDL_Rect Dialog(SDL_Renderer* r, const std::string& title, const std::vector<std::string>& lines,
                const std::vector<std::string>& buttons, int focused, int touchIdBase, ButtonKind firstKind) {
    const LayoutInfo& L = Layout();
    DrawScrim(r);
    Touch::Block();
    const bool compact = L.cls == SizeClass::Compact;
    const int w = std::min(SCREEN_W - 2 * L.marginX, L.cls == SizeClass::TV ? 780 : 640);
    const int p = compact ? 24 : 32;
    const int textW = w - 2 * p;
    TTF_Font* tf = Font(Style::Heading);
    TTF_Font* bf = Font(Style::Body);
    std::vector<std::string> titleLines = WrapText(tf, title, textW);
    if (titleLines.size() > 2) { titleLines.resize(2); titleLines[1] = Ellipsize(tf, titleLines[1] + "\xE2\x80\xA6", textW); }
    std::vector<std::string> body;
    for (const auto& l : lines) for (auto& wl : WrapText(bf, l, textW)) body.push_back(wl);
    if (body.size() > 8) body.resize(8);
    const int titleLh = TextHeight(tf), lh = TextHeight(bf) + 6;

    // Buttons in a row at the bottom right, or stacked full width when they don't fit.
    const int bh = Kit().buttonH, gap = 12;
    auto kindOf = [&](size_t i) { return i == 0 ? firstKind : ButtonKind::Secondary; };
    int rowW = 0;
    for (size_t i = 0; i < buttons.size(); ++i) rowW += std::max(bh * 2, naturalWidth(bh, kindOf(i), 0, buttons[i])) + (i ? gap : 0);
    const bool stacked = rowW > textW;
    const int buttonsH = buttons.empty() ? 0 : stacked ? (int)buttons.size() * (bh + gap) - gap : bh;

    const int h = p + (int)titleLines.size() * titleLh + (body.empty() ? 0 : 10 + (int)body.size() * lh) +
                  (buttons.empty() ? 0 : 28 + buttonsH) + p;
    const SDL_Rect panel{(SCREEN_W - w) / 2, (SCREEN_H - h) / 2, w, h};
    DrawPanel(r, panel, classRadius(radius::xl));
    int y = panel.y + p;
    for (const auto& l : titleLines) { DrawText(r, tf, l, panel.x + p, y, hi()); y += titleLh; }
    if (!body.empty()) y += 10;
    for (const auto& l : body) { DrawText(r, bf, l, panel.x + p, y, lo()); y += lh; }
    const int by = panel.y + h - p - buttonsH;
    if (stacked) {
        for (size_t i = 0; i < buttons.size(); ++i)
            drawButton(r, panel.x + p, by + (int)i * (bh + gap), textW, bh, kindOf(i), 0, buttons[i], (int)i == focused,
                       touchIdBase >= 0 ? touchIdBase + (int)i : -1, -1);
    } else {
        int bx = panel.x + w - p - rowW;
        for (size_t i = 0; i < buttons.size(); ++i) {
            const int bw = std::max(bh * 2, naturalWidth(bh, kindOf(i), 0, buttons[i]));
            drawButton(r, bx, by, bw, bh, kindOf(i), 0, buttons[i], (int)i == focused,
                       touchIdBase >= 0 ? touchIdBase + (int)i : -1, -1);
            bx += bw + gap;
        }
    }
    return panel;
}

// ===================== Hint bar ===================== //
void HintBar(SDL_Renderer* r, const std::vector<Hint>& hints) {
    const LayoutInfo& L = Layout();
    // A finger, or the portrait tab bar (no controller): no buttons to name.
    if (TouchMode() || L.tabBarH > 0) return;
    if (!ShowsPadHints(L.desktop, UiUtils::PadConnected())) return;   // a PC without a controller
    TTF_Font* f = Font(Style::Label);
    const int d = Kit().glyph, glyphGap = d / 3, between = d * 22 / 24;
    const int hintH = L.footerH - L.tabBarH;                 // the tab bar, when shown, sits below the hints
    const int hintBottom = SCREEN_H - L.tabBarH;
    const int cy = hintBottom - hintH / 2;
    int total = 0;
    for (size_t i = 0; i < hints.size(); ++i)
        total += HintGlyphWidth(hints[i].button, d) + glyphGap + TextWidth(f, hints[i].label) + (i + 1 < hints.size() ? between : 0);
    // Narrow screens: only the glyphs when the labels don't fit.
    const bool labels = total <= SCREEN_W - 2 * L.marginX - 80;
    if (!labels) {
        total = 0;
        for (size_t i = 0; i < hints.size(); ++i) total += HintGlyphWidth(hints[i].button, d) + (i + 1 < hints.size() ? d * 2 / 3 : 0);
    }
    int x = SCREEN_W - L.marginX - total;
    const int textH = TextHeight(f);
    for (const auto& h : hints) {
        const int start = x;
        DrawHintGlyph(r, h.button, x, cy, d);
        x += HintGlyphWidth(h.button, d);
        if (labels) { x += glyphGap; x += DrawText(r, f, h.label, x, cy - textH / 2, soft()); }
        const int button = h.button == "A" ? BUTTON_A : h.button == "B" ? BUTTON_B : h.button == "X" ? BUTTON_X
                         : h.button == "Y" ? BUTTON_Y : -1;
        if (button >= 0) Touch::AddButton(SDL_Rect{start - 10, hintBottom - hintH, x - start + 20, hintH}, button);
        x += labels ? between : d * 2 / 3;
    }
}

}  // namespace ui
