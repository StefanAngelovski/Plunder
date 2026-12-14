# A built-in browser for the Linux version, driven by a controller — design

## Intent

On Android, Plunder shows web pages inside the app (Android's web view) for four things: the
"are you human" checks (FitGirl's file host, Vimm's Lair), full-screen trailers (YouTube's player or
a video file), the muted trailer inside a game card, and the download screen with the trailer behind
the progress. The Linux version has none of these, so FitGirl is hidden, Vimm's check can't be done
and there are no trailers.

The user's rule for the PC version: **everything must be doable with a controller, the checks
included.** Mouse and keyboard keep working too.

## Goals

- The Linux version gets all four browser features, through the same `Platform::` calls Android
  implements (`VerifyInBrowser`/`TakeVerifyResult`, `PassHostCheck`/`TakeHostCheckResult`,
  `PlayTrailer`, `ShowInlineTrailer`/`HideInlineTrailer`, `ShowDownloadStage`/...), so the screens
  don't change.
- FitGirl is listed on Linux (`Sites.cpp` adds it where the host check works).
- In the browser, a controller works everywhere: the left stick (and D-pad) moves an on-screen
  pointer, A clicks, the right stick scrolls, B goes back (closes at the first page), Start/Menu
  closes. Trailers keep Android's keys: A play/pause, Y mute, B close.
- The .deb and the Flatpak both ship it.

## Non-goals

- Windows (it will use Microsoft's WebView2 the same way, later).
- The desktop layout from the "Plunder desktop layout" mockup: a separate piece of work, next.
- Getting past any check automatically. The user always passes it themselves, as on Android.

## Anti-goals

- A check page the controller can't finish (the reason option 2 was rejected).
- A browser that opens as a separate window the user has to find or alt-tab to.

## Approaches (picked by the user: 1)

1. **A browser inside Plunder with a controller pointer** (chosen): WebKitGTK, the engine GNOME's
   apps use, shown inside Plunder's window; a pointer drawn over it, moved by the stick.
2. A browser moved through with the D-pad (focus jumps between links): often can't reach the
   checkbox, which sits in a frame from another site. Rejected.
3. Only a video player for trailers: no checks, no YouTube. Rejected.

## How it works (my calls; the user handed over the how)

- **Engine**: WebKitGTK (`webkit2gtk-4.1`, GTK 3), linked into the Linux build and run in the app's
  own process: GTK's event loop is pumped once per frame from Plunder's main loop.
- **Inside Plunder's window**: the browser is a borderless GTK window made a child of Plunder's
  SDL window (X11 reparenting, using the window id SDL reports), so it moves and closes with the app
  and is never a separate window to find. The Linux build therefore runs SDL on X11 (native X11, or
  XWayland under a Wayland desktop and on the Steam Deck's Game Mode).
  - Full-screen uses (checks, trailers, download screen) cover the whole window.
  - Card trailers use the card's rectangle, muted and looping, and never take input, as on Android.
- **Controller pointer**: Plunder keeps reading the pad (with SDL's background-events hint, since
  the browser has the keyboard focus) and, while a page is open, turns stick movement into a pointer
  drawn over the page and A into a real click sent into the page (GTK synthesised events), so a
  checkbox inside another site's frame is clickable. Pointer speed follows how far the stick is
  pushed. The mouse and keyboard reach the page directly.
- **Same pages as Android**: the trailer page and `res/download-stage.html` are reused; the
  check flows return the same values (Vimm's `PHPSESSID`; the file host's cookies and exact
  User-Agent), read from WebKit's cookie manager.
- **Packaging**: the .deb depends on `libwebkit2gtk-4.1-0` (Ubuntu 22.04+, Debian 12+); the Flatpak
  moves to the GNOME runtime (it includes WebKitGTK) from the freedesktop one.

## Constraints

- No Cloudflare bypass of any kind, no decoding of their scripts: the page runs as in any browser
  and the user passes it.
- FitGirl's host cookie stays in memory only, never written to disk (same as Android); Vimm's
  `PHPSESSID` is handled as today.
- Trimui, Knulli and Android builds unchanged.

## Risks

- **Steam Deck Game Mode** shows one window per app; a child window inside Plunder's should show
  with it, but it can only be confirmed on a Deck.
- **Pure Wayland sessions without XWayland** (rare) would get no browser: the features stay
  hidden there, as today.

## Left to the builder

- How the GTK loop and SDL's loop share the frame; the pointer's look and speed curve.
- Tests: the pure parts (pointer movement from stick values, the key mapping per mode, the cookie
  string built from WebKit's cookies, `Sites::Ids()` on Linux including FitGirl) as unit tests; the
  rest checked by running it (Xvfb in a container: open a local test page with a button inside a
  cross-origin frame, click it with injected controller events).
