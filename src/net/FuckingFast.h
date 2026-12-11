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

// Thread-safe, memory only. SetSession marks the check as passed; the cookies may be
// empty (Cloudflare can let a device through without a challenge).
void SetSession(const std::string& cookies, const std::string& userAgent);
bool HasSession();
void ClearSession();

enum class Resolved { Ok, NeedsCheck, Failed };
// Fresh file link for a part page. No session: NeedsCheck without a request.
// A refused session (403 / "Just a moment") is cleared and gives NeedsCheck.
Resolved Resolve(const std::string& pageUrl, std::string& fileUrl, std::string* error = nullptr);

bool IsChallenge(long status, const std::string& body);

// The HTTP status the queue should see when a download from a freshly resolved
// file link failed with `status`: a 4xx there means the link expired (or was
// refused) mid-transfer, so it's reported as transient (0): the queue backs off
// and the next transfer resolves a fresh link. An expired session is caught by
// that Resolve (NeedsCheck). Other statuses pass through.
long StatusAfterResolvedDownload(long status);

}  // namespace FuckingFast
