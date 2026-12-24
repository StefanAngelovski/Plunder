#include "WinWeb.h"

#if defined(PLUNDER_PLATFORM_WINDOWS)
#include <windows.h>
#include <objbase.h>

#include <SDL2/SDL.h>
#include <SDL2/SDL_syswm.h>
#include <WebView2.h>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <map>
#include <memory>
#include <mutex>

#include "../app/ControllerButtons.h"
#include "../net/FuckingFast.h"
#include "Platform.h"

namespace WinWeb {
namespace {

// ---- Strings ----
std::wstring wide(const std::string& s) {
    if (s.empty()) return L"";
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
    std::wstring w((size_t)n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), &w[0], n);
    return w;
}
std::string narrow(const wchar_t* w) {
    if (!w || !*w) return "";
    const int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, nullptr, 0, nullptr, nullptr);
    std::string s((size_t)(n > 0 ? n - 1 : 0), '\0');
    if (n > 1) WideCharToMultiByte(CP_UTF8, 0, w, -1, &s[0], n, nullptr, nullptr);
    return s;
}
// A string WebView2 allocated (CoTaskMemAlloc): converted, then freed.
std::string take(LPWSTR w) {
    std::string s = narrow(w);
    if (w) CoTaskMemFree(w);
    return s;
}

// ---- COM callbacks: one small class for every handler interface, around a std::function ----
template <typename I, typename... A>
struct Callback final : I {
    using Fn = std::function<void(A...)>;
    Callback(const IID& iid, Fn f) : iid_(iid), f_(std::move(f)) {}
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** out) override {
        if (!out) return E_POINTER;
        if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, iid_)) {
            *out = static_cast<I*>(this);
            AddRef();
            return S_OK;
        }
        *out = nullptr;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++refs_; }
    ULONG STDMETHODCALLTYPE Release() override {
        const ULONG r = --refs_;
        if (r == 0) delete this;
        return r;
    }
    HRESULT STDMETHODCALLTYPE Invoke(A... a) override {
        if (f_) f_(a...);
        return S_OK;
    }
    IID iid_;
    std::atomic<ULONG> refs_{1};
    std::function<void(A...)> f_;
};

// Hands a new callback to `use` (which AddRefs what it keeps), then drops ours.
template <typename I, typename... A, typename Use>
HRESULT with(const IID& iid, typename Callback<I, A...>::Fn f, Use use) {
    auto* cb = new Callback<I, A...>(iid, std::move(f));
    const HRESULT hr = use(static_cast<I*>(cb));
    cb->Release();
    return hr;
}

template <typename T> void release(T*& p) {
    if (p) p->Release();
    p = nullptr;
}

// ---- The loader (WebView2Loader.dll, beside Plunder.exe) ----
using CreateEnvFn = HRESULT(STDAPICALLTYPE*)(PCWSTR, PCWSTR, ICoreWebView2EnvironmentOptions*,
                                             ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler*);
using VersionFn = HRESULT(STDAPICALLTYPE*)(PCWSTR, LPWSTR*);
CreateEnvFn g_createEnv = nullptr;

bool loadRuntime() {
    static int state = 0;   // 0 unknown, 1 yes, 2 no
    if (state) return state == 1;
    state = 2;
    HMODULE dll = LoadLibraryW(L"WebView2Loader.dll");
    if (!dll) { SDL_Log("[WinWeb] WebView2Loader.dll not found"); return false; }
    g_createEnv = (CreateEnvFn)(void*)GetProcAddress(dll, "CreateCoreWebView2EnvironmentWithOptions");
    auto version = (VersionFn)(void*)GetProcAddress(dll, "GetAvailableCoreWebView2BrowserVersionString");
    if (!g_createEnv || !version) { SDL_Log("[WinWeb] WebView2Loader.dll is missing its functions"); return false; }
    LPWSTR v = nullptr;
    if (FAILED(version(nullptr, &v)) || !v) { SDL_Log("[WinWeb] no WebView2 Runtime installed"); return false; }
    SDL_Log("[WinWeb] WebView2 Runtime %s", take(v).c_str());
    state = 1;
    return true;
}

// ---- State (main thread) ----
enum class Phase { Idle, Starting, Ready, Failed };
struct Fetch {
    std::mutex m;
    std::condition_variable cv;
    bool done = false, ok = false;
    FuckingFast::InPageAnswer answer;
};

struct State {
    SDL_Window* window = nullptr;
    HWND parent = nullptr, bar = nullptr, closeButton = nullptr;
    HFONT font = nullptr;
    ICoreWebView2Environment* env = nullptr;
    ICoreWebView2Controller* controller = nullptr;
    ICoreWebView2* view = nullptr;
    Phase phase = Phase::Idle;
    bool shown = false;   // a page over the window
    bool kept = false;    // a passed check's page, hidden, for FetchFileLink
    int pageId = 0;
    std::wstring title;
    std::function<void()> onLoaded, onClosed;
    std::string pendingUrl;
    std::string userAgent;
    RECT laidOut{0, 0, 0, 0};
};
State g;

std::mutex g_queueMutex;
std::deque<std::function<void()>> g_queue;
void post(std::function<void()> f) {
    std::lock_guard<std::mutex> l(g_queueMutex);
    g_queue.push_back(std::move(f));
}

std::mutex g_fetchMutex;
std::map<int, std::shared_ptr<Fetch>> g_fetches;
std::atomic<int> g_nextFetch{1};
void finishFetch(int id, bool ok, const FuckingFast::InPageAnswer* answer) {
    std::shared_ptr<Fetch> f;
    {
        std::lock_guard<std::mutex> l(g_fetchMutex);
        auto it = g_fetches.find(id);
        if (it == g_fetches.end()) return;
        f = it->second;
        g_fetches.erase(it);
    }
    std::lock_guard<std::mutex> l(f->m);
    f->done = true;
    f->ok = ok;
    if (answer) f->answer = *answer;
    f->cv.notify_all();
}
void failAllFetches() {
    std::vector<int> ids;
    {
        std::lock_guard<std::mutex> l(g_fetchMutex);
        for (const auto& kv : g_fetches) ids.push_back(kv.first);
    }
    for (int id : ids) finishFetch(id, false, nullptr);
}

int scaled(int px) {
    const UINT dpi = g.parent ? GetDpiForWindow(g.parent) : 96;
    return MulDiv(px, (int)(dpi ? dpi : 96), 96);
}
int barHeight() { return scaled(52); }

void closeShown(bool keep);

// ---- The bar: the check's title and Close ----
const wchar_t* kBarClass = L"PlunderWebBar";
const int kCloseId = 1;

LRESULT CALLBACK barProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC dc = BeginPaint(hwnd, &ps);
            RECT r;
            GetClientRect(hwnd, &r);
            HBRUSH bg = CreateSolidBrush(RGB(10, 26, 30));
            FillRect(dc, &r, bg);
            DeleteObject(bg);
            SetBkMode(dc, TRANSPARENT);
            SetTextColor(dc, RGB(232, 240, 240));
            HGDIOBJ old = g.font ? SelectObject(dc, g.font) : nullptr;
            RECT text = r;
            text.left += scaled(20);
            text.right -= scaled(130);
            DrawTextW(dc, g.title.c_str(), -1, &text, DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
            if (old) SelectObject(dc, old);
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_ERASEBKGND: return 1;
        case WM_COMMAND:
            if (LOWORD(wp) == kCloseId) closeShown(false);
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

void makeBar() {
    if (g.bar || !g.parent) return;
    HINSTANCE inst = GetModuleHandleW(nullptr);
    WNDCLASSW wc{};
    wc.lpfnWndProc = barProc;
    wc.hInstance = inst;
    wc.lpszClassName = kBarClass;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    RegisterClassW(&wc);   // fails harmlessly when already registered
    g.font = CreateFontW(-scaled(17), 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                         CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
    g.bar = CreateWindowExW(0, kBarClass, L"", WS_CHILD | WS_CLIPSIBLINGS, 0, 0, 10, 10, g.parent, nullptr, inst, nullptr);
    g.closeButton = CreateWindowExW(0, L"BUTTON", L"Close", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 0, 0, 10, 10, g.bar,
                                    (HMENU)(INT_PTR)kCloseId, inst, nullptr);
    if (g.font && g.closeButton) SendMessageW(g.closeButton, WM_SETFONT, (WPARAM)g.font, TRUE);
}

void layout(bool force = false) {
    if (!g.parent) return;
    RECT r;
    GetClientRect(g.parent, &r);
    if (!force && EqualRect(&r, &g.laidOut)) return;
    g.laidOut = r;
    const int w = r.right - r.left, h = r.bottom - r.top, bh = barHeight();
    if (g.bar) {
        SetWindowPos(g.bar, HWND_TOP, 0, 0, w, bh, SWP_NOACTIVATE);
        if (g.closeButton) SetWindowPos(g.closeButton, nullptr, w - scaled(116), scaled(9), scaled(100), bh - scaled(18), SWP_NOZORDER | SWP_NOACTIVATE);
        InvalidateRect(g.bar, nullptr, FALSE);
    }
    if (g.controller) {
        RECT page{0, bh, w, h > bh ? h : bh};
        g.controller->put_Bounds(page);
    }
}

void showPage(bool show) {
    if (g.bar) ShowWindow(g.bar, show ? SW_SHOW : SW_HIDE);
    if (g.controller) g.controller->put_IsVisible(show ? TRUE : FALSE);
    if (show) {
        layout(true);
        if (g.controller) g.controller->MoveFocus(COREWEBVIEW2_MOVE_FOCUS_REASON_PROGRAMMATIC);
    } else if (g.parent) {
        SetFocus(g.parent);
    }
}

void navigate(const std::string& url) {
    if (g.view) g.view->Navigate(wide(url).c_str());
}

// The shown page closes: hidden; kept loaded for FetchFileLink, or blanked.
void closeShown(bool keep) {
    if (!g.shown) return;
    g.shown = false;
    g.kept = keep && g.phase == Phase::Ready;
    g.pendingUrl.clear();
    showPage(false);
    if (!g.kept && g.view) g.view->Navigate(L"about:blank");
    auto closed = std::move(g.onClosed);
    g.onClosed = nullptr;
    g.onLoaded = nullptr;
    if (closed) closed();
}

void fail(const char* what, HRESULT hr) {
    SDL_Log("[WinWeb] %s failed (0x%08lx)", what, (unsigned long)hr);
    g.phase = Phase::Failed;
    failAllFetches();
    if (g.shown) closeShown(false);
}

void controllerReady(ICoreWebView2Controller* controller) {
    g.controller = controller;
    g.controller->AddRef();
    if (FAILED(g.controller->get_CoreWebView2(&g.view)) || !g.view) { fail("get_CoreWebView2", E_FAIL); return; }
    ICoreWebView2Settings* settings = nullptr;
    if (SUCCEEDED(g.view->get_Settings(&settings)) && settings) {
        settings->put_AreDevToolsEnabled(FALSE);
        settings->put_IsStatusBarEnabled(FALSE);
        ICoreWebView2Settings2* s2 = nullptr;
        if (SUCCEEDED(settings->QueryInterface(IID_ICoreWebView2Settings2, (void**)&s2)) && s2) {
            LPWSTR ua = nullptr;
            if (SUCCEEDED(s2->get_UserAgent(&ua))) g.userAgent = take(ua);
            s2->Release();
        }
        settings->Release();
    }
    EventRegistrationToken token;
    with<ICoreWebView2NavigationCompletedEventHandler, ICoreWebView2*, ICoreWebView2NavigationCompletedEventArgs*>(
        IID_ICoreWebView2NavigationCompletedEventHandler,
        [](ICoreWebView2*, ICoreWebView2NavigationCompletedEventArgs*) {
            if (g.shown && g.onLoaded) {
                auto loaded = g.onLoaded;   // it may open or close pages
                loaded();
            }
        },
        [&](ICoreWebView2NavigationCompletedEventHandler* h) { return g.view->add_NavigationCompleted(h, &token); });
    // The /go answers (FuckingFast::InPageGoScript posts them).
    with<ICoreWebView2WebMessageReceivedEventHandler, ICoreWebView2*, ICoreWebView2WebMessageReceivedEventArgs*>(
        IID_ICoreWebView2WebMessageReceivedEventHandler,
        [](ICoreWebView2*, ICoreWebView2WebMessageReceivedEventArgs* args) {
            LPWSTR msg = nullptr;
            if (FAILED(args->TryGetWebMessageAsString(&msg))) return;
            FuckingFast::InPageAnswer a;
            if (FuckingFast::ParseInPageAnswer(take(msg), a)) finishFetch(a.id, true, &a);
        },
        [&](ICoreWebView2WebMessageReceivedEventHandler* h) { return g.view->add_WebMessageReceived(h, &token); });
    // Pop-ups (the host's ads) never open.
    with<ICoreWebView2NewWindowRequestedEventHandler, ICoreWebView2*, ICoreWebView2NewWindowRequestedEventArgs*>(
        IID_ICoreWebView2NewWindowRequestedEventHandler,
        [](ICoreWebView2*, ICoreWebView2NewWindowRequestedEventArgs* args) { args->put_Handled(TRUE); },
        [&](ICoreWebView2NewWindowRequestedEventHandler* h) { return g.view->add_NewWindowRequested(h, &token); });
    // Esc closes the page, as B does.
    with<ICoreWebView2AcceleratorKeyPressedEventHandler, ICoreWebView2Controller*, ICoreWebView2AcceleratorKeyPressedEventArgs*>(
        IID_ICoreWebView2AcceleratorKeyPressedEventHandler,
        [](ICoreWebView2Controller*, ICoreWebView2AcceleratorKeyPressedEventArgs* args) {
            COREWEBVIEW2_KEY_EVENT_KIND kind;
            UINT key = 0;
            if (SUCCEEDED(args->get_KeyEventKind(&kind)) && SUCCEEDED(args->get_VirtualKey(&key)) &&
                kind == COREWEBVIEW2_KEY_EVENT_KIND_KEY_DOWN && key == VK_ESCAPE) {
                args->put_Handled(TRUE);
                closeShown(false);
            }
        },
        [&](ICoreWebView2AcceleratorKeyPressedEventHandler* h) { return g.controller->add_AcceleratorKeyPressed(h, &token); });

    g.phase = Phase::Ready;
    SDL_Log("[WinWeb] ready");
    if (g.shown) {
        showPage(true);
        if (!g.pendingUrl.empty()) navigate(g.pendingUrl);
    } else {
        g.controller->put_IsVisible(FALSE);
    }
    g.pendingUrl.clear();
}

void environmentReady(ICoreWebView2Environment* env) {
    g.env = env;
    g.env->AddRef();
    // Private mode: cookies in memory only (the FuckingFast session is never written to disk).
    ICoreWebView2Environment10* env10 = nullptr;
    if (FAILED(g.env->QueryInterface(IID_ICoreWebView2Environment10, (void**)&env10)) || !env10) {
        fail("private mode (WebView2 Runtime too old)", E_NOINTERFACE);
        return;
    }
    ICoreWebView2ControllerOptions* options = nullptr;
    HRESULT hr = env10->CreateCoreWebView2ControllerOptions(&options);
    if (SUCCEEDED(hr) && options) {
        options->put_IsInPrivateModeEnabled(TRUE);
        hr = with<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler, HRESULT, ICoreWebView2Controller*>(
            IID_ICoreWebView2CreateCoreWebView2ControllerCompletedHandler,
            [](HRESULT result, ICoreWebView2Controller* controller) {
                if (FAILED(result) || !controller) fail("CreateCoreWebView2Controller", result);
                else controllerReady(controller);
            },
            [&](ICoreWebView2CreateCoreWebView2ControllerCompletedHandler* h) {
                return env10->CreateCoreWebView2ControllerWithOptions(g.parent, options, h);
            });
        options->Release();
    }
    env10->Release();
    if (FAILED(hr)) fail("CreateCoreWebView2ControllerWithOptions", hr);
}

void start() {
    if (g.phase != Phase::Idle) return;
    if (!g.parent || !loadRuntime()) { g.phase = Phase::Failed; return; }
    g.phase = Phase::Starting;
    const HRESULT co = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    if (FAILED(co) && co != RPC_E_CHANGED_MODE) SDL_Log("[WinWeb] CoInitializeEx 0x%08lx", (unsigned long)co);
    // Its own folder (the runtime needs one, even in private mode).
    const std::wstring folder = wide(Platform::AppPath("webview2"));
    // Child windows (the bar, the page) stay on top of what SDL draws.
    SetWindowLongPtrW(g.parent, GWL_STYLE, GetWindowLongPtrW(g.parent, GWL_STYLE) | WS_CLIPCHILDREN);
    makeBar();
    const HRESULT hr = with<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler, HRESULT, ICoreWebView2Environment*>(
        IID_ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler,
        [](HRESULT result, ICoreWebView2Environment* env) {
            if (FAILED(result) || !env) fail("CreateCoreWebView2Environment", result);
            else environmentReady(env);
        },
        [&](ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler* h) {
            return g_createEnv(nullptr, folder.c_str(), nullptr, h);
        });
    if (FAILED(hr)) fail("CreateCoreWebView2EnvironmentWithOptions", hr);
}

void openOnMain(const std::string& url, const std::string& title, std::function<void()> onLoaded, std::function<void()> onClosed) {
    if (g.shown) closeShown(false);   // the old page reports closed first
    g.kept = false;
    ++g.pageId;
    g.title = wide(title);
    g.onLoaded = std::move(onLoaded);
    g.onClosed = std::move(onClosed);
    if (g.phase == Phase::Idle) start();
    if (g.phase == Phase::Failed) {
        auto closed = std::move(g.onClosed);
        g.onClosed = nullptr;
        g.onLoaded = nullptr;
        if (closed) closed();
        return;
    }
    g.shown = true;
    makeBar();
    if (g.bar) InvalidateRect(g.bar, nullptr, FALSE);
    if (g.phase == Phase::Ready) {
        showPage(true);
        navigate(url);
    } else {
        g.pendingUrl = url;   // controllerReady opens it
        if (g.bar) { ShowWindow(g.bar, SW_SHOW); layout(true); }
    }
}

}  // namespace

void Attach(SDL_Window* window) {
    if (!window) {
        failAllFetches();
        if (g.shown) closeShown(false);
        if (g.controller) g.controller->Close();
        release(g.view);
        release(g.controller);
        release(g.env);
        if (g.bar) DestroyWindow(g.bar);
        if (g.font) DeleteObject(g.font);
        g = State{};
        return;
    }
    SDL_SysWMinfo info;
    SDL_VERSION(&info.version);
    if (!SDL_GetWindowWMInfo(window, &info) || info.subsystem != SDL_SYSWM_WINDOWS) return;
    g.window = window;
    g.parent = info.info.win.window;
}

bool Available() { return g.parent && g.phase != Phase::Failed && loadRuntime(); }

void Pump() {
    std::deque<std::function<void()>> work;
    {
        std::lock_guard<std::mutex> l(g_queueMutex);
        work.swap(g_queue);
    }
    for (auto& f : work) f();
    if (g.shown) layout();
}

bool HandleEvent(const SDL_Event& e) {
    if (!g.shown) return false;
    switch (e.type) {
        case SDL_CONTROLLERBUTTONDOWN:
            if (e.cbutton.button == BUTTON_B || e.cbutton.button == BUTTON_START) closeShown(false);
            return true;
        case SDL_CONTROLLERBUTTONUP:
        case SDL_CONTROLLERAXISMOTION:
            return true;
        case SDL_KEYDOWN:   // the page has the keyboard; this is only SDL's window (the bar)
            if (e.key.keysym.sym == SDLK_ESCAPE) { closeShown(false); return true; }
            return true;
        case SDL_KEYUP:
        case SDL_TEXTINPUT:
        case SDL_MOUSEWHEEL:
            return true;
    }
    return false;
}

void OpenUrl(const std::string& url, const std::string& barTitle, std::function<void()> onLoaded,
             std::function<void()> onClosed) {
    post([=] { openOnMain(url, barTitle, onLoaded, onClosed); });
}

void Close(bool keepForLinks) {
    post([keepForLinks] { closeShown(keepForLinks); });
}

bool IsOpen() { return g.shown; }
int PageId() { return g.pageId; }

void RunJs(const std::string& js, std::function<void(const std::string&)> done) {
    post([js, done] {
        if (!g.view) { if (done) done(""); return; }
        const HRESULT hr = with<ICoreWebView2ExecuteScriptCompletedHandler, HRESULT, LPCWSTR>(
            IID_ICoreWebView2ExecuteScriptCompletedHandler,
            [done](HRESULT result, LPCWSTR json) {
                if (done) done(SUCCEEDED(result) ? narrow(json) : std::string());
            },
            [&](ICoreWebView2ExecuteScriptCompletedHandler* h) { return g.view->ExecuteScript(wide(js).c_str(), h); });
        if (FAILED(hr) && done) done("");
    });
}

void Cookies(std::function<void(const std::string&)> done) {
    post([done] {
        ICoreWebView2_2* view2 = nullptr;
        ICoreWebView2CookieManager* cookies = nullptr;
        LPWSTR source = nullptr;
        if (!g.view || FAILED(g.view->QueryInterface(IID_ICoreWebView2_2, (void**)&view2)) || !view2 ||
            FAILED(view2->get_CookieManager(&cookies)) || !cookies || FAILED(g.view->get_Source(&source))) {
            release(cookies);
            release(view2);
            if (done) done("");
            return;
        }
        const std::wstring uri = source ? source : L"";
        if (source) CoTaskMemFree(source);
        const HRESULT hr = with<ICoreWebView2GetCookiesCompletedHandler, HRESULT, ICoreWebView2CookieList*>(
            IID_ICoreWebView2GetCookiesCompletedHandler,
            [done](HRESULT result, ICoreWebView2CookieList* list) {
                std::string out;
                UINT n = 0;
                if (SUCCEEDED(result) && list && SUCCEEDED(list->get_Count(&n)))
                    for (UINT i = 0; i < n; ++i) {
                        ICoreWebView2Cookie* c = nullptr;
                        if (FAILED(list->GetValueAtIndex(i, &c)) || !c) continue;
                        LPWSTR name = nullptr, value = nullptr;
                        c->get_Name(&name);
                        c->get_Value(&value);
                        const std::string k = take(name), v = take(value);
                        if (!k.empty()) out += (out.empty() ? "" : "; ") + k + "=" + v;
                        c->Release();
                    }
                if (done) done(out);
            },
            [&](ICoreWebView2GetCookiesCompletedHandler* h) { return cookies->GetCookies(uri.c_str(), h); });
        cookies->Release();
        view2->Release();
        if (FAILED(hr) && done) done("");
    });
}

std::string UserAgent() { return g.userAgent; }

bool FetchFileLink(const std::string& pageUrl, FuckingFast::InPageAnswer& out) {
    const int id = g_nextFetch++;
    const std::string js = FuckingFast::InPageGoScript(pageUrl, id);
    if (js.empty()) return false;
    auto f = std::make_shared<Fetch>();
    {
        std::lock_guard<std::mutex> l(g_fetchMutex);
        g_fetches[id] = f;
    }
    post([id, js] {
        // Only from the page the check was passed in, still on FuckingFast (same origin).
        LPWSTR source = nullptr;
        std::string at;
        if (g.view && SUCCEEDED(g.view->get_Source(&source))) at = take(source);
        if (g.phase != Phase::Ready || !(g.kept || g.shown) || at.rfind("https://fuckingfast.co/", 0) != 0) {
            finishFetch(id, false, nullptr);
            return;
        }
        const HRESULT hr = g.view->ExecuteScript(wide(js).c_str(), nullptr);
        if (FAILED(hr)) finishFetch(id, false, nullptr);
    });
    std::unique_lock<std::mutex> l(f->m);
    const bool answered = f->cv.wait_for(l, std::chrono::seconds(30), [&] { return f->done; });
    if (!answered) {
        l.unlock();
        finishFetch(id, false, nullptr);   // drops it from the map
        return false;
    }
    if (f->ok) out = f->answer;
    return f->ok;
}

}  // namespace WinWeb

#else

namespace WinWeb {
void Attach(SDL_Window*) {}
bool Available() { return false; }
void Pump() {}
bool HandleEvent(const SDL_Event&) { return false; }
void OpenUrl(const std::string&, const std::string&, std::function<void()>, std::function<void()> onClosed) {
    if (onClosed) onClosed();
}
void Close(bool) {}
bool IsOpen() { return false; }
int PageId() { return 0; }
void RunJs(const std::string&, std::function<void(const std::string&)> done) { if (done) done(""); }
void Cookies(std::function<void(const std::string&)> done) { if (done) done(""); }
std::string UserAgent() { return ""; }
bool FetchFileLink(const std::string&, FuckingFast::InPageAnswer&) { return false; }
}  // namespace WinWeb

#endif
