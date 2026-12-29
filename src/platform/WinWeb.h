#pragma once
#include <functional>
#include <string>

struct SDL_Window;
union SDL_Event;

namespace FuckingFast { struct InPageAnswer; }

// The Windows build's built-in browser (Microsoft Edge WebView2), shown inside Plunder's window
// for the checks (what LinuxWeb and Android's web view do): a bar on top with the check's title
// and Close, the page under it. It runs in private mode: its cookies stay in memory, never on
// disk. Needs the WebView2 Runtime (part of Windows 10 and 11) and WebView2Loader.dll beside
// Plunder.exe; without either, Available() is false and every call is a no-op.
//
// Main thread only, except OpenUrl/Close/RunJs/FetchFileLink/FetchPage, which other threads may call:
// they run at the next Pump.
namespace WinWeb {

void Attach(SDL_Window* window);   // nullptr: close everything (before the window goes)
bool Available();                  // WebView2 can start (checked once, on first use)

void Pump();                       // once per frame: queued calls, the page's size
// While a page is shown: controller buttons are the page's (B / Start close it). True = consumed.
bool HandleEvent(const SDL_Event& e);

// A page over the window, under a bar with `barTitle` and Close. onLoaded runs after each load;
// onClosed once, when the page closes for any reason (Close, B, Esc, another page opening).
void OpenUrl(const std::string& url, const std::string& barTitle, std::function<void()> onLoaded,
             std::function<void()> onClosed);
// Closes the shown page. keepForLinks: the check was passed: the page stays loaded, hidden, so
// FetchFileLink can ask it for FuckingFast's file links (until another page opens).
void Close(bool keepForLinks = false);
bool IsOpen();
int PageId();   // each page gets a new id (0 = none)

void RunJs(const std::string& js, std::function<void(const std::string&)> done = nullptr);
void Cookies(std::function<void(const std::string&)> done);   // "a=1; b=2" for the page's address
std::string UserAgent();

// Trailers (WebPages::TrailerPage), in a second view (never the kept check page), served at
// WebPages::kBaseUrl like Linux's. OpenTrailer: over the window, under the bar (Close, Esc, B).
// ShowInline: a small view over a card, rounded, letting clicks through to the card, shown once
// the page says "playing"; HideInline removes it. A full-window page hides it.
void OpenTrailer(const std::string& html);
void ShowInline(int x, int y, int w, int h, int radiusPx, const std::string& html);
void HideInline();

// Any thread but the main one: FuckingFast's /go request for a part page, made by the kept page
// (FuckingFast::InPageGoScript), waiting up to 30 s. False: no such page (or no answer).
bool FetchFileLink(const std::string& pageUrl, FuckingFast::InPageAnswer& out);
// Any thread but the main one: a page (1337x's) fetched by the kept check page with its own fetch
// (SiteCheck::PageScript), when that page is on `origin` ("https://1337x.to/"), waiting up to
// 30 s. False: no such page, or no answer; else the page's HTTP status and text.
bool FetchPage(const std::string& url, const std::string& origin, long& status, std::string& body);

}  // namespace WinWeb
