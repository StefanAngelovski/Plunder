#include "SiteCheck.h"

#include <chrono>

#include <json-c/json.h>

namespace SiteCheck {

Outcome Judge(long status, const std::string& body) {
    if (body.substr(0, 4096).find("<title>Just a moment") != std::string::npos) return Outcome::NeedsCheck;
    if (status == 403) return Outcome::NeedsCheck;
    if (status >= 200 && status < 300) return Outcome::Page;
    return Outcome::Failed;
}

long long Gate::now() const {
    if (now_) return now_();
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

bool Gate::HasSession() const {
    std::lock_guard<std::mutex> l(m_);
    return session_.passed;
}

void Gate::ClearSession() {
    std::lock_guard<std::mutex> l(m_);
    session_ = Session{};
}

std::string Gate::Fetch(const std::string& url, const std::string& checkUrl, const std::string& title) {
    for (int attempt = 0; attempt < 2; ++attempt) {
        Session s;
        {
            std::lock_guard<std::mutex> l(m_);
            s = session_;
        }
        if (s.passed) {
            long status = 0;
            std::string body;
            if (hooks_.get) hooks_.get(url, s, status, body);
            const Outcome o = Judge(status, body);
            if (o == Outcome::Page) return body;
            if (o == Outcome::Failed) return "";
            std::lock_guard<std::mutex> l(m_);   // refused: drop it (unless a newer one came meanwhile)
            if (session_.cookies == s.cookies && session_.userAgent == s.userAgent) session_ = Session{};
        }
        if (attempt == 1 || !waitForCheck(checkUrl, title)) return "";
    }
    return "";
}

// Asks the main thread for the check (one for every thread waiting) and waits for it to end.
bool Gate::waitForCheck(const std::string& checkUrl, const std::string& title) {
    std::unique_lock<std::mutex> l(m_);
    if (session_.passed) return true;   // another thread's check passed meanwhile
    if (phase_ == Phase::Idle) {
        if (refusedAt_ >= 0 && now() - refusedAt_ < cooldownMs_) return false;
        phase_ = Phase::Wanted;
        wantUrl_ = checkUrl;
        wantTitle_ = title;
    }
    const unsigned started = generation_;
    // The user may take a while; a check left open this long counts as closed.
    cv_.wait_for(l, std::chrono::minutes(15), [&] { return generation_ != started; });
    return generation_ != started && lastPassed_;
}

void Gate::Pump() {
    std::string url, title;
    {
        std::lock_guard<std::mutex> l(m_);
        if (phase_ == Phase::Wanted) {
            phase_ = Phase::Open;
            url = wantUrl_;
            title = wantTitle_;
        } else if (phase_ != Phase::Open) {
            return;
        }
    }
    if (!url.empty()) {
        if (hooks_.openCheck) hooks_.openCheck(url, title);
        return;
    }
    Session result;
    if (!hooks_.takeCheck || !hooks_.takeCheck(result)) return;
    std::lock_guard<std::mutex> l(m_);
    phase_ = Phase::Idle;
    lastPassed_ = result.passed;
    if (result.passed) {
        session_ = result;
        refusedAt_ = -1;
    } else {
        refusedAt_ = now();
    }
    ++generation_;
    cv_.notify_all();
}

namespace {
std::string jsQuote(const std::string& s) {
    json_object* o = json_object_new_string(s.c_str());
    std::string out = json_object_to_json_string_ext(o, JSON_C_TO_STRING_PLAIN | JSON_C_TO_STRING_NOSLASHESCAPE);
    json_object_put(o);
    return out;
}
}  // namespace

std::string PageScript(const std::string& url, int id) {
    const std::string n = std::to_string(id);
    return "(async()=>{const send=m=>window.chrome.webview.postMessage(JSON.stringify(Object.assign({id:" + n + ",kind:'page'},m)));"
           "try{const r=await fetch(" + jsQuote(url) + ",{credentials:'include'});const t=await r.text();"
           "send({status:r.status,body:t});}catch(e){send({status:0,error:String(e)});}})();";
}

bool ParsePageAnswer(const std::string& json, PageAnswer& out) {
    json_object* o = json_tokener_parse(json.c_str());
    if (!o) return false;
    json_object *id = nullptr, *kind = nullptr, *v = nullptr;
    const bool ok = json_object_is_type(o, json_type_object) && json_object_object_get_ex(o, "id", &id) &&
                    json_object_is_type(id, json_type_int) && json_object_object_get_ex(o, "kind", &kind) &&
                    json_object_is_type(kind, json_type_string) && std::string(json_object_get_string(kind)) == "page";
    if (ok) {
        out = PageAnswer{};
        out.id = json_object_get_int(id);
        if (json_object_object_get_ex(o, "status", &v)) out.status = (long)json_object_get_int64(v);
        if (json_object_object_get_ex(o, "body", &v) && json_object_is_type(v, json_type_string)) out.body = json_object_get_string(v);
        if (json_object_object_get_ex(o, "error", &v) && json_object_is_type(v, json_type_string)) out.error = json_object_get_string(v);
    }
    json_object_put(o);
    return ok;
}

}  // namespace SiteCheck
