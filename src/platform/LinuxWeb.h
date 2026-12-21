#pragma once
#include <functional>
#include <string>
#include "WebPointer.h"

struct SDL_Window;
union SDL_Event;

// The Linux build's built-in browser (WebKitGTK), shown inside Plunder's window: what Android's
// web views do (PlunderActivity). Its GTK window is made a child of the SDL window (X11), so it
// moves and closes with the app. While a full-window page is open, the controller drives it:
// an on-screen pointer (left stick / D-pad), A clicks, the right stick scrolls, B goes back
// (closes at the first page), Start closes; trailers and the download screen use their own
// buttons (WebPointer::ForButton). The mouse reaches the page directly.
//
// Main thread only, except the Open*/Close/Show*/Hide*/RunJs calls, which other threads may
// make: they run at the next Pump. Everything is a no-op when Available() is false (no X
// display, SDL not on X11, GTK failed to start).
namespace LinuxWeb {

// Starts GTK and attaches to the SDL window (its X11 window); nullptr detaches and closes every
// page (call it before the SDL window is destroyed).
void Attach(SDL_Window* window);
bool Available();

// Runs GTK's pending work and moves the pointer by the sticks. Once per frame.
void Pump();

// While a full-window page is open: controller, keyboard and mouse-wheel events are the page's
// (true = consumed, the app must ignore it). A button's release is consumed when its press was.
bool HandleEvent(const SDL_Event& e);

// A web page over the whole window. barTitle non-empty: a bar on top with it and a Close
// button (the checks). onLoaded runs after each page load finishes; onClosed once, when the
// page closes for any reason (B, Start, Close, another page opening, Close()).
void OpenUrl(const std::string& url, WebPointer::Mode mode, const std::string& barTitle,
             std::function<void()> onLoaded, std::function<void()> onClosed);
// A document (trailer, download screen) over the whole window, loaded with WebPages::kBaseUrl.
// Navigating to "plunder:close" closes it.
void OpenHtml(const std::string& html, WebPointer::Mode mode, std::function<void()> onClosed);
void Close();
bool IsOpen();
// The open page's id (each page gets a new one; 0 = none): a late callback closes only its own page.
int PageId();

// Runs a script in the open page; with a callback, gets its result as a string ("true", ...).
void RunJs(const std::string& js, std::function<void(const std::string&)> done = nullptr);
// The open page's cookies for its current address ("a=1; b=2"), and its User-Agent.
void Cookies(std::function<void(const std::string&)> done);
std::string UserAgent();

// A muted trailer inside a game card at the window rect (corners rounded by radius); it never
// takes input and shows once the video plays.
void ShowInline(int x, int y, int w, int h, int radius, const std::string& html);
void HideInline();

// The desktop's own file chooser (through the XDG portal in the Flatpak), for one file matching
// `pattern` ("*.torrent"). `done` runs on the main thread with the chosen path, "" if canceled.
void PickFile(const std::string& title, const std::string& filterName, const std::string& pattern,
              std::function<void(const std::string&)> done);

// For tests: put the pointer somewhere; run a script and wait for its result.
void PointerTo(int x, int y);
int PointerX();
std::string RunJsSync(const std::string& js);

}  // namespace LinuxWeb
