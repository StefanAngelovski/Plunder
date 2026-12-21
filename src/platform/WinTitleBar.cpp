// Windows: the window has no system title bar; Plunder's top bar is the title bar instead. It moves
// the window (drag it; double-click maximises; Aero Snap and Win+arrows work as usual) and has
// minimise, maximise and close buttons (TopBar). Where no top bar is drawn (a portrait window, before
// the first frame) and in full screen, the system frame is there as usual.
// Elsewhere: the system's own window frame (OwnTitleBar false, the rest no-ops).
#include "Platform.h"
#include <SDL2/SDL.h>

#if defined(PLUNDER_PLATFORM_WINDOWS)
#include <windows.h>
#include <SDL2/SDL_syswm.h>
#include <mutex>

namespace Platform {
namespace {
std::mutex g_mutex;
SDL_Window* g_window = nullptr;
int g_height = 0;                   // the top bar's height, window coordinates (0 = none)
std::vector<SDL_Rect> g_buttons;    // the parts of it that take clicks
WNDPROC g_sdlProc = nullptr;

bool borderless(SDL_Window* w) {
    const Uint32 f = SDL_GetWindowFlags(w);
    return (f & SDL_WINDOW_BORDERLESS) && !(f & SDL_WINDOW_FULLSCREEN);
}

// Where a point of the window is: an edge resizes it (not while maximised), the top bar outside its
// buttons drags it, the rest is Plunder's.
SDL_HitTestResult hitTest(SDL_Window* w, const SDL_Point* p, void*) {
    if (!borderless(w)) return SDL_HITTEST_NORMAL;
    int ww = 0, wh = 0;
    SDL_GetWindowSize(w, &ww, &wh);
    if (!(SDL_GetWindowFlags(w) & SDL_WINDOW_MAXIMIZED)) {
        const int e = 6, c = 12;   // the edge, a little wider at the corners
        const bool left = p->x < e, right = p->x >= ww - e, top = p->y < 4, bottom = p->y >= wh - e;
        const bool nearL = p->x < c, nearR = p->x >= ww - c, nearT = p->y < c, nearB = p->y >= wh - c;
        if ((top && nearL) || (left && nearT)) return SDL_HITTEST_RESIZE_TOPLEFT;
        if ((top && nearR) || (right && nearT)) return SDL_HITTEST_RESIZE_TOPRIGHT;
        if ((bottom && nearL) || (left && nearB)) return SDL_HITTEST_RESIZE_BOTTOMLEFT;
        if ((bottom && nearR) || (right && nearB)) return SDL_HITTEST_RESIZE_BOTTOMRIGHT;
        if (top) return SDL_HITTEST_RESIZE_TOP;
        if (bottom) return SDL_HITTEST_RESIZE_BOTTOM;
        if (left) return SDL_HITTEST_RESIZE_LEFT;
        if (right) return SDL_HITTEST_RESIZE_RIGHT;
    }
    std::lock_guard<std::mutex> lock(g_mutex);
    if (p->y < 0 || p->y >= g_height) return SDL_HITTEST_NORMAL;
    for (const SDL_Rect& b : g_buttons)
        if (SDL_PointInRect(p, &b)) return SDL_HITTEST_NORMAL;
    return SDL_HITTEST_DRAGGABLE;
}

// A maximised window with no frame would hang over the screen's edges by the frame's width
// (Windows sizes it as if the frame were there): keep it on the monitor's work area instead.
LRESULT CALLBACK windowProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (msg == WM_NCCALCSIZE && wParam == TRUE && g_window && borderless(g_window) && IsZoomed(hwnd)) {
        MONITORINFO mi{};
        mi.cbSize = sizeof mi;
        if (GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &mi)) {
            reinterpret_cast<NCCALCSIZE_PARAMS*>(lParam)->rgrc[0] = mi.rcWork;
            return 0;
        }
    }
    return CallWindowProcW(g_sdlProc, hwnd, msg, wParam, lParam);
}
}  // namespace

bool OwnTitleBar() { return true; }

void AttachTitleBar(SDL_Window* window) {
    g_window = window;
    if (!window) return;
    // SDL's frameless window with the caption and sizing styles kept (it still takes away the frame):
    // Aero Snap, double-click to maximise, minimise and maximise animations, Win+arrows.
    SDL_SetHint("SDL_BORDERLESS_WINDOWED_STYLE", "1");
    SDL_SetHint("SDL_BORDERLESS_RESIZABLE_STYLE", "1");
    SDL_SetWindowHitTest(window, hitTest, nullptr);
    SDL_SysWMinfo info;
    SDL_VERSION(&info.version);
    if (SDL_GetWindowWMInfo(window, &info) && info.subsystem == SDL_SYSWM_WINDOWS && !g_sdlProc) {
        HWND hwnd = info.info.win.window;
        g_sdlProc = reinterpret_cast<WNDPROC>(GetWindowLongPtrW(hwnd, GWLP_WNDPROC));
        if (g_sdlProc) SetWindowLongPtrW(hwnd, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(windowProc));
    }
}

void SetTitleBar(int height, const std::vector<SDL_Rect>& buttons) {
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        g_height = height;
        g_buttons = buttons;
    }
    if (!g_window || (SDL_GetWindowFlags(g_window) & SDL_WINDOW_FULLSCREEN)) return;
    // No top bar drawn (a portrait window): the system frame comes back, so the window can still move.
    const bool frameless = (SDL_GetWindowFlags(g_window) & SDL_WINDOW_BORDERLESS) != 0;
    if (frameless != (height > 0)) SDL_SetWindowBordered(g_window, height > 0 ? SDL_FALSE : SDL_TRUE);
}

void TitleBarButton(TitleButton button) {
    if (!g_window) return;
    switch (button) {
        case TitleButton::Minimise: SDL_MinimizeWindow(g_window); break;
        case TitleButton::Maximise:
            if (SDL_GetWindowFlags(g_window) & SDL_WINDOW_MAXIMIZED) SDL_RestoreWindow(g_window);
            else SDL_MaximizeWindow(g_window);
            break;
        case TitleButton::Close: {
            SDL_Event quit{};
            quit.type = SDL_QUIT;
            SDL_PushEvent(&quit);
            break;
        }
    }
}

bool TitleBarMaximised() { return g_window && (SDL_GetWindowFlags(g_window) & SDL_WINDOW_MAXIMIZED); }

}  // namespace Platform

#else

namespace Platform {
bool OwnTitleBar() { return false; }
void AttachTitleBar(SDL_Window*) {}
void SetTitleBar(int, const std::vector<SDL_Rect>&) {}
void TitleBarButton(TitleButton) {}
bool TitleBarMaximised() { return false; }
}  // namespace Platform

#endif
