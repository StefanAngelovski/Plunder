#include "WinWeb.h"

#if defined(PLUNDER_PLATFORM_WINDOWS)
#include <windows.h>
#include <objbase.h>

#include <SDL2/SDL.h>
#include <SDL2/SDL_syswm.h>
#include <WebView2.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <map>
#include <memory>
#include <mutex>

#include "../app/ControllerButtons.h"
#include "../net/FuckingFast.h"
#include "../net/SiteCheck.h"
#include "WebPages.h"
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
enum class MediaUse { None, Full, Inline };
struct Fetch {
    std::mutex m;
    std::condition_variable cv;
    bool done = false, ok = false;
    FuckingFast::InPageAnswer answer;
    SiteCheck::PageAnswer page;   // FetchPage's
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
    // The trailers' view: its own host window, so it never touches the kept check page.
    HWND mediaHost = nullptr;
    ICoreWebView2Controller* mediaController = nullptr;
    ICoreWebView2* mediaView = nullptr;
    bool mediaCreating = false;
    MediaUse mediaUse = MediaUse::None;
    std::string mediaHtml;   // served at WebPages::kBaseUrl
    RECT mediaRect{0, 0, 0, 0};
    int mediaRadius = 0;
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
void finishFetch(int id, bool ok, const FuckingFast::InPageAnswer* answer, const SiteCheck::PageAnswer* page = nullptr) {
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
    if (page) f->page = *page;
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
void closeTop();
void mediaLayoutFull();
void createMedia();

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
            if (LOWORD(wp) == kCloseId) closeTop();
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
    if (g.mediaUse == MediaUse::Full) mediaLayoutFull();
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
    // The /go answers (FuckingFast::InPageGoScript posts them) and the pages (SiteCheck::PageScript).
    with<ICoreWebView2WebMessageReceivedEventHandler, ICoreWebView2*, ICoreWebView2WebMessageReceivedEventArgs*>(
        IID_ICoreWebView2WebMessageReceivedEventHandler,
        [](ICoreWebView2*, ICoreWebView2WebMessageReceivedEventArgs* args) {
            LPWSTR msg = nullptr;
            if (FAILED(args->TryGetWebMessageAsString(&msg))) return;
            const std::string text = take(msg);
            SiteCheck::PageAnswer p;   // a page for FetchPage (its answers say kind "page")
            if (SiteCheck::ParsePageAnswer(text, p)) { finishFetch(p.id, true, nullptr, &p); return; }
            FuckingFast::InPageAnswer a;
            if (FuckingFast::ParseInPageAnswer(text, a)) finishFetch(a.id, true, &a);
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
    if (FAILED(hr)) { fail("CreateCoreWebView2ControllerWithOptions", hr); return; }
    if (g.mediaUse != MediaUse::None) createMedia();   // a trailer asked before the browser started
}

void start() {
    if (g.phase != Phase::Idle) return;
    if (!g.parent || !loadRuntime()) { g.phase = Phase::Failed; return; }
    g.phase = Phase::Starting;
    const HRESULT co = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    if (FAILED(co) && co != RPC_E_CHANGED_MODE) SDL_Log("[WinWeb] CoInitializeEx 0x%08lx", (unsigned long)co);
    // Its own folder (the runtime needs one, even in private mode).
    const std::wstring folder = wide(Platform::AppPath("webview2"));
    // Trailers start by themselves, sound included (as Linux's view lets them).
    if (!GetEnvironmentVariableW(L"WEBVIEW2_ADDITIONAL_BROWSER_ARGUMENTS", nullptr, 0))
        SetEnvironmentVariableW(L"WEBVIEW2_ADDITIONAL_BROWSER_ARGUMENTS", L"--autoplay-policy=no-user-gesture-required");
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

void mediaStop();

void openOnMain(const std::string& url, const std::string& title, std::function<void()> onLoaded, std::function<void()> onClosed) {
    if (g.mediaUse != MediaUse::None) mediaStop();   // a page covers the trailers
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


// ---- Trailers ----
IStream* memoryStream(const std::string& bytes) {
    HGLOBAL mem = GlobalAlloc(GMEM_MOVEABLE, bytes.size() ? bytes.size() : 1);
    if (!mem) return nullptr;
    if (void* p = GlobalLock(mem)) {
        if (!bytes.empty()) memcpy(p, bytes.data(), bytes.size());
        GlobalUnlock(mem);
    }
    IStream* stream = nullptr;
    if (FAILED(CreateStreamOnHGlobal(mem, TRUE, &stream))) { GlobalFree(mem); return nullptr; }
    return stream;
}

void navigateMedia() {
    if (g.mediaView) g.mediaView->Navigate(wide(WebPages::kBaseUrl).c_str());
}

void mediaLayoutFull() {
    if (!g.mediaHost || !g.parent) return;
    RECT r;
    GetClientRect(g.parent, &r);
    const int w = r.right - r.left, bh = barHeight(), h = std::max(1, (int)(r.bottom - r.top) - bh);
    SetWindowPos(g.mediaHost, HWND_TOP, 0, bh, w, h, SWP_NOACTIVATE);
    if (g.mediaController) {
        RECT b{0, 0, w, h};
        g.mediaController->put_Bounds(b);
    }
}

// The card trailer's shape: nothing until it plays (still "visible" to the browser, so the
// video starts), then the card's rounded rectangle.
void inlineShape(bool playing) {
    if (!g.mediaHost) return;
    const int w = g.mediaRect.right - g.mediaRect.left, h = g.mediaRect.bottom - g.mediaRect.top;
    HRGN rgn = !playing ? CreateRectRgn(0, 0, 0, 0)
             : g.mediaRadius > 0 ? CreateRoundRectRgn(0, 0, w + 1, h + 1, 2 * g.mediaRadius, 2 * g.mediaRadius)
                                 : CreateRectRgn(0, 0, w, h);
    SetWindowRgn(g.mediaHost, rgn, TRUE);   // the window owns the region now
}

void mediaApply() {
    if (!g.mediaHost) return;
    switch (g.mediaUse) {
        case MediaUse::None: {
            const bool hadFocus = GetFocus() != g.parent;
            ShowWindow(g.mediaHost, SW_HIDE);
            if (g.mediaController) g.mediaController->put_IsVisible(FALSE);
            if (g.mediaView) g.mediaView->Navigate(L"about:blank");
            if (!g.shown && g.bar) ShowWindow(g.bar, SW_HIDE);
            if (hadFocus && g.parent) SetFocus(g.parent);
            break;
        }
        case MediaUse::Full:
            EnableWindow(g.mediaHost, TRUE);
            SetWindowRgn(g.mediaHost, nullptr, TRUE);
            g.title = L"Trailer";
            makeBar();
            if (g.bar) { ShowWindow(g.bar, SW_SHOW); InvalidateRect(g.bar, nullptr, FALSE); }
            layout(true);
            ShowWindow(g.mediaHost, SW_SHOW);
            if (g.mediaController) {
                g.mediaController->put_IsVisible(TRUE);
                g.mediaController->MoveFocus(COREWEBVIEW2_MOVE_FOCUS_REASON_PROGRAMMATIC);
            }
            navigateMedia();
            break;
        case MediaUse::Inline: {
            // Disabled: clicks and the wheel go through to the card under it (Windows skips
            // disabled windows when it looks for the window under the pointer).
            EnableWindow(g.mediaHost, FALSE);
            const int w = g.mediaRect.right - g.mediaRect.left, h = g.mediaRect.bottom - g.mediaRect.top;
            SetWindowPos(g.mediaHost, HWND_TOP, g.mediaRect.left, g.mediaRect.top, w, h, SWP_NOACTIVATE | SWP_SHOWWINDOW);
            inlineShape(false);
            if (g.mediaController) {
                RECT b{0, 0, w, h};
                g.mediaController->put_Bounds(b);
                g.mediaController->put_IsVisible(TRUE);
            }
            navigateMedia();
            break;
        }
    }
}

void mediaStop() {
    g.mediaUse = MediaUse::None;
    g.mediaHtml.clear();
    mediaApply();
}

void closeTop() {
    if (g.shown) closeShown(false);
    else if (g.mediaUse == MediaUse::Full) mediaStop();
}

void mediaReady(HRESULT result, ICoreWebView2Controller* controller) {
    g.mediaCreating = false;
    if (FAILED(result) || !controller) {
        SDL_Log("[WinWeb] trailer view failed (0x%08lx)", (unsigned long)result);
        g.mediaUse = MediaUse::None;
        return;
    }
    g.mediaController = controller;
    g.mediaController->AddRef();
    if (FAILED(g.mediaController->get_CoreWebView2(&g.mediaView)) || !g.mediaView) {
        release(g.mediaController);
        g.mediaUse = MediaUse::None;
        return;
    }
    ICoreWebView2Settings* settings = nullptr;
    if (SUCCEEDED(g.mediaView->get_Settings(&settings)) && settings) {
        settings->put_AreDevToolsEnabled(FALSE);
        settings->put_IsStatusBarEnabled(FALSE);
        settings->put_AreDefaultContextMenusEnabled(FALSE);
        settings->Release();
    }
    ICoreWebView2Controller2* c2 = nullptr;
    if (SUCCEEDED(g.mediaController->QueryInterface(IID_ICoreWebView2Controller2, (void**)&c2)) && c2) {
        COREWEBVIEW2_COLOR black{255, 0, 0, 0};
        c2->put_DefaultBackgroundColor(black);
        c2->Release();
    }
    // The page talks to WebKit's message handler (Linux); here it goes to WebMessageReceived.
    g.mediaView->AddScriptToExecuteOnDocumentCreated(
        L"window.webkit={messageHandlers:{plunder:{postMessage:function(m){window.chrome.webview.postMessage(String(m));}}}};",
        nullptr);
    // The trailer page, at the address Linux loads it under (YouTube's embeds want a real page).
    const std::wstring base = wide(WebPages::kBaseUrl);
    g.mediaView->AddWebResourceRequestedFilter(base.c_str(), COREWEBVIEW2_WEB_RESOURCE_CONTEXT_DOCUMENT);
    EventRegistrationToken token;
    with<ICoreWebView2WebResourceRequestedEventHandler, ICoreWebView2*, ICoreWebView2WebResourceRequestedEventArgs*>(
        IID_ICoreWebView2WebResourceRequestedEventHandler,
        [](ICoreWebView2*, ICoreWebView2WebResourceRequestedEventArgs* args) {
            ICoreWebView2WebResourceRequest* request = nullptr;
            LPWSTR uri = nullptr;
            if (FAILED(args->get_Request(&request)) || !request) return;
            const bool ours = SUCCEEDED(request->get_Uri(&uri)) && take(uri) == WebPages::kBaseUrl;
            request->Release();
            if (!ours || g.mediaHtml.empty() || !g.env) return;
            IStream* body = memoryStream(g.mediaHtml);
            ICoreWebView2WebResourceResponse* response = nullptr;
            if (body && SUCCEEDED(g.env->CreateWebResourceResponse(body, 200, L"OK",
                                                                   L"Content-Type: text/html; charset=utf-8", &response)) && response) {
                args->put_Response(response);
                response->Release();
            }
            if (body) body->Release();
        },
        [&](ICoreWebView2WebResourceRequestedEventHandler* h) { return g.mediaView->add_WebResourceRequested(h, &token); });
    // "playing": the card trailer shows over the art.
    with<ICoreWebView2WebMessageReceivedEventHandler, ICoreWebView2*, ICoreWebView2WebMessageReceivedEventArgs*>(
        IID_ICoreWebView2WebMessageReceivedEventHandler,
        [](ICoreWebView2*, ICoreWebView2WebMessageReceivedEventArgs* args) {
            LPWSTR msg = nullptr;
            if (FAILED(args->TryGetWebMessageAsString(&msg))) return;
            if (take(msg) == "playing" && g.mediaUse == MediaUse::Inline) inlineShape(true);
        },
        [&](ICoreWebView2WebMessageReceivedEventHandler* h) { return g.mediaView->add_WebMessageReceived(h, &token); });
    with<ICoreWebView2NewWindowRequestedEventHandler, ICoreWebView2*, ICoreWebView2NewWindowRequestedEventArgs*>(
        IID_ICoreWebView2NewWindowRequestedEventHandler,
        [](ICoreWebView2*, ICoreWebView2NewWindowRequestedEventArgs* args) { args->put_Handled(TRUE); },
        [&](ICoreWebView2NewWindowRequestedEventHandler* h) { return g.mediaView->add_NewWindowRequested(h, &token); });
    // Esc closes the full trailer, as B does.
    with<ICoreWebView2AcceleratorKeyPressedEventHandler, ICoreWebView2Controller*, ICoreWebView2AcceleratorKeyPressedEventArgs*>(
        IID_ICoreWebView2AcceleratorKeyPressedEventHandler,
        [](ICoreWebView2Controller*, ICoreWebView2AcceleratorKeyPressedEventArgs* args) {
            COREWEBVIEW2_KEY_EVENT_KIND kind;
            UINT key = 0;
            if (SUCCEEDED(args->get_KeyEventKind(&kind)) && SUCCEEDED(args->get_VirtualKey(&key)) &&
                kind == COREWEBVIEW2_KEY_EVENT_KIND_KEY_DOWN && key == VK_ESCAPE && g.mediaUse == MediaUse::Full) {
                args->put_Handled(TRUE);
                mediaStop();
            }
        },
        [&](ICoreWebView2AcceleratorKeyPressedEventHandler* h) { return g.mediaController->add_AcceleratorKeyPressed(h, &token); });
    mediaApply();
}

void createMedia() {
    if (g.mediaController || g.mediaCreating || !g.env || !g.parent) return;
    if (!g.mediaHost)
        g.mediaHost = CreateWindowExW(0, L"STATIC", L"", WS_CHILD | WS_CLIPCHILDREN | WS_CLIPSIBLINGS | SS_BLACKRECT, 0, 0, 10, 10,
                                      g.parent, nullptr, GetModuleHandleW(nullptr), nullptr);
    ICoreWebView2Environment10* env10 = nullptr;
    if (!g.mediaHost || FAILED(g.env->QueryInterface(IID_ICoreWebView2Environment10, (void**)&env10)) || !env10) return;
    g.mediaCreating = true;
    ICoreWebView2ControllerOptions* options = nullptr;
    HRESULT hr = env10->CreateCoreWebView2ControllerOptions(&options);
    if (SUCCEEDED(hr) && options) {
        options->put_IsInPrivateModeEnabled(TRUE);
        hr = with<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler, HRESULT, ICoreWebView2Controller*>(
            IID_ICoreWebView2CreateCoreWebView2ControllerCompletedHandler,
            [](HRESULT result, ICoreWebView2Controller* controller) { mediaReady(result, controller); },
            [&](ICoreWebView2CreateCoreWebView2ControllerCompletedHandler* h) {
                return env10->CreateCoreWebView2ControllerWithOptions(g.mediaHost, options, h);
            });
        options->Release();
    }
    env10->Release();
    if (FAILED(hr)) { g.mediaCreating = false; g.mediaUse = MediaUse::None; }
}

// The trailer view, made on first use (the browser started first if needed).
void ensureMedia() {
    if (g.phase == Phase::Idle) start();   // environmentReady makes the view
    if (g.phase == Phase::Failed) { g.mediaUse = MediaUse::None; return; }
    if (g.mediaController) mediaApply();
    else if (g.env) createMedia();
}

}  // namespace

void Attach(SDL_Window* window) {
    if (!window) {
        failAllFetches();
        if (g.shown) closeShown(false);
        if (g.controller) g.controller->Close();
        release(g.view);
        release(g.controller);
        if (g.mediaController) g.mediaController->Close();
        release(g.mediaView);
        release(g.mediaController);
        if (g.mediaHost) DestroyWindow(g.mediaHost);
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
    if (g.shown || g.mediaUse == MediaUse::Full) layout();
}

bool HandleEvent(const SDL_Event& e) {
    if (!g.shown && g.mediaUse != MediaUse::Full) return false;   // (the card trailer takes nothing)
    switch (e.type) {
        case SDL_CONTROLLERBUTTONDOWN:
            if (e.cbutton.button == BUTTON_B || e.cbutton.button == BUTTON_START) closeTop();
            return true;
        case SDL_CONTROLLERBUTTONUP:
        case SDL_CONTROLLERAXISMOTION:
            return true;
        case SDL_KEYDOWN:   // the page has the keyboard; this is only SDL's window (the bar)
            if (e.key.keysym.sym == SDLK_ESCAPE) { closeTop(); return true; }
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

void OpenTrailer(const std::string& html) {
    post([html] {
        if (g.shown) return;   // a check page is over the window
        g.mediaHtml = html;
        g.mediaUse = MediaUse::Full;
        ensureMedia();
    });
}

void ShowInline(int x, int y, int w, int h, int radiusPx, const std::string& html) {
    if (w <= 0 || h <= 0) return;
    post([=] {
        if (g.shown || g.mediaUse == MediaUse::Full) return;   // a full-window page covers the cards
        g.mediaHtml = html;
        g.mediaUse = MediaUse::Inline;
        g.mediaRect = RECT{x, y, x + w, y + h};
        g.mediaRadius = std::max(0, radiusPx);
        ensureMedia();
    });
}

void HideInline() {
    post([] { if (g.mediaUse == MediaUse::Inline) mediaStop(); });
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

bool FetchPage(const std::string& url, const std::string& origin, long& status, std::string& body) {
    const int id = g_nextFetch++;
    const std::string js = SiteCheck::PageScript(url, id);
    auto f = std::make_shared<Fetch>();
    {
        std::lock_guard<std::mutex> l(g_fetchMutex);
        g_fetches[id] = f;
    }
    post([id, js, origin] {
        // Only from the page the check was passed in, still on the site (same origin).
        LPWSTR source = nullptr;
        std::string at;
        if (g.view && SUCCEEDED(g.view->get_Source(&source))) at = take(source);
        if (g.phase != Phase::Ready || !(g.kept || g.shown) || at.rfind(origin, 0) != 0) {
            finishFetch(id, false, nullptr);
            return;
        }
        if (FAILED(g.view->ExecuteScript(wide(js).c_str(), nullptr))) finishFetch(id, false, nullptr);
    });
    std::unique_lock<std::mutex> l(f->m);
    const bool answered = f->cv.wait_for(l, std::chrono::seconds(30), [&] { return f->done; });
    if (!answered) {
        l.unlock();
        finishFetch(id, false, nullptr);   // drops it from the map
        return false;
    }
    if (!f->ok) return false;
    status = f->page.status;
    body = f->page.body;
    return true;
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
bool FetchPage(const std::string&, const std::string&, long&, std::string&) { return false; }
void OpenTrailer(const std::string&) {}
void ShowInline(int, int, int, int, int, const std::string&) {}
void HideInline() {}
}  // namespace WinWeb

#endif
