#pragma once
#include <string>

// fuckingfast.co hosts FitGirl's files behind a Cloudflare check. The user passes
// the check in Plunder's web view; the session (cookies + that web view's exact
// User-Agent) is kept here in memory only, never written anywhere. Plunder never
// solves the check itself: Resolve only sends the user's session.
namespace FuckingFast {

// https://fuckingfast.co/<id>[#name]: a part page (not dl.fuckingfast.co).
bool IsPageUrl(const std::string& url);
// https://fuckingfast.co/<id>#x -> https://fuckingfast.co/f/<id>/go ("" if not a page url).
std::string GoUrl(const std::string& pageUrl);
// Value of the Hx-Redirect header (case-insensitive name, trimmed); "" if absent.
std::string RedirectFrom(const std::string& headers);

// Thread-safe, memory only.
void SetSession(const std::string& cookies, const std::string& userAgent);
bool HasSession();
void ClearSession();

enum class Resolved { Ok, NeedsCheck, Failed };
// Fresh file link for a part page. No session: NeedsCheck without a request.
// A refused session (403 / "Just a moment") is cleared and gives NeedsCheck.
Resolved Resolve(const std::string& pageUrl, std::string& fileUrl, std::string* error = nullptr);

bool IsChallenge(long status, const std::string& body);

}  // namespace FuckingFast
