#include "include/Touch.h"

#include <vector>

namespace Touch {
namespace {
struct Target {
    SDL_Rect rect;
    Hit hit;
};
std::vector<Target> g_targets;
bool g_hasBar = false;
SDL_Rect g_bar{0, 0, 0, 0};
int g_originY = 0;
SDL_Rect moved(SDL_Rect r) { r.y += g_originY; return r; }
}  // namespace

void SetOriginY(int y) { g_originY = y; }
int OriginY() { return g_originY; }

void BeginFrame() { g_targets.clear(); g_hasBar = false; }

void AddScrollbar(const SDL_Rect& track) { g_bar = moved(track); g_hasBar = true; }

bool ScrollbarAt(int x, int y, SDL_Rect& track) {
    if (!g_hasBar) return false;
    const SDL_Rect hit{g_bar.x - 28, g_bar.y - 10, g_bar.w + 44, g_bar.h + 20};   // finger-sized
    SDL_Point p{x, y};
    if (!SDL_PointInRect(&p, &hit)) return false;
    track = g_bar;
    return true;
}

void AddItem(const SDL_Rect& rect, int id) {
    Target t{moved(rect), {}};
    t.hit.kind = Hit::Item;
    t.hit.value = id;
    g_targets.push_back(t);
}

void AddButton(const SDL_Rect& rect, int button) {
    Target t{moved(rect), {}};
    t.hit.kind = Hit::Button;
    t.hit.value = button;
    g_targets.push_back(t);
}

void Block() { g_targets.clear(); g_hasBar = false; }

namespace { SDL_Point g_lastTap{0, 0}; }
SDL_Point LastTap() { return g_lastTap; }

bool HoverAt(int x, int y, SDL_Rect& rect) {
    SDL_Point p{x, y};
    for (auto it = g_targets.rbegin(); it != g_targets.rend(); ++it)
        if (SDL_PointInRect(&p, &it->rect)) { rect = it->rect; return true; }
    return false;
}

Hit HitTest(int x, int y) {
    SDL_Point p{x, y};
    g_lastTap = p;
    for (auto it = g_targets.rbegin(); it != g_targets.rend(); ++it)
        if (SDL_PointInRect(&p, &it->rect)) return it->hit;
    return {};
}

}  // namespace Touch
