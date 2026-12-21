#include "LinuxWeb.h"

#if defined(PLUNDER_PLATFORM_LINUX)
#include <SDL2/SDL.h>
#include <SDL2/SDL_syswm.h>
#include <gtk/gtk.h>
#include <gdk/gdkx.h>
#include <libsoup/soup.h>
#include <webkit2/webkit2.h>
#include <algorithm>
#include <cmath>
#include <memory>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <set>
#include <thread>
#include <vector>
#include "WebPages.h"

// Xlib (through gdkx.h) defines None, which WebPointer::Action::None also is.
#undef None

namespace LinuxWeb {
namespace {

struct Page {
    GtkWidget* window = nullptr;   // popup window, child of the SDL window
    GtkWidget* view = nullptr;     // WebKitWebView
    GtkWidget* closeButton = nullptr;
    GtkWidget* pointer = nullptr;  // drawing area over the page
    WebPointer::Mode mode = WebPointer::Mode::Page;
    int id = 0;
    std::function<void()> onLoaded, onClosed;
};

struct State {
    bool tried = false, ok = false;
    SDL_Window* sdl = nullptr;
    GdkWindow* parent = nullptr;          // the SDL window, as GDK sees it
    WebKitWebContext* context = nullptr;  // ephemeral: cookies and storage in memory only
    std::thread::id mainThread;
    Page page;
    // The card trailer.
    GtkWidget* inlineWindow = nullptr;
    GtkWidget* inlineView = nullptr;
    bool inlinePlaying = false;
    // The pointer and the sticks.
    WebPointer::Pointer ptr{0, 0};
    bool pointerShown = false;
    float leftX = 0, leftY = 0, rightY = 0, dpadX = 0, dpadY = 0;
    std::set<int> buttonsDown;    // pressed while a page was open: their release is the page's too
    bool keyEscDown = false;
    bool clickHeld = false;
    Uint32 lastPump = 0;
    int lastW = 0, lastH = 0;
    // Calls made from other threads, run at the next Pump.
    std::mutex queueMutex;
    std::vector<std::function<void()>> queue;
};
State& S() { static State* s = new State; return *s; }   // never destroyed (Platform::Quit _Exits)

bool onMainThread() { return std::this_thread::get_id() == S().mainThread; }
void runOnMain(std::function<void()> f) {
    if (onMainThread()) { f(); return; }
    std::lock_guard<std::mutex> lock(S().queueMutex);
    S().queue.push_back(std::move(f));
}

void windowSize(int& w, int& h) {
    w = 1280; h = 720;
    if (S().sdl) SDL_GetWindowSize(S().sdl, &w, &h);
}

WebKitWebView* view() { return S().page.view ? WEBKIT_WEB_VIEW(S().page.view) : nullptr; }

// ---- Synthesised pointer input (real input to WebKit: the page sees isTrusted events) ----
GdkDevice* pointerDevice() {
    return gdk_seat_get_pointer(gdk_display_get_default_seat(gdk_display_get_default()));
}
// The pointer position (window coordinates) in the web view's GdkWindow; false outside it.
bool inView(double& x, double& y) {
    Page& p = S().page;
    if (!p.view) return false;
    int vx = 0, vy = 0;
    if (!gtk_widget_translate_coordinates(p.window, p.view, (int)S().ptr.x, (int)S().ptr.y, &vx, &vy)) return false;
    GtkAllocation a;
    gtk_widget_get_allocation(p.view, &a);
    if (vx < 0 || vy < 0 || vx >= a.width || vy >= a.height) return false;
    x = vx; y = vy;
    return true;
}
void sendMotion() {
    double x, y;
    GdkWindow* gw = view() ? gtk_widget_get_window(S().page.view) : nullptr;
    if (!gw || !inView(x, y)) return;
    GdkEvent* e = gdk_event_new(GDK_MOTION_NOTIFY);
    e->motion.window = GDK_WINDOW(g_object_ref(gw));
    e->motion.x = x; e->motion.y = y;
    e->motion.time = GDK_CURRENT_TIME;
    e->motion.state = S().clickHeld ? GDK_BUTTON1_MASK : 0;
    gdk_event_set_device(e, pointerDevice());
    gtk_main_do_event(e);
    gdk_event_free(e);
}
void sendButton(bool press) {
    double x, y;
    GdkWindow* gw = view() ? gtk_widget_get_window(S().page.view) : nullptr;
    if (!gw || !inView(x, y)) return;
    GdkEvent* e = gdk_event_new(press ? GDK_BUTTON_PRESS : GDK_BUTTON_RELEASE);
    e->button.window = GDK_WINDOW(g_object_ref(gw));
    e->button.x = x; e->button.y = y;
    e->button.button = 1;
    e->button.time = GDK_CURRENT_TIME;
    e->button.state = press ? 0 : GDK_BUTTON1_MASK;
    gdk_event_set_device(e, pointerDevice());
    gtk_main_do_event(e);
    gdk_event_free(e);
}
void sendScroll(float pixels) {
    double x, y;
    GdkWindow* gw = view() ? gtk_widget_get_window(S().page.view) : nullptr;
    if (!gw || !inView(x, y)) return;
    GdkEvent* e = gdk_event_new(GDK_SCROLL);
    e->scroll.window = GDK_WINDOW(g_object_ref(gw));
    e->scroll.x = x; e->scroll.y = y;
    e->scroll.direction = GDK_SCROLL_SMOOTH;
    e->scroll.delta_y = pixels / 40.0;   // WebKit scrolls 40 px per unit
    e->scroll.time = GDK_CURRENT_TIME;
    gdk_event_set_device(e, pointerDevice());
    gtk_main_do_event(e);
    gdk_event_free(e);
}
// The pointer over the bar's Close button (checks).
bool overCloseButton() {
    Page& p = S().page;
    if (!p.closeButton) return false;
    int bx = 0, by = 0;
    if (!gtk_widget_translate_coordinates(p.window, p.closeButton, (int)S().ptr.x, (int)S().ptr.y, &bx, &by)) return false;
    GtkAllocation a;
    gtk_widget_get_allocation(p.closeButton, &a);
    return bx >= 0 && by >= 0 && bx < a.width && by < a.height;
}

// ---- The pointer's look: a ring in the app's accent, with a dark outline ----
gboolean drawPointer(GtkWidget*, cairo_t* cr, gpointer) {
    if (!S().pointerShown) return FALSE;
    const double x = S().ptr.x, y = S().ptr.y;
    cairo_set_line_width(cr, 5);
    cairo_set_source_rgba(cr, 0, 0, 0, 0.55);
    cairo_arc(cr, x, y, 12, 0, 2 * M_PI);
    cairo_stroke(cr);
    cairo_set_line_width(cr, 3);
    cairo_set_source_rgb(cr, 0x2d / 255.0, 0xd4 / 255.0, 0xbf / 255.0);
    cairo_arc(cr, x, y, 12, 0, 2 * M_PI);
    cairo_stroke(cr);
    cairo_set_source_rgb(cr, 1, 1, 1);
    cairo_arc(cr, x, y, 3, 0, 2 * M_PI);
    cairo_fill(cr);
    return FALSE;
}
// The real mouse moved over the page: hide the controller pointer.
gboolean onRealMotion(GtkWidget*, GdkEventMotion* e, gpointer) {
    if (e->send_event == 0 && S().pointerShown && e->device != nullptr && gdk_device_get_source(e->device) != GDK_SOURCE_KEYBOARD) {
        // Synthesised motion carries our exact position; real motion elsewhere hides the ring.
        double x, y;
        if (!(inView(x, y) && std::fabs(x - e->x) < 0.5 && std::fabs(y - e->y) < 0.5)) {
            S().pointerShown = false;
            if (S().page.pointer) gtk_widget_queue_draw(S().page.pointer);
        }
    }
    return FALSE;
}

// ---- Page lifetime ----
void destroyPage() {
    Page& p = S().page;
    if (!p.window) return;
    SDL_Log("[LinuxWeb] page %d closed", p.id);
    GtkWidget* w = p.window;
    std::function<void()> closed = std::move(p.onClosed);
    if (p.view) webkit_web_view_load_uri(WEBKIT_WEB_VIEW(p.view), "about:blank");   // stops media at once
    p = Page{};
    gtk_widget_destroy(w);
    S().clickHeld = false;
    S().pointerShown = false;
    if (S().sdl) SDL_RaiseWindow(S().sdl);   // keyboard back to the app
    if (closed) closed();
}

// B / Esc: back in a page's history, else close (trailers and the download screen just close).
void backOrClose() {
    if (S().page.mode == WebPointer::Mode::Page && view() && webkit_web_view_can_go_back(view())) webkit_web_view_go_back(view());
    else destroyPage();
}

// Keys reach the page's window while the mouse is over it (X sends them to the window under the
// pointer): Esc goes back / closes, F11 still switches full screen; the rest is the page's (typing).
gboolean onPageKey(GtkWidget*, GdkEventKey* e, gpointer) {
    if (e->keyval == GDK_KEY_Escape) { backOrClose(); return TRUE; }
    if (e->keyval == GDK_KEY_F11 && S().sdl) {
        const bool full = SDL_GetWindowFlags(S().sdl) & SDL_WINDOW_FULLSCREEN_DESKTOP;
        SDL_SetWindowFullscreen(S().sdl, full ? 0 : SDL_WINDOW_FULLSCREEN_DESKTOP);
        return TRUE;
    }
    return FALSE;
}

// A page that can't load shows why, instead of staying blank.
gboolean onLoadFailed(WebKitWebView* v, WebKitLoadEvent, gchar* uri, GError* error, gpointer) {
    if (g_error_matches(error, WEBKIT_NETWORK_ERROR, WEBKIT_NETWORK_ERROR_CANCELLED) ||
        g_error_matches(error, WEBKIT_POLICY_ERROR, WEBKIT_POLICY_ERROR_FRAME_LOAD_INTERRUPTED_BY_POLICY_CHANGE))
        return FALSE;
    SDL_Log("[LinuxWeb] page failed to load: %s", error ? error->message : "?");
    const std::string html =
        "<!DOCTYPE html><html><body style=\"margin:0;height:100vh;display:flex;align-items:center;justify-content:center;"
        "background:#051216;color:#e6f4f1;font:18px system-ui,sans-serif;text-align:center\"><div>"
        "<div style=\"font-size:24px;font-weight:700;margin-bottom:8px\">Couldn't open the page</div>"
        "<div style=\"color:#8fb0ab\">Check the internet connection, then try again. B closes.</div></div></body></html>";
    webkit_web_view_load_alternate_html(v, html.c_str(), uri, nullptr);
    return TRUE;
}

void onLoadChanged(WebKitWebView* v, WebKitLoadEvent ev, gpointer) {
    if (ev == WEBKIT_LOAD_FINISHED) SDL_Log("[LinuxWeb] page loaded");
    if (ev != WEBKIT_LOAD_FINISHED || v != view()) return;
    if (S().page.onLoaded) {
        auto f = S().page.onLoaded;   // may close the page
        f();
    }
}
gboolean onDecide(WebKitWebView*, WebKitPolicyDecision* d, WebKitPolicyDecisionType type, gpointer) {
    if (type != WEBKIT_POLICY_DECISION_TYPE_NAVIGATION_ACTION) return FALSE;
    WebKitNavigationAction* a = webkit_navigation_policy_decision_get_navigation_action(WEBKIT_NAVIGATION_POLICY_DECISION(d));
    const char* uri = webkit_uri_request_get_uri(webkit_navigation_action_get_request(a));
    if (uri && std::strcmp(uri, "plunder:close") == 0) {
        webkit_policy_decision_ignore(d);
        g_idle_add([](gpointer) -> gboolean { destroyPage(); return G_SOURCE_REMOVE; }, nullptr);
        return TRUE;
    }
    return FALSE;
}

bool gpuAllowed() {
    const char* e = std::getenv("PLUNDER_WEB_GPU");
    return e && *e == '1';
}

GtkWidget* newView() {
    WebKitWebsitePolicies* policies = webkit_website_policies_new_with_policies("autoplay", WEBKIT_AUTOPLAY_ALLOW, nullptr);
    GtkWidget* v = GTK_WIDGET(g_object_new(WEBKIT_TYPE_WEB_VIEW, "web-context", S().context, "website-policies", policies, nullptr));
    g_object_unref(policies);
    WebKitSettings* st = webkit_web_view_get_settings(WEBKIT_WEB_VIEW(v));
    webkit_settings_set_enable_javascript(st, TRUE);
    webkit_settings_set_media_playback_requires_user_gesture(st, FALSE);
    webkit_settings_set_enable_fullscreen(st, FALSE);
    // Drawn without the GPU: inside another program's X window, GPU compositing leaves pages blank
    // (grey) on some drivers. PLUNDER_WEB_GPU=1 keeps WebKit's default.
    if (!gpuAllowed()) webkit_settings_set_hardware_acceleration_policy(st, WEBKIT_HARDWARE_ACCELERATION_POLICY_NEVER);
    g_signal_connect(v, "web-process-terminated", G_CALLBACK(+[](WebKitWebView*, WebKitWebProcessTerminationReason r, gpointer) {
        SDL_Log("[LinuxWeb] the page's web process ended (%s)", r == WEBKIT_WEB_PROCESS_CRASHED ? "crashed"
                : r == WEBKIT_WEB_PROCESS_EXCEEDED_MEMORY_LIMIT ? "out of memory" : "terminated");
    }), nullptr);
    // No pop-up windows: the "create" signal isn't handled, so window.open opens nothing.
    return v;
}

// A popup GTK window made a child of the SDL window at (x, y, w, h).
// Moved into the SDL window by X itself (as a window manager moves windows into its frames), not by
// gdk_window_reparent: that makes it a GDK child of a foreign window, which has no frame clock, and
// WebKit then never shows a frame (pages stay blank: white or grey) under a compositing window
// manager such as GNOME's. No frame sync either: the compositor doesn't manage this window, so it
// never reports a frame drawn and GTK would wait for it forever.
GtkWidget* childWindow(int x, int y, int w, int h) {
    GtkWidget* win = gtk_window_new(GTK_WINDOW_POPUP);
    gtk_window_set_default_size(GTK_WINDOW(win), w, h);
    gtk_widget_set_size_request(win, w, h);
    gtk_widget_realize(win);
    GdkWindow* gw = gtk_widget_get_window(win);
    gdk_x11_window_set_frame_sync_enabled(gw, FALSE);
    Display* xd = GDK_DISPLAY_XDISPLAY(gdk_window_get_display(gw));
    XReparentWindow(xd, GDK_WINDOW_XID(gw), GDK_WINDOW_XID(S().parent), x, y);
    XSync(xd, False);
    return win;
}

void applyCss() {
    GtkCssProvider* css = gtk_css_provider_new();
    gtk_css_provider_load_from_data(css,
        ".plunder-bar { background: #0b2126; padding: 8px 12px; }"
        ".plunder-bar label { color: #e6f4f1; font-size: 15px; }"
        ".plunder-bar button { background: #2dd4bf; background-image: none; border: none; box-shadow: none; border-radius: 8px; padding: 6px 16px; }"
        ".plunder-bar button label { color: #04201c; font-weight: bold; }",
        -1, nullptr);
    gtk_style_context_add_provider_for_screen(gdk_screen_get_default(), GTK_STYLE_PROVIDER(css), GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
    g_object_unref(css);
}

void openPage(WebPointer::Mode mode, const std::string& barTitle, std::function<void()> onLoaded, std::function<void()> onClosed) {
    destroyPage();   // the old page reports closed first, as on Android
    HideInline();
    int w, h;
    windowSize(w, h);
    S().lastW = w; S().lastH = h;
    static int nextId = 0;
    Page& p = S().page;
    p.id = ++nextId;
    p.mode = mode;
    SDL_Log("[LinuxWeb] page %d opened (mode %d)", p.id, (int)mode);
    p.onLoaded = std::move(onLoaded);
    p.onClosed = std::move(onClosed);
    p.window = childWindow(0, 0, w, h);
    GtkWidget* overlay = gtk_overlay_new();
    GtkWidget* box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    if (!barTitle.empty()) {
        GtkWidget* bar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
        gtk_style_context_add_class(gtk_widget_get_style_context(bar), "plunder-bar");
        GtkWidget* label = gtk_label_new(barTitle.c_str());
        gtk_label_set_xalign(GTK_LABEL(label), 0);
        gtk_box_pack_start(GTK_BOX(bar), label, TRUE, TRUE, 0);
        p.closeButton = gtk_button_new_with_label("Close  (B)");
        g_signal_connect(p.closeButton, "clicked", G_CALLBACK(+[](GtkButton*, gpointer) { destroyPage(); }), nullptr);
        gtk_box_pack_end(GTK_BOX(bar), p.closeButton, FALSE, FALSE, 0);
        gtk_box_pack_start(GTK_BOX(box), bar, FALSE, FALSE, 0);
    }
    p.view = newView();
    g_signal_connect(p.view, "load-changed", G_CALLBACK(onLoadChanged), nullptr);
    g_signal_connect(p.view, "decide-policy", G_CALLBACK(onDecide), nullptr);
    g_signal_connect(p.view, "load-failed", G_CALLBACK(onLoadFailed), nullptr);
    g_signal_connect(p.window, "key-press-event", G_CALLBACK(onPageKey), nullptr);
    gtk_widget_add_events(p.view, GDK_POINTER_MOTION_MASK);
    g_signal_connect(p.view, "motion-notify-event", G_CALLBACK(onRealMotion), nullptr);
    gtk_box_pack_start(GTK_BOX(box), p.view, TRUE, TRUE, 0);
    gtk_container_add(GTK_CONTAINER(overlay), box);
    if (mode == WebPointer::Mode::Page) {
        p.pointer = gtk_drawing_area_new();
        g_signal_connect(p.pointer, "draw", G_CALLBACK(drawPointer), nullptr);
        gtk_overlay_add_overlay(GTK_OVERLAY(overlay), p.pointer);
        gtk_overlay_set_overlay_pass_through(GTK_OVERLAY(overlay), p.pointer, TRUE);
    }
    gtk_container_add(GTK_CONTAINER(p.window), overlay);
    gtk_widget_show_all(p.window);
    if (p.pointer) {   // the pointer must never take the mouse
        cairo_region_t* none = cairo_region_create();
        gtk_widget_input_shape_combine_region(p.pointer, none);
        cairo_region_destroy(none);
    }
    S().ptr = {w / 2.0f, h / 2.0f};
    S().pointerShown = false;
    S().clickHeld = false;
}

// A region of the rect with rounded corners (one rectangle per row of the corners).
cairo_region_t* roundedRegion(int w, int h, int r) {
    cairo_region_t* reg = cairo_region_create();
    r = std::max(0, std::min(r, std::min(w, h) / 2));
    for (int row = 0; row < h; ++row) {
        int inset = 0;
        const int dy = row < r ? r - row : (row >= h - r ? row - (h - r - 1) : 0);
        if (dy > 0) inset = r - (int)std::floor(std::sqrt((double)r * r - (double)(dy - 0.5) * (dy - 0.5)));
        const cairo_rectangle_int_t span{inset, row, w - 2 * inset, 1};
        if (span.width > 0) cairo_region_union_rectangle(reg, &span);
    }
    return reg;
}

// "playing" from the card trailer: the video runs, show it over the art.
void onInlineMessage(WebKitUserContentManager*, WebKitJavascriptResult*, gpointer) {
    S().inlinePlaying = true;
    if (S().inlineWindow) gdk_window_show_unraised(gtk_widget_get_window(S().inlineWindow));
}

}  // namespace

void Attach(SDL_Window* window) {
    State& s = S();
    if (!window) {
        if (!s.ok) return;
        HideInline();
        destroyPage();
        while (gtk_events_pending()) gtk_main_iteration_do(FALSE);
        gdk_display_flush(gdk_display_get_default());
        s.sdl = nullptr;
        s.ok = false;
        return;
    }
    s.mainThread = std::this_thread::get_id();
    if (s.tried) { s.sdl = window; s.ok = s.parent != nullptr; return; }
    s.tried = true;
    SDL_SysWMinfo info;
    SDL_VERSION(&info.version);
    if (!SDL_GetWindowWMInfo(window, &info) || info.subsystem != SDL_SYSWM_X11) {
        SDL_Log("[LinuxWeb] not on X11: no built-in browser");
        return;
    }
    if (!std::getenv("DISPLAY")) return;
    gdk_set_allowed_backends("x11");
    // WebKit's GPU frame sharing (DMA-BUF) shows blank pages under XWayland on some drivers (NVIDIA).
    if (!gpuAllowed()) setenv("WEBKIT_DISABLE_DMABUF_RENDERER", "1", 0);
    if (!gtk_init_check(nullptr, nullptr)) {
        SDL_Log("[LinuxWeb] GTK failed to start: no built-in browser");
        return;
    }
    s.parent = gdk_x11_window_foreign_new_for_display(gdk_display_get_default(), (Window)info.info.x11.window);
    if (!s.parent) return;
    s.context = webkit_web_context_new_ephemeral();
    applyCss();
    s.sdl = window;
    s.ok = true;
    s.lastPump = SDL_GetTicks();
    SDL_Log("[LinuxWeb] built-in browser ready");
}

bool Available() { return S().ok; }

void Pump() {
    State& s = S();
    if (!s.ok) return;
    std::vector<std::function<void()>> queued;
    {
        std::lock_guard<std::mutex> lock(s.queueMutex);
        queued.swap(s.queue);
    }
    for (auto& f : queued) f();
    const Uint32 now = SDL_GetTicks();
    const float dt = std::min(0.05f, (now - s.lastPump) / 1000.0f);
    s.lastPump = now;
    if (s.page.window) {
        int w, h;
        windowSize(w, h);
        if (w != s.lastW || h != s.lastH) {   // the app window was resized / went full screen
            s.lastW = w; s.lastH = h;
            gtk_widget_set_size_request(s.page.window, w, h);
            gtk_window_resize(GTK_WINDOW(s.page.window), w, h);
        }
        if (s.page.mode == WebPointer::Mode::Page) {
            const WebPointer::Pointer before = s.ptr;
            s.ptr = WebPointer::Move(s.ptr, s.leftX, s.leftY, s.dpadX, s.dpadY, dt, w, h);
            if (s.ptr.x != before.x || s.ptr.y != before.y) {
                s.pointerShown = true;
                sendMotion();
                if (s.page.pointer) gtk_widget_queue_draw(s.page.pointer);
            }
            const float scroll = WebPointer::ScrollPixels(s.rightY, dt);
            if (scroll != 0) sendScroll(scroll);
        }
    }
    while (gtk_events_pending()) gtk_main_iteration_do(FALSE);
}

bool HandleEvent(const SDL_Event& e) {
    State& s = S();
    if (!s.ok) return false;
    const bool open = s.page.window != nullptr;
    switch (e.type) {
        case SDL_CONTROLLERBUTTONDOWN: {
            if (!open) return false;
            const int b = e.cbutton.button;
            s.buttonsDown.insert(b);
            switch (b) {
                case SDL_CONTROLLER_BUTTON_DPAD_LEFT: s.dpadX = -1; return true;
                case SDL_CONTROLLER_BUTTON_DPAD_RIGHT: s.dpadX = 1; return true;
                case SDL_CONTROLLER_BUTTON_DPAD_UP: s.dpadY = -1; return true;
                case SDL_CONTROLLER_BUTTON_DPAD_DOWN: s.dpadY = 1; return true;
                default: break;
            }
            switch (WebPointer::ForButton(s.page.mode, b)) {
                case WebPointer::Action::Click:
                    if (overCloseButton()) { destroyPage(); return true; }
                    s.pointerShown = true;
                    sendMotion();
                    sendButton(true);
                    s.clickHeld = true;
                    break;
                case WebPointer::Action::Back: backOrClose(); break;
                case WebPointer::Action::Close: destroyPage(); break;
                case WebPointer::Action::PlayPause: RunJs("window.togglePlay&&togglePlay()"); break;
                case WebPointer::Action::Mute: RunJs("window.toggleMute&&toggleMute()"); break;
                case WebPointer::Action::None: break;
            }
            return true;
        }
        case SDL_CONTROLLERBUTTONUP: {
            const int b = e.cbutton.button;
            if (!s.buttonsDown.erase(b)) return false;   // pressed before the page opened: the app's
            if (b == SDL_CONTROLLER_BUTTON_DPAD_LEFT || b == SDL_CONTROLLER_BUTTON_DPAD_RIGHT) s.dpadX = 0;
            if (b == SDL_CONTROLLER_BUTTON_DPAD_UP || b == SDL_CONTROLLER_BUTTON_DPAD_DOWN) s.dpadY = 0;
            if (open && s.clickHeld && b == SDL_CONTROLLER_BUTTON_A) {
                sendButton(false);
                s.clickHeld = false;
            }
            return true;
        }
        case SDL_CONTROLLERAXISMOTION: {
            const float v = e.caxis.value / 32767.0f;
            if (e.caxis.axis == SDL_CONTROLLER_AXIS_LEFTX) s.leftX = v;
            else if (e.caxis.axis == SDL_CONTROLLER_AXIS_LEFTY) s.leftY = v;
            else if (e.caxis.axis == SDL_CONTROLLER_AXIS_RIGHTY) s.rightY = v;
            return open;
        }
        case SDL_KEYDOWN:
            if (!open) return false;
            if (e.key.keysym.sym == SDLK_ESCAPE && !e.key.repeat) {
                s.keyEscDown = true;
                backOrClose();
            }
            return e.key.keysym.sym != SDLK_F11;   // F11 still toggles full screen
        case SDL_KEYUP:
            if (e.key.keysym.sym == SDLK_ESCAPE && s.keyEscDown) { s.keyEscDown = false; return true; }
            return open && e.key.keysym.sym != SDLK_F11;
        case SDL_TEXTINPUT: case SDL_MOUSEWHEEL: case SDL_MOUSEBUTTONDOWN: case SDL_MOUSEBUTTONUP: case SDL_MOUSEMOTION:
        case SDL_FINGERDOWN: case SDL_FINGERUP: case SDL_FINGERMOTION:
            return open;
        default:
            return false;
    }
}

void OpenUrl(const std::string& url, WebPointer::Mode mode, const std::string& barTitle,
             std::function<void()> onLoaded, std::function<void()> onClosed) {
    if (!Available()) { if (onClosed) onClosed(); return; }
    runOnMain([=] {
        openPage(mode, barTitle, onLoaded, onClosed);
        webkit_web_view_load_uri(view(), url.c_str());
    });
}

void OpenHtml(const std::string& html, WebPointer::Mode mode, std::function<void()> onClosed) {
    if (!Available()) { if (onClosed) onClosed(); return; }
    runOnMain([=] {
        openPage(mode, "", nullptr, onClosed);
        webkit_web_view_load_html(view(), html.c_str(), WebPages::kBaseUrl);
    });
}

void Close() {
    if (!Available()) return;
    runOnMain([] { destroyPage(); });
}

bool IsOpen() { return S().page.window != nullptr; }
int PageId() { return S().page.id; }

namespace {
struct JsDone { std::function<void(const std::string&)> f; };
void jsFinished(GObject* o, GAsyncResult* r, gpointer data) {
    std::unique_ptr<JsDone> done(static_cast<JsDone*>(data));
    GError* err = nullptr;
    std::string out;
#if WEBKIT_CHECK_VERSION(2, 40, 0)
    if (JSCValue* v = webkit_web_view_evaluate_javascript_finish(WEBKIT_WEB_VIEW(o), r, &err)) {
        char* s = jsc_value_to_string(v);
        out = s ? s : "";
        g_free(s);
        g_object_unref(v);
    }
#else
    if (WebKitJavascriptResult* jr = webkit_web_view_run_javascript_finish(WEBKIT_WEB_VIEW(o), r, &err)) {
        char* s = jsc_value_to_string(webkit_javascript_result_get_js_value(jr));
        out = s ? s : "";
        g_free(s);
        webkit_javascript_result_unref(jr);
    }
#endif
    if (err) g_error_free(err);
    if (done->f) done->f(out);
}
void runJsOn(WebKitWebView* v, const std::string& js, std::function<void(const std::string&)> done) {
#if WEBKIT_CHECK_VERSION(2, 40, 0)
    webkit_web_view_evaluate_javascript(v, js.c_str(), -1, nullptr, nullptr, nullptr, jsFinished, new JsDone{std::move(done)});
#else
    webkit_web_view_run_javascript(v, js.c_str(), nullptr, jsFinished, new JsDone{std::move(done)});
#endif
}
}  // namespace

void RunJs(const std::string& js, std::function<void(const std::string&)> done) {
    if (!Available()) return;
    runOnMain([=] {
        if (view()) runJsOn(view(), js, done);
        else if (done) done("");
    });
}

void Cookies(std::function<void(const std::string&)> done) {
    if (!view()) { done(""); return; }
    const char* uri = webkit_web_view_get_uri(view());
    struct Ctx { std::function<void(const std::string&)> f; };
    WebKitCookieManager* m = webkit_web_context_get_cookie_manager(S().context);
    webkit_cookie_manager_get_cookies(m, uri ? uri : "", nullptr, [](GObject* o, GAsyncResult* r, gpointer data) {
        std::unique_ptr<Ctx> ctx(static_cast<Ctx*>(data));
        std::vector<std::pair<std::string, std::string>> pairs;
        GList* list = webkit_cookie_manager_get_cookies_finish(WEBKIT_COOKIE_MANAGER(o), r, nullptr);
        for (GList* l = list; l; l = l->next) {
            SoupCookie* c = static_cast<SoupCookie*>(l->data);
            pairs.emplace_back(soup_cookie_get_name(c), soup_cookie_get_value(c));
        }
        g_list_free_full(list, (GDestroyNotify)soup_cookie_free);
        ctx->f(WebPages::JoinCookies(pairs));
    }, new Ctx{std::move(done)});
}

std::string UserAgent() {
    if (!view()) return "";
    const char* ua = webkit_settings_get_user_agent(webkit_web_view_get_settings(view()));
    return ua ? ua : "";
}

void ShowInline(int x, int y, int w, int h, int radius, const std::string& html) {
    if (!Available() || w <= 0 || h <= 0) return;
    runOnMain([=] {
        if (S().page.window) return;   // a full-window page covers the cards
        HideInline();
        State& s = S();
        s.inlineWindow = childWindow(x, y, w, h);
        WebKitUserContentManager* ucm = webkit_user_content_manager_new();
        g_signal_connect(ucm, "script-message-received::plunder", G_CALLBACK(onInlineMessage), nullptr);
        webkit_user_content_manager_register_script_message_handler(ucm, "plunder");
        WebKitWebsitePolicies* policies = webkit_website_policies_new_with_policies("autoplay", WEBKIT_AUTOPLAY_ALLOW, nullptr);
        s.inlineView = GTK_WIDGET(g_object_new(WEBKIT_TYPE_WEB_VIEW, "web-context", s.context, "user-content-manager", ucm,
                                               "website-policies", policies, nullptr));
        g_object_unref(policies);
        g_object_unref(ucm);
        webkit_settings_set_media_playback_requires_user_gesture(webkit_web_view_get_settings(WEBKIT_WEB_VIEW(s.inlineView)), FALSE);
        GdkRGBA black{0, 0, 0, 1};
        webkit_web_view_set_background_color(WEBKIT_WEB_VIEW(s.inlineView), &black);
        gtk_container_add(GTK_CONTAINER(s.inlineWindow), s.inlineView);
        s.inlinePlaying = false;
        webkit_web_view_load_html(WEBKIT_WEB_VIEW(s.inlineView), html.c_str(), WebPages::kBaseUrl);
        gtk_widget_show_all(s.inlineWindow);
        // Never takes input (clicks reach the app's card), rounded like the card.
        cairo_region_t* none = cairo_region_create();
        gtk_widget_input_shape_combine_region(s.inlineWindow, none);
        cairo_region_destroy(none);
        cairo_region_t* shape = roundedRegion(w, h, radius);
        gtk_widget_shape_combine_region(s.inlineWindow, shape);
        cairo_region_destroy(shape);
        // Hidden (the art shows) until the video plays.
        gdk_window_hide(gtk_widget_get_window(s.inlineWindow));
    });
}

void HideInline() {
    if (!Available()) return;
    runOnMain([] {
        State& s = S();
        if (!s.inlineWindow) return;
        if (s.inlineView) webkit_web_view_load_uri(WEBKIT_WEB_VIEW(s.inlineView), "about:blank");
        gtk_widget_destroy(s.inlineWindow);
        s.inlineWindow = nullptr;
        s.inlineView = nullptr;
        s.inlinePlaying = false;
    });
}

namespace {
struct FilePick { std::function<void(const std::string&)> done; };
void onFilePicked(GtkNativeDialog* dialog, gint response, gpointer data) {
    std::unique_ptr<FilePick> pick(static_cast<FilePick*>(data));
    std::string path;
    if (response == GTK_RESPONSE_ACCEPT) {
        if (char* file = gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(dialog))) { path = file; g_free(file); }
    }
    g_object_unref(dialog);
    if (pick->done) pick->done(path);
}
}  // namespace

void PickFile(const std::string& title, const std::string& filterName, const std::string& pattern,
              std::function<void(const std::string&)> done) {
    runOnMain([title, filterName, pattern, done]() {
        if (!S().ok) { if (done) done(""); return; }
        GtkFileChooserNative* dialog = gtk_file_chooser_native_new(title.c_str(), nullptr, GTK_FILE_CHOOSER_ACTION_OPEN,
                                                                   "_Open", "_Cancel");
        GtkFileFilter* filter = gtk_file_filter_new();
        gtk_file_filter_set_name(filter, filterName.c_str());
        gtk_file_filter_add_pattern(filter, pattern.c_str());
        gtk_file_chooser_add_filter(GTK_FILE_CHOOSER(dialog), filter);
        if (const char* home = std::getenv("HOME")) gtk_file_chooser_set_current_folder(GTK_FILE_CHOOSER(dialog), home);
        g_signal_connect(dialog, "response", G_CALLBACK(onFilePicked), new FilePick{done});
        gtk_native_dialog_set_modal(GTK_NATIVE_DIALOG(dialog), TRUE);
        gtk_native_dialog_show(GTK_NATIVE_DIALOG(dialog));
    });
}

void PointerTo(int x, int y) {
    S().ptr = {(float)x, (float)y};
    S().pointerShown = true;
    sendMotion();
}
int PointerX() { return (int)S().ptr.x; }

std::string RunJsSync(const std::string& js) {
    if (!view()) return "";
    bool done = false;
    std::string out;
    runJsOn(view(), js, [&](const std::string& r) { out = r; done = true; });
    for (int i = 0; i < 400 && !done; ++i) {
        while (gtk_events_pending()) gtk_main_iteration_do(FALSE);
        SDL_Delay(5);
    }
    return out;
}

}  // namespace LinuxWeb

#else   // not Linux: no built-in browser

namespace LinuxWeb {
void Attach(SDL_Window*) {}
bool Available() { return false; }
void Pump() {}
bool HandleEvent(const SDL_Event&) { return false; }
void OpenUrl(const std::string&, WebPointer::Mode, const std::string&, std::function<void()>, std::function<void()> onClosed) {
    if (onClosed) onClosed();
}
void OpenHtml(const std::string&, WebPointer::Mode, std::function<void()> onClosed) { if (onClosed) onClosed(); }
void Close() {}
bool IsOpen() { return false; }
int PageId() { return 0; }
void RunJs(const std::string&, std::function<void(const std::string&)>) {}
void Cookies(std::function<void(const std::string&)> done) { if (done) done(""); }
std::string UserAgent() { return ""; }
void ShowInline(int, int, int, int, int, const std::string&) {}
void HideInline() {}
void PickFile(const std::string&, const std::string&, const std::string&, std::function<void(const std::string&)> done) {
    if (done) done("");
}
void PointerTo(int, int) {}
int PointerX() { return 0; }
std::string RunJsSync(const std::string&) { return ""; }
}  // namespace LinuxWeb

#endif
