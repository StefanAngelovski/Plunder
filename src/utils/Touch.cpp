#include "include/Touch.h"

#include <vector>

namespace Touch {
namespace {
struct Target {
    SDL_Rect rect;
    Hit hit;
};
std::vector<Target> g_targets;
}  // namespace

void BeginFrame() { g_targets.clear(); }

void AddItem(const SDL_Rect& rect, int id) {
    Target t{rect, {}};
    t.hit.kind = Hit::Item;
    t.hit.value = id;
    g_targets.push_back(t);
}

void AddButton(const SDL_Rect& rect, int button) {
    Target t{rect, {}};
    t.hit.kind = Hit::Button;
    t.hit.value = button;
    g_targets.push_back(t);
}

void Block() { g_targets.clear(); }

Hit HitTest(int x, int y) {
    SDL_Point p{x, y};
    for (auto it = g_targets.rbegin(); it != g_targets.rend(); ++it)
        if (SDL_PointInRect(&p, &it->rect)) return it->hit;
    return {};
}

}  // namespace Touch
