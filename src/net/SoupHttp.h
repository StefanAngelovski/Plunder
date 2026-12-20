#pragma once
#include "Http.h"

// Linux desktop only: a request through libsoup, the HTTP library of the built-in browser
// (WebKitGTK), instead of curl. Cloudflare refuses curl's connections to fuckingfast.co (403
// "Just a moment", whatever the cookies and User-Agent) but lets the browser's through, so the
// request made with the session the user got in that browser goes the browser's way too.
// Same Request/Response as Http::Fetch; only url, postData/forcePost, userAgent, headers,
// timeoutSeconds, failOnHttpError and keepHeaders are used. Any thread (its own session).
namespace SoupHttp {

Http::Response Fetch(const Http::Request& request);

}  // namespace SoupHttp
