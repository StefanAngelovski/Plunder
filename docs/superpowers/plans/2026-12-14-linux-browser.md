# Built-in browser for the Linux version Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** The Linux build shows web pages inside Plunder's window (checks, trailers, card trailers, download screen), fully usable with a controller, and lists FitGirl.

**Architecture:** Pure, tested C++ for what Android builds in Java (the trailer / stage pages, the check-passed tests) and for the controller pointer; a `LinuxWeb` module (GTK 3 + WebKitGTK 4.1, in-process, pumped per frame) whose window is an X11 child of the SDL window; the existing `Platform::` browser calls delegate to it on Linux; MenuApplication hands controller and key events to it while a full-screen page is open.

**Tech Stack:** C++17, SDL2 (X11 video driver), GTK 3, webkit2gtk-4.1, Xlib; GNOME 47 Flatpak runtime.

**Spec:** `docs/superpowers/specs/2026-12-14-linux-browser-design.md`

## Global Constraints

- Same `Platform::` API as Android; screens don't change. Trimui, Knulli, Android builds unchanged (all new code under `PLUNDER_PLATFORM_LINUX`).
- Controller in a full-screen page: left stick and D-pad move the pointer, A clicks, right stick scrolls, B back (closes at the first page), Start closes. Trailers: A play/pause, Y mute, B close. Download screen: Y mute, B close.
- Same pages and checks as Android: base URL `https://stefanangelovski.github.io/Plunder/`; host check passed when `document.title.length > 0 && document.title.indexOf('Just a moment') < 0`; Vimm check passed when `document.getElementById('dl-form') !== null`; ad pop-ups refused on the host check.
- No Cloudflare bypass, no script decoding. The file host's cookies stay in memory only.
- Browser features are offered only when the web engine started (X11 available); otherwise the calls stay no-ops as today.

## Review Focus

- A page opened while another is open (Android closes the old one and reports it closed).
- The app window resized / F11 while a page is open: the page follows the window size.
- Controller unplugged while a page is open: B on the keyboard (Esc) still closes it; the mouse still works.
- Card trailer shown, then the grid scrolls or the screen changes: it hides (the existing callers already call HideInlineTrailer).
- Quitting Plunder with a page open: no crash, nothing left behind.

---

### Task 1: The pages (pure)

**Files:** Create `src/platform/WebPages.h`, `src/platform/WebPages.cpp`; Test `tests/WebPagesTests.cpp`; Modify `tests/run.sh`.

**Interfaces — Produces** (namespace `WebPages`):
- `std::string TrailerPage(const std::string& url, const std::string& youtubeId, bool inline_)` — the Android full / inline trailer documents (same HTML, `plunderInline.playing()` replaced by `window.webkit.messageHandlers.plunder.postMessage('playing')`), with `window.togglePlay` and `window.toggleMute` defined.
- `std::string StagePage(const std::string& templateHtml, const std::string& configJson, const std::map<std::string, std::string>& localFiles)` — `__CONFIG__` replaced; each `local/<name>` reference replaced by a `data:` URI of `localFiles[name]` (fonts).
- `extern const char* kBaseUrl; extern const char* kHostPassedJs; extern const char* kVimmPassedJs;` (the exact strings in Global Constraints).
- `std::string JoinCookies(const std::vector<std::pair<std::string, std::string>>& nameValues)` → `"a=1; b=2"`.

- [ ] Tests first: YouTube full page contains `youtube.com/embed/<id>?autoplay=1` and `togglePlay`; inline YouTube contains `mute=1&loop=1&playlist=<id>` and `postMessage('playing')`; `.m3u8` url uses hls.js; a plain mp4 url is HTML-escaped (`"` → `&quot;`); StagePage replaces `__CONFIG__` and turns `local/Font.ttf` into `data:font/ttf;base64,…`; JoinCookies of two pairs; the three constants verbatim. Run `tests/run.sh` (plunder-demo): fails (no WebPages.h).
- [ ] Implement; run: passes. Commit "Web pages for the Linux browser".

### Task 2: The controller pointer (pure)

**Files:** Create `src/platform/WebPointer.h`, `src/platform/WebPointer.cpp`; Test `tests/WebPointerTests.cpp`; Modify `tests/run.sh`.

**Interfaces — Produces** (namespace `WebPointer`):
- `enum class Mode { Page, Trailer, Stage };` `enum class Action { None, Click, Back, Close, PlayPause, Mute, ScrollUp, ScrollDown };`
- `Action ForButton(Mode m, int sdlButton)` — Page: A Click, B Back, Start Close; Trailer: A PlayPause, Y Mute, B Close; Stage: Y Mute, B Close; everything else None. (`sdlButton` = SDL_CONTROLLER_BUTTON_*, positional: A = south.)
- `struct Pointer { float x, y; };` `Pointer Move(Pointer p, float stickX, float stickY, float dpadX, float dpadY, float dtSeconds, int w, int h)` — stick values −1..1 with a 0.15 dead zone, speed `1400 px/s × magnitude²`, D-pad `500 px/s`, clamped to `[0,w-1]×[0,h-1]`.
- `float ScrollPixels(float rightStickY, float dtSeconds)` — dead zone 0.2, `1600 px/s × value`.

- [ ] Tests first (dead zone gives no movement; full stick for 0.1 s moves 140 px; clamp at edges; D-pad 0.1 s moves 50 px; each mode's button table; scroll sign and dead zone). Run: fails. Implement; run: passes. Commit "Controller pointer for the Linux browser".

### Task 3: LinuxWeb and the Platform wiring

**Files:** Create `src/platform/LinuxWeb.h`, `src/platform/LinuxWeb.cpp` (whole body under `#if defined(PLUNDER_PLATFORM_LINUX)`); Modify `src/platform/Platform.cpp`, `src/platform/PlatformTrailer.cpp`, `src/platform/Platform.h` (new `bool WebTakesEvent(const SDL_Event&)`, `void AttachWindow(SDL_Window*)`, `void PumpWeb()`; no-ops elsewhere), `src/main.cpp` (Linux: `SDL_SetHint(SDL_HINT_VIDEODRIVER, "x11")` and `setenv("GDK_BACKEND","x11",0)` before SDL init; if SDL can't init video, clear the hint and retry), `src/app/menuApp/MenuApplication.cpp` (AttachWindow after window creation; PumpWeb each frame; `if (Platform::WebTakesEvent(e)) continue;` before the app handles an event; `SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS` "1" on Linux), `Makefile` (linux `LINUX_PKGS` += `gtk+-3.0 webkit2gtk-4.1 x11`), `demo/Dockerfile` (+ `libwebkit2gtk-4.1-dev`), `tests/LinuxPlatformTests.cpp` + `tests/run.sh` link flags; Create `tests/LinuxWebSmoke.cpp` and `tests/fixtures/web/` (a page with a button inside a cross-origin iframe served from a second local port).

**Interfaces:**
- Consumes: Task 1 `WebPages::*`, Task 2 `WebPointer::*`.
- Produces (namespace `LinuxWeb`): `bool Available()` (GTK initialised on X11 and the SDL window attached); `void Attach(unsigned long x11Window)`; `void Pump()`; `void OpenPage(const std::string& url, WebPointer::Mode, std::function<void(WebKitWebView*)> onLoaded)`; `void OpenHtml(const std::string& html, WebPointer::Mode)`; `void Close()`; `bool IsOpen()`; `void ShowInline(int x,int y,int w,int h,int radius,const std::string& html)`; `void HideInline()`; `bool HandleEvent(const SDL_Event&)` (full-screen page open: controller buttons, axes and keys go to the page / pointer; returns true when consumed); test hooks `void PointerTo(int x,int y)`, `void Click()`, `std::string RunJs(const std::string&)` (sync, pumps until done, for the smoke test).
- Platform on Linux: `CanVerifyInBrowser`, `CanPlayTrailers`, `CanPlayInlineTrailers` = `LinuxWeb::Available()`; `VerifyInBrowser`/`PassHostCheck` open the page with a top bar ("Pass the check, then Plunder continues on its own" / "Checking FuckingFast — this usually passes by itself", a Close button), test the Global Constraints JS on each load-finished, read cookies from WebKit's cookie manager for the page URL (JoinCookies), and set the result `TakeVerifyResult`/`TakeHostCheckResult` return once; closed first → empty / passed=false; opening while open closes the old one first. Host check: `create` signal returns NULL (no pop-ups). User-Agent = the web view's. `PlayTrailer` → `OpenHtml(TrailerPage(..., false), Trailer)`; `ShowInlineTrailer` → `ShowInline(...)` (no input, fades in on `playing`); `ShowDownloadStage` → `OpenHtml(StagePage(res/download-stage.html, …), Stage)` with fonts from `res/`, `plunder:close` navigation closes it, `UpdateDownloadStage` runs the page's update function as Android does.
- Pointer drawn as a GTK overlay widget (24 px ring, accent `#2dd4bf`, white outline) above the web view, hidden while the mouse moves; A sends a synthesised button press/release at the pointer into the web view's window; right stick sends scroll events.

- [ ] Tests first: `LinuxPlatformTests` — without a display (`DISPLAY` unset) `CanVerifyInBrowser()` is false and `WebTakesEvent` returns false; run: fails to link (no LinuxWeb). Implement; run: passes.
- [ ] Smoke (`tests/LinuxWebSmoke.cpp`, run under Xvfb in plunder-demo, not in `run.sh`): opens the fixture page in Page mode, `PointerTo` the iframe button's centre (from `RunJs` of its rect), `Click()`, then `RunJs("window.clicked")` == `"true"` (the iframe posts a message to its parent on click). Expected output `web smoke passed`.
- [ ] Build `make PLATFORM=linux` (plunder-demo, rebuilt with webkit) and run the app under Xvfb: open Vimm's check from the fixtures game page and screenshot it showing the page with the top bar inside the Plunder window.
- [ ] Trimui/Knulli builds (plunder-build) and the APK still build. Commit "Linux: built-in browser with a controller pointer".

### Task 4: FitGirl on Linux

**Files:** Modify `src/scraper/Sites.cpp`; Test `tests/LinuxPlatformTests.cpp` (links `src/scraper/Sites.cpp` and what it needs) or `tests/SourcesTests.cpp`.

- [ ] Test first: built with `-DPLUNDER_PLATFORM_LINUX`, `Sites::Ids()` contains `"FitGirl"`; built without, it doesn't (existing behaviour, Trimui). Run: fails. Change the condition to Android or Linux. Run: passes. Check (read) that the file host cookie path (`src/net/FuckingFast.cpp`) only keeps it in memory on Linux too. Commit "FitGirl on Linux".

### Task 5: Packaging and notes

**Files:** Modify `packaging/linux/Dockerfile.deb` (+ `libwebkit2gtk-4.1-dev libgtk-3-dev libx11-dev`), `packaging/linux/io.github.stefanangelovski.Plunder.yml` (runtime `org.gnome.Platform`/`org.gnome.Sdk` `47`), `packaging/linux/build-flatpak.sh` and `.github/workflows/release.yml` (builder image `ghcr.io/flathub-infra/flatpak-github-actions:gnome-47`), `CHANGELOG.md` (Unreleased: FitGirl, checks and trailers on Linux, controller pointer).

- [ ] Build the .deb; `dpkg-deb -I` Depends lists `libwebkit2gtk-4.1-0`; install on clean `debian:bookworm` and run under Xvfb: starts, Home screenshot.
- [ ] Build the Flatpak with the GNOME runtime; install in the builder container and run: starts (offscreen video driver is not X11, so the browser stays off there: check the log says so and nothing crashes).
- [ ] Commit "Linux packages ship the browser".
