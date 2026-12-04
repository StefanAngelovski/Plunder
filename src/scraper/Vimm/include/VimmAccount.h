#pragma once
#include <string>

// Vimm's Lair session (Settings -> Vimm's Lair).
//
// Vimm's game pages (where the download links are) sit behind a "are you
// human" check. The user passes it once in a real browser: on Android in
// Plunder's own web view, elsewhere on a phone or PC, then types the session
// code (the PHPSESSID cookie) into Plunder. Plunder sends that session to
// vimm.net only, the same way the browser does. Saved in vimm_session.txt
// next to the app (a curl cookie file).
namespace VimmAccount {
    // Saves a session. Accepts the bare code or a pasted cookie line
    // ("PHPSESSID=…; counted=1"). False with a message in `error` if it isn't one.
    bool SetSession(const std::string& input, std::string& error);
    void Clear();
    bool HasSession();
    // Changes whenever a session is saved, so screens can tell a new one from the one they tried.
    int Generation();
    // The session code from `input`, or "" if it doesn't look like one.
    std::string ParseSessionId(const std::string& input);
    // True for vimm.net and its subdomains (https only).
    bool IsVimmUrl(const std::string& url);
    // Cookie file to send with a request to `url`: the session file when one is
    // saved and `url` is on vimm.net itself, else empty.
    std::string CookieFileFor(const std::string& url);
}
