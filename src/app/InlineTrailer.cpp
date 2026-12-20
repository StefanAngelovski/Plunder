#include "InlineTrailer.h"
#include <cmath>
#include "../platform/Platform.h"
#include "../ui/Layout.h"

namespace InlineTrailer {

namespace {
struct State {
    bool wanted = false;      // Want() was called this frame
    Request want;
    ui::PxRect px{0, 0, 0, 0};
    int radiusPx = 0;
    bool shown = false;
    std::string shownKey;
    ui::PxRect shownPx{0, 0, 0, 0};
    bool backgrounded = false;
};
State& S() { static State s; return s; }
}  // namespace

bool Supported() { return Platform::CanPlayInlineTrailers(); }

void Want(SDL_Renderer* renderer, const Request& request) {
    State& s = S();
    if (!Supported() || s.backgrounded || !renderer) return;
    int outW = 0, outH = 0, logW = 0, logH = 0;
    if (SDL_GetRendererOutputSize(renderer, &outW, &outH) != 0) return;
    SDL_RenderGetLogicalSize(renderer, &logW, &logH);
    if (logW <= 0 || logH <= 0) { logW = outW; logH = outH; }
    // The screen is drawn below the top bar (a PC window): the art is that much further down the window.
    s.px = ui::UnitRectToPixels({request.art.x, request.art.y + ui::Layout().topBarH, request.art.w, request.art.h}, outW, outH, logW, logH);
    s.radiusPx = (int)std::lround(request.radius * ui::UnitScale(outW, outH, logW, logH));
    s.want = request;
    s.wanted = true;
}

void Hide() {
    State& s = S();
    s.wanted = false;
    if (!s.shown) return;
    s.shown = false;
    Platform::HideInlineTrailer();
}

void EndFrame(bool menuOpen) {
    State& s = S();
    const bool want = s.wanted && !menuOpen && !s.backgrounded && s.px.w > 0 && s.px.h > 0;
    s.wanted = false;
    if (!want) {
        if (s.shown) { s.shown = false; Platform::HideInlineTrailer(); }
        return;
    }
    const bool same = s.shown && s.shownKey == s.want.key && s.shownPx.x == s.px.x && s.shownPx.y == s.px.y &&
                      s.shownPx.w == s.px.w && s.shownPx.h == s.px.h;
    if (same) return;
    Platform::ShowInlineTrailer(s.px.x, s.px.y, s.px.w, s.px.h, s.radiusPx, s.want.url, s.want.youtubeId);
    s.shown = true;
    s.shownKey = s.want.key;
    s.shownPx = s.px;
}

void SetBackgrounded(bool backgrounded) {
    S().backgrounded = backgrounded;
    if (backgrounded) Hide();
}

bool Backgrounded() { return S().backgrounded; }

}  // namespace InlineTrailer
