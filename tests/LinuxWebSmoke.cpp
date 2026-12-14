// The Linux built-in browser, for real: run under an X server (tests/linux-web-smoke.sh starts
// Xvfb and two local web servers). Drives it with the SDL controller events a pad sends.
#include <SDL2/SDL.h>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <unistd.h>
#include "../src/platform/LinuxWeb.h"
#include "../src/platform/Platform.h"

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { std::printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); ++failures; } } while (0)

static void frames(int ms) {
    const Uint32 end = SDL_GetTicks() + ms;
    while (SDL_GetTicks() < end) {
        SDL_Event e;
        while (SDL_PollEvent(&e)) Platform::WebTakesEvent(e);
        Platform::PumpWeb();
        SDL_Delay(8);
    }
}
static bool sendButton(int button, bool down) {
    SDL_Event e{};
    e.type = down ? SDL_CONTROLLERBUTTONDOWN : SDL_CONTROLLERBUTTONUP;
    e.cbutton.which = 0;
    e.cbutton.button = (Uint8)button;
    e.cbutton.state = down ? SDL_PRESSED : SDL_RELEASED;
    return Platform::WebTakesEvent(e);
}
static bool sendAxis(int axis, int value) {
    SDL_Event e{};
    e.type = SDL_CONTROLLERAXISMOTION;
    e.caxis.which = 0;
    e.caxis.axis = (Uint8)axis;
    e.caxis.value = (Sint16)value;
    return Platform::WebTakesEvent(e);
}
static bool waitFor(const std::string& js, int ms = 8000) {
    for (int t = 0; t < ms; t += 50) {
        if (LinuxWeb::RunJsSync(js) == "true") return true;
        frames(50);
    }
    return false;
}

int main() {
    setenv("SDL_VIDEODRIVER", "x11", 1);
    if (SDL_Init(SDL_INIT_VIDEO) != 0) { std::printf("no X display: %s\n", SDL_GetError()); return 1; }
    SDL_Window* window = SDL_CreateWindow("Plunder", 0, 0, 1280, 720, SDL_WINDOW_SHOWN);
    Platform::AttachWindow(window);
    CHECK(Platform::CanVerifyInBrowser());
    CHECK(Platform::CanPlayTrailers());

    // A page: the pointer clicks a button inside another site's frame; the right stick scrolls.
    int closed = 0;
    LinuxWeb::OpenUrl("http://127.0.0.1:8701/index.html", WebPointer::Mode::Page, "", nullptr, [&] { ++closed; });
    CHECK(LinuxWeb::IsOpen());
    CHECK(waitFor("document.readyState === 'complete' && document.querySelector('iframe') !== null"));
    frames(1200);   // the frame loads
    LinuxWeb::PointerTo(200, 140);
    CHECK(sendButton(SDL_CONTROLLER_BUTTON_A, true));
    frames(80);
    CHECK(sendButton(SDL_CONTROLLER_BUTTON_A, false));
    CHECK(waitFor("window.clicked === true", 3000));
    CHECK(sendAxis(SDL_CONTROLLER_AXIS_RIGHTY, 32767));
    frames(500);
    sendAxis(SDL_CONTROLLER_AXIS_RIGHTY, 0);
    CHECK(waitFor("window.scrollY > 100", 2000));
    // The left stick moves the pointer (from where it was).
    sendAxis(SDL_CONTROLLER_AXIS_LEFTX, 32767);
    frames(300);
    sendAxis(SDL_CONTROLLER_AXIS_LEFTX, 0);
    CHECK(LinuxWeb::PointerX() > 300);
    // B at the first page closes it; its release doesn't reach the app either.
    CHECK(sendButton(SDL_CONTROLLER_BUTTON_B, true));
    frames(100);
    CHECK(!LinuxWeb::IsOpen());
    CHECK(closed == 1);
    CHECK(sendButton(SDL_CONTROLLER_BUTTON_B, false));
    // Closed: the app gets its buttons again.
    CHECK(!sendButton(SDL_CONTROLLER_BUTTON_A, true));
    CHECK(!sendButton(SDL_CONTROLLER_BUTTON_A, false));

    // Opening a page while one is open closes the first (it reports closed).
    int closedFirst = 0, closedSecond = 0;
    LinuxWeb::OpenUrl("http://127.0.0.1:8701/index.html", WebPointer::Mode::Page, "", nullptr, [&] { ++closedFirst; });
    LinuxWeb::OpenUrl("http://127.0.0.1:8701/index.html", WebPointer::Mode::Page, "", nullptr, [&] { ++closedSecond; });
    CHECK(closedFirst == 1 && closedSecond == 0);
    LinuxWeb::Close();
    CHECK(closedSecond == 1);

    // Vimm's check: once the page with the download form shows, the session cookie comes back.
    Platform::VerifyInBrowser("http://127.0.0.1:8701/vimm.html");
    std::string session;
    bool got = false;
    for (int t = 0; t < 8000 && !got; t += 50) { got = Platform::TakeVerifyResult(session); frames(50); }
    CHECK(got);
    CHECK(session.find("PHPSESSID=smoke123") != std::string::npos);
    CHECK(!LinuxWeb::IsOpen());
    CHECK(!Platform::TakeVerifyResult(session));   // once

    // A check opened while another is open: the first reports closed, the second's result still comes.
    Platform::VerifyInBrowser("http://127.0.0.1:8701/index.html");   // never passes
    frames(300);
    Platform::VerifyInBrowser("http://127.0.0.1:8701/vimm.html");
    session.clear();
    for (int t = 0; t < 8000 && session.find("smoke123") == std::string::npos; t += 50) {
        Platform::TakeVerifyResult(session);
        frames(50);
    }
    CHECK(session.find("PHPSESSID=smoke123") != std::string::npos);

    // A page can't save files (an ad's download link on a file host's page).
    LinuxWeb::OpenUrl("http://127.0.0.1:8701/index.html", WebPointer::Mode::Page, "", nullptr, nullptr);
    CHECK(waitFor("document.readyState === 'complete'"));
    LinuxWeb::RunJsSync("var a=document.createElement('a');a.href='/file.bin';a.download='file.bin';a.textContent='Download';"
                        "a.style.cssText='position:fixed;left:600px;top:400px;width:200px;height:80px;display:block;background:#fff';"
                        "document.body.appendChild(a);true");
    frames(200);
    LinuxWeb::PointerTo(700, 440);
    sendButton(SDL_CONTROLLER_BUTTON_A, true);
    frames(80);
    sendButton(SDL_CONTROLLER_BUTTON_A, false);
    frames(2000);
    LinuxWeb::Close();
    const std::string home = std::getenv("HOME") ? std::getenv("HOME") : "";
    CHECK(!home.empty() && access((home + "/Downloads/file.bin").c_str(), F_OK) != 0 && access((home + "/file.bin").c_str(), F_OK) != 0);

    // Closing a check first: an empty result.
    Platform::PassHostCheck("http://127.0.0.1:8701/index.html");
    frames(500);
    sendButton(SDL_CONTROLLER_BUTTON_START, true);
    sendButton(SDL_CONTROLLER_BUTTON_START, false);
    std::string cookies, ua;
    bool passed = true;
    got = false;
    for (int t = 0; t < 2000 && !got; t += 50) { got = Platform::TakeHostCheckResult(cookies, ua, passed); frames(50); }
    CHECK(got && !passed && cookies.empty());

    // A trailer: B closes it.
    Platform::PlayTrailer("http://127.0.0.1:8701/none.mp4", "");
    frames(300);
    CHECK(LinuxWeb::IsOpen());
    sendButton(SDL_CONTROLLER_BUTTON_B, true);
    sendButton(SDL_CONTROLLER_BUTTON_B, false);
    frames(100);
    CHECK(!LinuxWeb::IsOpen());

    // The window closes with a page still open: nothing crashes.
    LinuxWeb::OpenUrl("http://127.0.0.1:8701/index.html", WebPointer::Mode::Page, "", nullptr, nullptr);
    frames(300);
    Platform::AttachWindow(nullptr);
    SDL_DestroyWindow(window);
    SDL_Quit();

    if (failures == 0) std::printf("web smoke passed\n");
    return failures ? 1 : 0;
}
