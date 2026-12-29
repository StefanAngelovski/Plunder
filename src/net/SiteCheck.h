#pragma once
#include <condition_variable>
#include <functional>
#include <mutex>
#include <string>

// A site whose every page sits behind a Cloudflare check (1337x). The user passes it in
// Plunder's browser; Plunder never solves it. The session (that browser's cookies and exact
// User-Agent) is kept in memory only, never written anywhere.
//
// Scrapers fetch from their own threads: with no session, or one the site refuses, Fetch asks
// the main thread to open the check, waits while the user passes it (the screen keeps showing
// that it's loading), then asks again once. The main thread calls Pump every frame.
namespace SiteCheck {

struct Session {
    bool passed = false;
    std::string cookies, userAgent;
};

// What a page request gave: the page, the check again (a 403, or Cloudflare's page; the
// session is dropped), or Failed (no answer, another error).
enum class Outcome { Page, NeedsCheck, Failed };
Outcome Judge(long status, const std::string& body);

class Gate {
public:
    // How the gate talks to the rest of the app (the platform's browser, the network).
    struct Hooks {
        std::function<void(const std::string& url, const std::string& title)> openCheck;   // main thread
        // Main thread: true once the opened check ended, with its result (passed=false: closed first).
        std::function<bool(Session& result)> takeCheck;
        // Any thread: the page fetched with the session (status 0: no answer).
        std::function<void(const std::string& url, const Session& session, long& status, std::string& body)> get;
    };
    explicit Gate(Hooks hooks) : hooks_(std::move(hooks)) {}

    // Any thread but the main one. The page, or "" (no answer, or the check closed unpassed).
    // checkUrl: the page the check opens on; title: the browser bar's text.
    std::string Fetch(const std::string& url, const std::string& checkUrl, const std::string& title);
    void Pump();   // main thread, every frame

    bool HasSession() const;
    void ClearSession();
    // A check closed without passing stops new ones from opening for this long, so the
    // fetches still queued behind it don't reopen it at once.
    void SetCooldownMs(long long ms) { cooldownMs_ = ms; }
    // Test clock (ms); default: steady_clock.
    void SetClock(std::function<long long()> now) { now_ = std::move(now); }

private:
    bool waitForCheck(const std::string& checkUrl, const std::string& title);
    long long now() const;

    Hooks hooks_;
    mutable std::mutex m_;
    std::condition_variable cv_;
    Session session_;
    enum class Phase { Idle, Wanted, Open } phase_ = Phase::Idle;
    std::string wantUrl_, wantTitle_;
    unsigned generation_ = 0;   // one more each time a check ends
    bool lastPassed_ = false;
    long long refusedAt_ = -1;  // when a check last closed unpassed
    long long cooldownMs_ = 3000;
    std::function<long long()> now_;
};

// Windows: pages are fetched by the browser the check was passed in (WinWeb), with its own fetch,
// as Cloudflare refuses any other client there. PageScript posts {id, kind:"page", status, body}
// (or {id, kind:"page", status:0, error}) back as JSON; ParsePageAnswer reads it.
std::string PageScript(const std::string& url, int id);
struct PageAnswer { int id = 0; long status = 0; std::string body, error; };
bool ParsePageAnswer(const std::string& json, PageAnswer& out);   // false: not such an answer

// The app's gate for 1337x (Linux and Windows): its hooks are the platform's browser.
Gate& App();

}  // namespace SiteCheck
