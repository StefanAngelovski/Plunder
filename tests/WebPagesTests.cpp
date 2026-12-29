// The Linux browser's pages (src/platform/WebPages.h): the same documents the Android app builds.
#include <cstdio>
#include <map>
#include <string>
#include "../src/platform/WebPages.h"

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { std::printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); ++failures; } } while (0)
static bool has(const std::string& s, const std::string& part) { return s.find(part) != std::string::npos; }

int main() {
    using namespace WebPages;
    // Full-screen YouTube trailer: autoplay, the IFrame API, and the controller's play / pause.
    const std::string yt = TrailerPage("", "AbC123", false);
    CHECK(has(yt, "https://www.youtube.com/embed/AbC123?autoplay=1"));
    CHECK(has(yt, "window.togglePlay"));
    CHECK(has(yt, "window.toggleMute"));
    CHECK(!has(yt, "mute=1"));
    // Inline (card) YouTube trailer: muted, looping, and it says when it plays.
    const std::string ytIn = TrailerPage("", "AbC123", true);
    CHECK(has(ytIn, "mute=1&loop=1&playlist=AbC123"));
    CHECK(has(ytIn, "window.webkit.messageHandlers.plunder.postMessage('playing')"));
    // A YouTube embed letterboxes inside its frame, so on a card of any shape the frame itself
    // covers the card (16:9, the larger of the two fits, centred): the card crops it, nothing squeezes.
    CHECK(has(ytIn, "iframe{left:50%;top:50%;width:max(100vw,177.78vh);height:max(100vh,56.25vw);transform:translate(-50%,-50%)}"));
    CHECK(!has(yt, "177.78vh"));   // the full trailer fits the window whole
    // Steam's HLS trailers go through hls.js; a plain file is escaped into the src attribute.
    CHECK(has(TrailerPage("https://x/a.m3u8", "", false), "hls.min.js"));
    const std::string mp4 = TrailerPage("https://x/a\".mp4", "", false);
    CHECK(has(mp4, "src=\"https://x/a&quot;.mp4\""));
    CHECK(!has(mp4, "a\".mp4"));
    // The download screen: config in, fonts inlined as data: URIs.
    const std::string tpl = "<style>src: url(local/Font.ttf);</style><script>var C = __CONFIG__;</script>";
    const std::string stage = StagePage(tpl, "{\"a\":1}", {{"Font.ttf", "abc"}});
    CHECK(has(stage, "var C = {\"a\":1};"));
    CHECK(has(stage, "url(data:font/ttf;base64,YWJj)"));
    CHECK(!has(stage, "local/"));
    // Cookies and JS strings.
    CHECK(JoinCookies({{"a", "1"}, {"b", "2"}}) == "a=1; b=2");
    CHECK(JoinCookies({}) == "");
    CHECK(JsQuote("it's \"x\"\n</script>") == "\"it's \\\"x\\\"\\n<\\/script>\"");
    // Card trailers start halfway through (the opening is mostly logos); full trailers from the start.
    CHECK(has(TrailerPage("", "AbC123", true), "getDuration()/2"));
    CHECK(has(TrailerPage("https://x/a.m3u8", "", true), "v.duration/2"));
    CHECK(has(TrailerPage("https://x/a.mp4", "", true), "v.duration/2"));
    CHECK(!has(TrailerPage("", "AbC123", false), "getDuration()/2"));
    CHECK(!has(TrailerPage("https://x/a.m3u8", "", false), "duration/2"));
    CHECK(!has(TrailerPage("https://x/a.mp4", "", false), "duration/2"));

    // The pages and checks Android uses, verbatim.
    CHECK(std::string(kBaseUrl) == "https://stefanangelovski.github.io/Plunder/");
    CHECK(std::string(kHostPassedJs) == "document.title.length > 0 && document.title.indexOf('Just a moment') < 0");
    CHECK(std::string(kVimmPassedJs) == "document.getElementById('dl-form') !== null");

    if (failures == 0) std::printf("web pages tests passed\n");
    return failures ? 1 : 0;
}
