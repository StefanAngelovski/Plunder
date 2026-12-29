#include "WebPages.h"

#include <cctype>

namespace WebPages {

const char* kBaseUrl = "https://stefanangelovski.github.io/Plunder/";
const char* kHostPassedJs = "document.title.length > 0 && document.title.indexOf('Just a moment') < 0";
const char* kVimmPassedJs = "document.getElementById('dl-form') !== null";

namespace {
std::string htmlEscape(const std::string& s) {
    std::string out;
    for (char c : s) {
        switch (c) {
            case '&': out += "&amp;"; break;
            case '<': out += "&lt;"; break;
            case '>': out += "&gt;"; break;
            case '"': out += "&quot;"; break;
            case '\'': out += "&#39;"; break;
            default: out += c;
        }
    }
    return out;
}

// Percent-encodes everything but unreserved characters (Uri.encode in the Android app).
std::string urlEncode(const std::string& s) {
    static const char* hex = "0123456789ABCDEF";
    std::string out;
    for (unsigned char c : s) {
        if (std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') out += (char)c;
        else { out += '%'; out += hex[c >> 4]; out += hex[c & 15]; }
    }
    return out;
}

std::string base64(const std::string& in) {
    static const char* t = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    size_t i = 0;
    for (; i + 2 < in.size(); i += 3) {
        const unsigned n = (unsigned char)in[i] << 16 | (unsigned char)in[i + 1] << 8 | (unsigned char)in[i + 2];
        out += t[n >> 18 & 63]; out += t[n >> 12 & 63]; out += t[n >> 6 & 63]; out += t[n & 63];
    }
    if (i + 1 == in.size()) {
        const unsigned n = (unsigned char)in[i] << 16;
        out += t[n >> 18 & 63]; out += t[n >> 12 & 63]; out += "==";
    } else if (i + 2 == in.size()) {
        const unsigned n = (unsigned char)in[i] << 16 | (unsigned char)in[i + 1] << 8;
        out += t[n >> 18 & 63]; out += t[n >> 12 & 63]; out += t[n >> 6 & 63]; out += '=';
    }
    return out;
}

std::string mimeFor(const std::string& name) {
    const size_t dot = name.find_last_of('.');
    const std::string ext = dot == std::string::npos ? "" : name.substr(dot + 1);
    if (ext == "ttf") return "font/ttf";
    if (ext == "otf") return "font/otf";
    if (ext == "woff2") return "font/woff2";
    if (ext == "png") return "image/png";
    return "application/octet-stream";
}

std::string replaceAll(std::string s, const std::string& from, const std::string& to) {
    for (size_t at = s.find(from); at != std::string::npos; at = s.find(from, at + to.size())) s.replace(at, from.size(), to);
    return s;
}
}  // namespace

std::string JsQuote(const std::string& s) {
    std::string out = "\"";
    for (size_t i = 0; i < s.size(); ++i) {
        const char c = s[i];
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            case '/': out += (i > 0 && s[i - 1] == '<') ? "\\/" : "/"; break;
            default: out += c;
        }
    }
    return out + "\"";
}

std::string TrailerPage(const std::string& url, const std::string& youtubeId, bool inline_) {
    const std::string fit = inline_ ? "cover" : "contain";
    std::string style = "<style>html,body{margin:0;width:100%;height:100%;overflow:hidden;background:#000}"
                        "iframe,video{position:fixed;left:0;top:0;width:100vw;height:100vh;border:0;display:block;"
                        "object-fit:" + fit + ";background:#000" + (inline_ ? ";pointer-events:none" : "") + "}" +
                        // On a card (any shape) the YouTube frame covers it, as object-fit:cover does a video.
                        (inline_ ? "iframe{left:50%;top:50%;width:max(100vw,177.78vh);height:max(100vh,56.25vw);transform:translate(-50%,-50%)}" : "") +
                        "</style>";
    const std::string playing = "window.webkit.messageHandlers.plunder.postMessage('playing')";
    std::string body;
    if (!youtubeId.empty()) {
        const std::string id = urlEncode(youtubeId);
        if (inline_) {
            body = "<iframe id=\"yt\" src=\"https://www.youtube.com/embed/" + id +
                   "?autoplay=1&mute=1&loop=1&playlist=" + id +
                   "&controls=0&disablekb=1&fs=0&modestbranding=1&playsinline=1&rel=0&enablejsapi=1\""
                   " allow=\"autoplay; encrypted-media\"></iframe>"
                   "<script>window.onYouTubeIframeAPIReady=function(){var p=new YT.Player('yt',{events:{"
                   "onReady:function(e){e.target.mute();e.target.playVideo();},"
                   "onStateChange:function(e){if(e.data!==1)return;if(!window.half){window.half=1;"
                   "if(e.target.getDuration()>0){e.target.seekTo(e.target.getDuration()/2,true);return;}}" + playing + ";}}});};</script>"
                   "<script src=\"https://www.youtube.com/iframe_api\"></script>";
        } else {
            body = "<iframe id=\"yt\" src=\"https://www.youtube.com/embed/" + id +
                   "?autoplay=1&playsinline=1&rel=0&enablejsapi=1\" allow=\"autoplay; encrypted-media; fullscreen\" allowfullscreen></iframe>"
                   "<script>var p=null;window.onYouTubeIframeAPIReady=function(){p=new YT.Player('yt',{events:{"
                   "onReady:function(e){e.target.playVideo();}}});};"
                   "window.togglePlay=function(){if(!p||!p.getPlayerState)return;"
                   "if(p.getPlayerState()===1)p.pauseVideo();else p.playVideo();};"
                   "window.toggleMute=function(){if(!p||!p.isMuted)return;if(p.isMuted())p.unMute();else p.mute();};</script>"
                   "<script src=\"https://www.youtube.com/iframe_api\"></script>";
        }
    } else if (url.find(".m3u8") != std::string::npos) {
        const std::string js = JsQuote(url);
        if (inline_) {
            body = "<video id=\"v\" muted loop autoplay playsinline></video>"
                   "<script src=\"https://cdn.jsdelivr.net/npm/hls.js@1/dist/hls.min.js\"></script>"
                   "<script>var v=document.getElementById('v'),u=" + js + ";v.muted=true;"
                   "v.addEventListener('loadedmetadata',function(){if(!v.half&&isFinite(v.duration)&&v.duration>0){v.half=1;v.currentTime=v.duration/2;}});"
                   "v.addEventListener('playing',function(){" + playing + ";});"
                   "if(window.Hls&&Hls.isSupported()){var h=new Hls({capLevelToPlayerSize:true});h.loadSource(u);h.attachMedia(v);"
                   "h.on(Hls.Events.MANIFEST_PARSED,function(){v.play();});}else{v.src=u;}</script>";
        } else {
            body = "<video id=\"v\" controls controlslist=\"nofullscreen\" autoplay playsinline></video>"
                   "<script src=\"https://cdn.jsdelivr.net/npm/hls.js@1/dist/hls.min.js\"></script>"
                   "<script>var v=document.getElementById('v'),u=" + js + ";"
                   "if(window.Hls&&Hls.isSupported()){var h=new Hls({abrEwmaDefaultEstimate:12e6,abrEwmaDefaultEstimateMax:12e6,"
                   "capLevelToPlayerSize:false});h.loadSource(u);h.attachMedia(v);"
                   "h.on(Hls.Events.MANIFEST_PARSED,function(){var top=h.levels.length-1;h.startLevel=top;h.nextLevel=top;v.play();});}"
                   "else{v.src=u;}</script>";
        }
    } else if (inline_) {
        body = "<video id=\"v\" src=\"" + htmlEscape(url) + "\" muted loop autoplay playsinline></video>"
               "<script>var v=document.getElementById('v');v.muted=true;"
               "v.addEventListener('loadedmetadata',function(){if(!v.half&&isFinite(v.duration)&&v.duration>0){v.half=1;v.currentTime=v.duration/2;}});"
               "v.addEventListener('playing',function(){" + playing + ";});</script>";
    } else {
        body = "<video src=\"" + htmlEscape(url) + "\" controls controlslist=\"nofullscreen\" autoplay playsinline></video>";
    }
    if (!inline_ && body.find("window.togglePlay") == std::string::npos)
        body += "<script>window.togglePlay=function(){var v=document.querySelector('video');"
                "if(v){if(v.paused)v.play();else v.pause();}};"
                "window.toggleMute=function(){var v=document.querySelector('video');if(v)v.muted=!v.muted;};</script>";
    return "<!DOCTYPE html><html><head><meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">" + style +
           "</head><body>" + body + "</body></html>";
}

std::string StagePage(const std::string& templateHtml, const std::string& configJson,
                      const std::map<std::string, std::string>& localFiles) {
    std::string page = replaceAll(templateHtml, "__CONFIG__", configJson);
    for (const auto& [name, data] : localFiles)
        page = replaceAll(page, "local/" + name, "data:" + mimeFor(name) + ";base64," + base64(data));
    return page;
}

std::string JoinCookies(const std::vector<std::pair<std::string, std::string>>& nameValues) {
    std::string out;
    for (const auto& [name, value] : nameValues) {
        if (!out.empty()) out += "; ";
        out += name + "=" + value;
    }
    return out;
}

}  // namespace WebPages
