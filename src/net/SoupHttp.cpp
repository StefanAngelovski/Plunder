#include "SoupHttp.h"

#if defined(PLUNDER_PLATFORM_LINUX)
#include <libsoup/soup.h>

namespace SoupHttp {
namespace {

std::string trim(const std::string& s) {
    size_t a = s.find_first_not_of(" \t\r\n");
    if (a == std::string::npos) return "";
    return s.substr(a, s.find_last_not_of(" \t\r\n") - a + 1);
}

void addHeaderLine(const char* name, const char* value, gpointer out) {
    *static_cast<std::string*>(out) += std::string(name) + ": " + value + "\r\n";
}

}  // namespace

Http::Response Fetch(const Http::Request& r) {
    Http::Response out;
    const bool post = r.forcePost || !r.postData.empty();
    SoupMessage* msg = soup_message_new(post ? "POST" : "GET", r.url.c_str());
    if (!msg) { out.error = "bad url"; return out; }

    SoupSession* session = soup_session_new();
    if (!r.userAgent.empty()) soup_session_set_user_agent(session, r.userAgent.c_str());
    if (r.timeoutSeconds > 0) soup_session_set_timeout(session, (guint)r.timeoutSeconds);

    SoupMessageHeaders* headers = soup_message_get_request_headers(msg);
    for (const std::string& line : r.headers) {
        size_t colon = line.find(':');
        if (colon == std::string::npos) continue;
        soup_message_headers_append(headers, trim(line.substr(0, colon)).c_str(), trim(line.substr(colon + 1)).c_str());
    }
    if (post) {
        GBytes* body = g_bytes_new(r.postData.data(), r.postData.size());
        soup_message_set_request_body_from_bytes(msg, "application/x-www-form-urlencoded", body);
        g_bytes_unref(body);
    }

    GError* error = nullptr;
    GBytes* body = soup_session_send_and_read(session, msg, nullptr, &error);
    if (!body) {
        out.error = error ? error->message : "request failed";
        if (error) g_error_free(error);
    } else {
        out.status = (long)soup_message_get_status(msg);
        gsize size = 0;
        const char* data = static_cast<const char*>(g_bytes_get_data(body, &size));
        if (r.keepHeaders) soup_message_headers_foreach(soup_message_get_response_headers(msg), addHeaderLine, &out.headers);
        out.ok = !(r.failOnHttpError && out.status >= 400);
        if (out.ok) out.body.assign(data ? data : "", size);
        else out.error = "HTTP " + std::to_string(out.status);
        g_bytes_unref(body);
    }
    g_object_unref(msg);
    g_object_unref(session);
    return out;
}

}  // namespace SoupHttp
#endif   // PLUNDER_PLATFORM_LINUX
