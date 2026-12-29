#pragma once
#include <string>
#include <vector>
#include "../ui/Prefs.h"

struct SDL_Window;
struct SDL_Rect;
union SDL_Event;

// Everything that differs between the operating systems Plunder ships for.
// The build picks one with `make PLATFORM=...` (see Makefile):
//
//   trimui  (default)  Trimui stock OS and CrossMix OS: app in /mnt/SDCARD/Apps/Plunder,
//                      ROMs in /mnt/SDCARD/Roms/<GBA|SFC|MD...>
//   knulli             Knulli: app in /userdata/roms/ports/Plunder (started by
//                      ports/Plunder.sh), ROMs in /userdata/roms/<gba|snes|megadrive...>
//   android            APK (android/): app files in the app's private storage, ROMs in
//                      a shared folder (default /storage/emulated/0/ROMs/<gba|snes...>,
//                      ES-DE folder names)
//   linux              Linux desktops (.deb, Flatpak): data in ~/.local/share/Plunder, read-only
//                      files in <prefix>/share/plunder, ROMs in ~/Emulation/roms/<gba|snes...>
//                      (ES-DE / EmuDeck folder names)
//   windows            Windows x64 (a zip): data in %LOCALAPPDATA%\Plunder, read-only files next
//                      to Plunder.exe, ROMs in %USERPROFILE%\Emulation\roms\<gba|snes...>
//
// Internally a console is identified by its Trimui stock folder name ("GBA",
// "SFC", "MD"; see consolePolicies/ConsoleFolderMap.h). RomFolder() turns that
// into the folder name used on this OS.
namespace Platform {

// Call first thing in main(). On Android: unpacks the app's files (images,
// fonts, ...) from the APK on first start or after an update and makes the
// app folder the working directory, so relative paths work as on the devices.
void Init();

// SDL_CreateWindow flags: fullscreen (Android's status and navigation bars hidden) on Android.
unsigned WindowFlags();

// Text is typed with the OS's own keyboard (Android) instead of Plunder's
// gamepad keyboard (OnscreenKeyboard).
bool UseSystemKeyboard();

// Folder picker of the OS (Android). PickFolder opens it; the result arrives
// later through TakePickedFolder (poll it, e.g. every frame): true once, with
// the `key` given to PickFolder, the chosen path ("" if canceled or not a
// local folder) and whether the user canceled.
bool CanPickFolder();
void PickFolder(const std::string& key);
bool TakePickedFolder(std::string& key, std::string& path, bool& canceled);

// Opening a .torrent file with the OS's file chooser (Linux, Windows). PickTorrentFile opens it; the
// result arrives later through TakePickedFile (poll it every frame): true once, with the path
// ("" if canceled) and whether the user canceled.
bool CanPickFile();
void PickTorrentFile();
bool TakePickedFile(std::string& path, bool& canceled);

// A site's "are you human" check, passed by the user in a real browser
// (Android: a web view over the app). VerifyInBrowser opens the page; when it
// closes, TakeVerifyResult returns true once with the site's session cookie
// (PHPSESSID) if the page opened past the check, or "" if it was closed first.
// Opening a web page in the device's browser (Android, Linux, Windows; the handhelds have none).
bool CanOpenUrl();
bool OpenUrl(const std::string& url);

bool CanVerifyInBrowser();
void VerifyInBrowser(const std::string& url);
bool TakeVerifyResult(std::string& session);

// A file host's Cloudflare check (FuckingFast), passed by the user in the same kind
// of web view. PassHostCheck opens the url; TakeHostCheckResult then returns true
// once: passed = the check was passed, with the web view's cookies and exact User-Agent
// (empty and passed=false if it was closed first). Not Android: no-op / false.
void PassHostCheck(const std::string& url);
bool TakeHostCheckResult(std::string& cookies, std::string& userAgent, bool& passed);
// The same for a site whose every page is behind the check (1337x, SiteCheck), in its own slot so
// it never takes FuckingFast's result: barTitle is the browser bar's text. Linux and Windows;
// elsewhere a no-op / false.
void PassSiteCheck(const std::string& url, const std::string& barTitle);
bool TakeSiteCheckResult(std::string& cookies, std::string& userAgent, bool& passed);

// The Linux build's built-in browser (LinuxWeb.h), which the checks and trailers above and below
// use there. AttachWindow after creating the window (nullptr before destroying it); PumpWeb once
// per frame; WebTakesEvent(e) true = a page open over the app took the event, the app skips it.
// No-ops elsewhere (WebTakesEvent false).
void AttachWindow(SDL_Window* window);
void PumpWeb();
bool WebTakesEvent(const SDL_Event& e);

// Windows (WinTitleBar.cpp): the window has no system title bar, and the desktop top bar takes its
// place (it drags the window, and draws minimise, maximise and close). AttachTitleBar after creating
// the window; SetTitleBar each frame the top bar draws, with its height and its clickable parts in
// window coordinates (height 0 = no top bar: the system frame comes back). Elsewhere
// OwnTitleBar() is false and the rest do nothing.
enum class TitleButton { Minimise, Maximise, Close };
bool OwnTitleBar();
void AttachTitleBar(SDL_Window* window);
void SetTitleBar(int height, const std::vector<SDL_Rect>& buttons);
void TitleBarButton(TitleButton button);
bool TitleBarMaximised();

// Game trailers (PlatformTrailer.cpp). Android plays them over the app (YouTube's
// embed player, or a video file); other systems can't play video.
bool CanPlayTrailers();
void PlayTrailer(const std::string& url, const std::string& youtubeId);
// A muted, looping trailer inside a game card (Android): a view over the app at a pixel rect
// (x, y, w, h; corners rounded by radiusPx) that never takes key or touch input from SDL. url /
// youtubeId as PlayTrailer's. CanPlayInlineTrailers is false elsewhere, where all three do nothing.
// Callers: src/app/InlineTrailer.h.
bool CanPlayInlineTrailers();
void ShowInlineTrailer(int x, int y, int w, int h, int radiusPx, const std::string& url, const std::string& youtubeId);
void HideInlineTrailer();

// Android: a real text box (EditText) over the field being typed into, so typing works as in any app:
// letters show at once, long-press selects, copy / paste, suggestions. HasNativeTextField is false
// elsewhere, where the others do nothing. Pixel rect; text is set only when setText (opening, or the
// app changed it), so the box's own edits are never overwritten. Text px, colours ARGB.
// Each edit comes back as an SDL event of type NativeTextEvent() with code kNativeTextChanged (the
// text: TakeNativeText) or kNativeTextDone (Enter / Search / Back).
bool HasNativeTextField();
// `hint` shows while the box is empty (in hintArgb), drawn by Android so it goes the moment a
// letter is typed.
void ShowNativeTextField(int x, int y, int w, int h, const std::string& text, bool setText, int textPx, unsigned textArgb,
                         unsigned accentArgb, const std::string& hint, unsigned hintArgb);
void FocusNativeTextField();   // brings the keyboard back
void HideNativeTextField();
unsigned NativeTextEvent();     // 0 until a field was shown
constexpr int kNativeTextChanged = 1, kNativeTextDone = 2;
std::string TakeNativeText();
// The download screen (Android): the trailer full screen behind the download's
// progress. config: JSON (see res/download-stage.html). state: queued, downloading,
// finishing, paused, done or failed; progress 0..1, or < 0 when unknown.
bool ShowDownloadStage(const std::string& configJson);
void UpdateDownloadStage(const std::string& state, float progress, const std::string& line);
bool DownloadStageOpen();   // false once the user closed it

// Downloads running in the background. Android: a foreground service with a
// notification ("2 games · 45%") keeps Plunder alive in the background; with
// active == 0 it stops (posting `text`, e.g. "Downloads finished", if not empty).
// Elsewhere nothing happens. Safe to call from any thread.
void DownloadsChanged(int active, int percent, const std::string& text);
// The downloads notification was tapped: true once (then show the Downloads screen).
bool TakeOpenDownloadsRequest();
// Android: the activity saw KEYCODE_BUTTON_MODE (the controller's Guide / Home button) and
// consumed it, as SDL may not report it as a Guide button. True once per press. Others: false.
bool TakeGuideRequest();

// The device is a TV (Android: UI_MODE_TYPE_TELEVISION); picks the TV size class. Others: false.
bool IsTv();
// A Trimui (stock OS / CrossMix) or Knulli handheld build: Interface size Auto means Compact there.
constexpr bool kLinuxHandheld =
#if defined(PLUNDER_PLATFORM_TRIMUI) || defined(PLUNDER_PLATFORM_KNULLI)
    true;
#else
    false;
#endif
// The device has its own gamepad (Trimui, Knulli handhelds; Android: a non-external
// SOURCE_GAMEPAD input device, API 29+; Linux: a Steam Deck).
bool HasBuiltInGamepad();
// Interface size Auto means Compact on this device in landscape: Trimui and Knulli builds, and
// Android phones (not a TV, no built-in gamepad), where Handheld's controls are too small to tap.
inline bool PrefersCompact() {
#ifdef __ANDROID__
    static const bool phone = !IsTv() && !HasBuiltInGamepad();
    return phone;
#elif defined(PLUNDER_PLATFORM_LINUX)
    return HasBuiltInGamepad();   // a Steam Deck
#elif defined(PLUNDER_PLATFORM_WINDOWS)
    return false;
#else
    return kLinuxHandheld;
#endif
}

// A PC window (Windows; Linux, not a Steam Deck): Settings has Zoom, Ctrl + / Ctrl - zoom, and the
// canvas follows the window's pixels (MakeDesktopLayout) instead of a 720-unit screen.
inline bool IsDesktopWindow() {
#if defined(PLUNDER_PLATFORM_WINDOWS)
    return true;
#elif defined(PLUNDER_PLATFORM_LINUX)
    static const bool desk = !HasBuiltInGamepad();
    return desk;
#else
    return false;
#endif
}

// // Asks the OS for an orientation (Android: setRequestedOrientation; Auto = follow the device).
// Elsewhere nothing happens.
void SetRotation(ui::Rotation rotation);

// Android: keeps the system's back gesture off a strip along the left edge, where the Guide
// menu's swipe starts (pxPerUnit = real pixels per layout unit). Elsewhere nothing happens.
void SetEdgeGestureExclusion(float pxPerUnit);

// "Trimui", "Knulli", "Android", "Linux" or "Windows".
const char* Name();

// Folder the app runs from (holds the binary, config.json, images/, cache/...).
// Found from the running executable, so it works wherever the app is installed.
const std::string& AppDir();
// AppDir() + "/" + relative.
std::string AppPath(const std::string& relative);

// A full path to a local file ("/..."; on Windows also "C:/..." or "C:\..."), not a URL: a pack
// cover or a cached download rather than a site's cover address.
inline bool IsLocalPath(const std::string& path) {
    if (!path.empty() && path[0] == '/') return true;
#if defined(PLUNDER_PLATFORM_WINDOWS)
    const char d = path.size() >= 3 ? path[0] : 0;
    if (((d >= 'A' && d <= 'Z') || (d >= 'a' && d <= 'z')) && path[1] == ':' && (path[2] == '/' || path[2] == '\\'))
        return true;
#endif
    return false;
}

// Folder name for a console on this OS ("GBA" -> "gba" on Knulli); "" if this
// OS has no folder for it.
std::string RomFolder(const std::string& consoleId);
// Folder to save a console's ROMs in, "" if there is none (nothing to put the
// game in). The user's own folder for the console if set (created if needed),
// else this OS's usual one.
std::string RomDir(const std::string& consoleId);

// This OS's usual folder for a console (may not exist yet); "" if it has none.
std::string DefaultRomDir(const std::string& consoleId);
// The user's own folder for a console ("rom_folders" in config.json); "" if not set.
std::string CustomRomDir(const std::string& consoleId);
// Sets (or with "" clears) the user's folder for a console. False if config.json can't be written.
bool SetCustomRomDir(const std::string& consoleId, const std::string& path);

// Name of this OS's build in a GitHub release ("Plunder.zip", "Plunder_Knulli.zip"); "" on Linux.
const char* ReleaseAsset();
// The app installs its own updates (false on Linux: the package manager or Flatpak does).
bool SelfUpdates();

// Called after a ROM was added, so the OS's game list picks it up.
void RomsChanged();

// Called when main() is done (the app saved and closed everything): flushes the logs and ends
// the process without static destructors, which background threads may still be using.
// Android: also stops Android keeping and reusing the process (with this run's caches).
void Quit();

// Installs a downloaded update (the release asset at `path`). Linux: quits, and
// launch.sh applies the zip on the next start. Android: opens the system's
// install dialog for the APK.
void InstallUpdate(const std::string& path);

}  // namespace Platform
