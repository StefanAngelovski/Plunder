#pragma once
#include <map>
#include <string>
#include <utility>
#include <vector>

// The documents the Linux browser (LinuxWeb) shows, built the way the Android app builds them
// (PlunderActivity.java): trailers, the download screen, and the tests for a passed check. Pure.
namespace WebPages {

// Base URL the trailer and download pages are loaded with (YouTube wants a real origin).
extern const char* kBaseUrl;
// True once the file host's Cloudflare check is passed (the page has its own title).
extern const char* kHostPassedJs;
// True once Vimm's check is passed (the game page with its download form).
extern const char* kVimmPassedJs;

// A trailer page: YouTube's embed player when youtubeId is set, else hls.js for an .m3u8 url,
// else a <video> of the file. Full (inline_ false): sound, controls; defines window.togglePlay and
// window.toggleMute for the controller. Inline (a game card): muted, looping, no input, and it
// posts 'playing' to the "plunder" message handler once the video runs.
std::string TrailerPage(const std::string& url, const std::string& youtubeId, bool inline_);

// The download screen (res/download-stage.html): __CONFIG__ replaced by configJson and every
// "local/<name>" replaced by a data: URI of localFiles[name] (the fonts; WebKitGTK can't serve
// them from res/ the way Android intercepts the request).
std::string StagePage(const std::string& templateHtml, const std::string& configJson,
                      const std::map<std::string, std::string>& localFiles);

// "name=value; name=value" (a Cookie header), from the page's cookies.
std::string JoinCookies(const std::vector<std::pair<std::string, std::string>>& nameValues);

// A JavaScript string literal of s (quotes, backslashes, newlines and "</" escaped).
std::string JsQuote(const std::string& s);

}  // namespace WebPages
