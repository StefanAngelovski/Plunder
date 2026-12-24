#include "FuckingFast.h"

#include <cctype>
#include <mutex>

#include <json-c/json.h>

#include "Http.h"
#include "SoupHttp.h"
#if defined(PLUNDER_PLATFORM_WINDOWS)
#include "../platform/WinWeb.h"
#endif

namespace FuckingFast {
namespace {

std::mutex g_mutex;
bool g_passed = false;   // the user passed the check (Cloudflare may not have set any cookie)
std::string g_cookies;
std::string g_userAgent;

const std::string kHost = "https://fuckingfast.co/";

std::string pageId(const std::string& url) {
    if (url.compare(0, kHost.size(), kHost) != 0) return "";
    std::string rest = url.substr(kHost.size());
    rest = rest.substr(0, rest.find_first_of("#?"));
    if (rest.empty() || rest.find('/') != std::string::npos) return "";
    return rest;
}

// A JavaScript string literal (JSON's quoting).
std::string jsQuote(const std::string& s) {
    json_object* o = json_object_new_string(s.c_str());
    std::string out = json_object_to_json_string_ext(o, JSON_C_TO_STRING_PLAIN | JSON_C_TO_STRING_NOSLASHESCAPE);
    json_object_put(o);
    return out;
}

bool plainId(const std::string& id) {
    for (char c : id)
        if (!std::isalnum((unsigned char)c) && c != '-' && c != '_') return false;
    return !id.empty();
}

std::string lower(std::string s) {
    for (auto& c : s) c = (char)std::tolower((unsigned char)c);
    return s;
}

}  // namespace

bool IsPageUrl(const std::string& url) { return !pageId(url).empty(); }

std::string GoUrl(const std::string& pageUrl) {
    std::string id = pageId(pageUrl);
    return id.empty() ? "" : kHost + "f/" + id + "/go";
}

std::string RedirectFrom(const std::string& headers) {
    const std::string key = "hx-redirect:";
    size_t pos = 0;
    while (pos < headers.size()) {
        size_t end = headers.find('\n', pos);
        if (end == std::string::npos) end = headers.size();
        std::string line = headers.substr(pos, end - pos);
        pos = end + 1;
        if (lower(line.substr(0, key.size())) != key) continue;
        std::string v = line.substr(key.size());
        size_t a = v.find_first_not_of(" \t\r\n");
        if (a == std::string::npos) return "";
        size_t b = v.find_last_not_of(" \t\r\n");
        return v.substr(a, b - a + 1);
    }
    return "";
}

void SetSession(const std::string& cookies, const std::string& userAgent) {
    std::lock_guard<std::mutex> l(g_mutex);
    g_passed = true;
    g_cookies = cookies;
    g_userAgent = userAgent;
}

bool HasSession() {
    std::lock_guard<std::mutex> l(g_mutex);
    return g_passed;
}

void ClearSession() {
    std::lock_guard<std::mutex> l(g_mutex);
    g_passed = false;
    g_cookies.clear();
    g_userAgent.clear();
}

bool IsChallenge(long status, const std::string& body) {
    return status == 403 || body.find("Just a moment") != std::string::npos;
}

Resolved Resolve(const std::string& pageUrl, std::string& fileUrl, std::string* error) {
    std::string cookies, ua;
    bool passed;
    {
        std::lock_guard<std::mutex> l(g_mutex);
        passed = g_passed;
        cookies = g_cookies;
        ua = g_userAgent;
    }
    if (!passed) return Resolved::NeedsCheck;
    std::string go = GoUrl(pageUrl);
    if (go.empty()) { if (error) *error = "not a fuckingfast page"; return Resolved::Failed; }

#if defined(PLUNDER_PLATFORM_WINDOWS)
    // As the browser the check was passed in: its own fetch (curl and WinHTTP get the challenge).
    InPageAnswer a;
    if (!WinWeb::FetchFileLink(pageUrl, a)) { ClearSession(); return Resolved::NeedsCheck; }   // that page is gone
    return Decide(a.status, a.challenge, a.redirect, a.error, fileUrl, error);
#else
    Http::Request r;
    r.url = go;
    r.userAgent = ua;
    r.headers = {"HX-Request: true", "HX-Current-URL: " + pageUrl.substr(0, pageUrl.find('#')),
                 "Origin: https://fuckingfast.co"};
    if (!cookies.empty()) r.headers.push_back("Cookie: " + cookies);
    r.failOnHttpError = false;
    r.keepHeaders = true;
    r.timeoutSeconds = 30;
    r.postData = "";
    // An empty body must still be a POST.
    r.forcePost = true;
#if defined(PLUNDER_PLATFORM_LINUX)
    Http::Response resp = SoupHttp::Fetch(r);   // as the browser the check was passed in: curl gets 403
#else
    Http::Response resp = Http::Fetch(r);
#endif
    if (!resp.ok) { if (error) *error = resp.error; return Resolved::Failed; }
    return Decide(resp.status, IsChallenge(resp.status, resp.body), RedirectFrom(resp.headers), "", fileUrl, error);
#endif
}

Resolved Decide(long status, bool challenge, const std::string& redirect, const std::string& transportError,
                std::string& fileUrl, std::string* error) {
    if (status == 0) { if (error) *error = transportError.empty() ? "no answer" : transportError; return Resolved::Failed; }
    if (challenge || status == 403) { ClearSession(); return Resolved::NeedsCheck; }
    if (status == 200 && !redirect.empty()) { fileUrl = redirect; return Resolved::Ok; }
    if (error) *error = "HTTP " + std::to_string(status) + (redirect.empty() ? ", no link" : "");
    return Resolved::Failed;
}

std::string InPageGoScript(const std::string& pageUrl, int id) {
    const std::string pid = pageId(pageUrl);
    if (!plainId(pid)) return "";
    const std::string go = jsQuote(kHost + "f/" + pid + "/go"), current = jsQuote(kHost + pid), n = std::to_string(id);
    return "(async()=>{const send=m=>window.chrome.webview.postMessage(JSON.stringify(Object.assign({id:" + n + "},m)));"
           "try{const r=await fetch(" + go + ",{method:'POST',credentials:'include',headers:{'HX-Request':'true','HX-Current-URL':" +
           current + "}});const t=await r.text();"
           "send({status:r.status,redirect:r.headers.get('hx-redirect')||'',challenge:t.indexOf('Just a moment')>=0});"
           "}catch(e){send({status:0,error:String(e)});}})();";
}

bool ParseInPageAnswer(const std::string& json, InPageAnswer& out) {
    json_object* o = json_tokener_parse(json.c_str());
    if (!o) return false;
    json_object *id = nullptr, *v = nullptr;
    bool ok = json_object_is_type(o, json_type_object) && json_object_object_get_ex(o, "id", &id) && json_object_is_type(id, json_type_int);
    if (ok) {
        out = InPageAnswer{};
        out.id = json_object_get_int(id);
        if (json_object_object_get_ex(o, "status", &v)) out.status = (long)json_object_get_int64(v);
        if (json_object_object_get_ex(o, "redirect", &v) && json_object_is_type(v, json_type_string)) out.redirect = json_object_get_string(v);
        if (json_object_object_get_ex(o, "error", &v) && json_object_is_type(v, json_type_string)) out.error = json_object_get_string(v);
        if (json_object_object_get_ex(o, "challenge", &v)) out.challenge = json_object_get_boolean(v);
    }
    json_object_put(o);
    return ok;
}

long StatusAfterResolvedDownload(long status) { return status >= 400 && status < 500 ? 0 : status; }

}  // namespace FuckingFast
