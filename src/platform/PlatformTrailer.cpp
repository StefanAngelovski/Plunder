// Trailers (and the device queries IsTv / HasBuiltInGamepad): Android plays them in a web view over the app (PlunderActivity.playTrailer).
// Linux and Windows play them in their built-in browsers (LinuxWeb, WinWeb).
#include "WinWeb.h"
#include "Platform.h"
#if defined(PLUNDER_PLATFORM_WINDOWS)
#include "WebPages.h"
#endif
#if defined(PLUNDER_PLATFORM_LINUX)
#include <cstdlib>
#include <fstream>
#include <SDL2/SDL.h>
#include <map>
#include "Desktop.h"
#include "LinuxWeb.h"
#include "WebPages.h"
#endif

#if defined(PLUNDER_PLATFORM_ANDROID)
#include <SDL2/SDL_system.h>
#include <jni.h>

namespace Platform {

void AttachWindow(SDL_Window*) {}
void PumpWeb() {}
bool WebTakesEvent(const SDL_Event&) { return false; }

bool CanPlayTrailers() { return true; }

void PlayTrailer(const std::string& url, const std::string& youtubeId) {
    JNIEnv* env = (JNIEnv*)SDL_AndroidGetJNIEnv();
    jobject activity = (jobject)SDL_AndroidGetActivity();
    if (!env || !activity) return;
    jclass cls = env->GetObjectClass(activity);
    jmethodID id = env->GetStaticMethodID(cls, "playTrailer", "(Ljava/lang/String;Ljava/lang/String;)Z");
    if (id) {
        jstring a = env->NewStringUTF(url.c_str()), b = env->NewStringUTF(youtubeId.c_str());
        env->CallStaticBooleanMethod(cls, id, a, b);
        env->DeleteLocalRef(a);
        env->DeleteLocalRef(b);
    }
    if (env->ExceptionCheck()) env->ExceptionClear();
    env->DeleteLocalRef(cls);
    env->DeleteLocalRef(activity);
}

namespace {
// Calls a static method of the activity: f(env, cls, method id), with local refs cleaned up.
template <typename F>
bool callStatic(const char* name, const char* sig, F f) {
    JNIEnv* env = (JNIEnv*)SDL_AndroidGetJNIEnv();
    jobject activity = (jobject)SDL_AndroidGetActivity();
    if (!env || !activity) return false;
    jclass cls = env->GetObjectClass(activity);
    jmethodID id = env->GetStaticMethodID(cls, name, sig);
    bool ok = false;
    if (id) ok = f(env, cls, id);
    if (env->ExceptionCheck()) { env->ExceptionClear(); ok = false; }
    env->DeleteLocalRef(cls);
    env->DeleteLocalRef(activity);
    return ok;
}
}  // namespace

bool CanPlayInlineTrailers() { return true; }

void ShowInlineTrailer(int x, int y, int w, int h, int radiusPx, const std::string& url, const std::string& youtubeId) {
    callStatic("showInlineTrailer", "(IIIIILjava/lang/String;Ljava/lang/String;)V", [&](JNIEnv* env, jclass cls, jmethodID id) {
        jstring a = env->NewStringUTF(url.c_str()), b = env->NewStringUTF(youtubeId.c_str());
        env->CallStaticVoidMethod(cls, id, (jint)x, (jint)y, (jint)w, (jint)h, (jint)radiusPx, a, b);
        env->DeleteLocalRef(a);
        env->DeleteLocalRef(b);
        return true;
    });
}

void HideInlineTrailer() {
    callStatic("hideInlineTrailer", "()V", [](JNIEnv* env, jclass cls, jmethodID id) {
        env->CallStaticVoidMethod(cls, id);
        return true;
    });
}

bool ShowDownloadStage(const std::string& configJson) {
    return callStatic("showDownloadStage", "(Ljava/lang/String;)Z", [&](JNIEnv* env, jclass cls, jmethodID id) {
        jstring c = env->NewStringUTF(configJson.c_str());
        const bool ok = env->CallStaticBooleanMethod(cls, id, c);
        env->DeleteLocalRef(c);
        return ok;
    });
}

void UpdateDownloadStage(const std::string& state, float progress, const std::string& line) {
    callStatic("updateDownloadStage", "(Ljava/lang/String;FLjava/lang/String;)V", [&](JNIEnv* env, jclass cls, jmethodID id) {
        jstring a = env->NewStringUTF(state.c_str()), b = env->NewStringUTF(line.c_str());
        env->CallStaticVoidMethod(cls, id, a, (jfloat)progress, b);
        env->DeleteLocalRef(a);
        env->DeleteLocalRef(b);
        return true;
    });
}

bool DownloadStageOpen() {
    return callStatic("downloadStageOpen", "()Z", [](JNIEnv* env, jclass cls, jmethodID id) {
        return (bool)env->CallStaticBooleanMethod(cls, id);
    });
}

bool IsTv() {
    return callStatic("isTv", "()Z", [](JNIEnv* env, jclass cls, jmethodID id) {
        return (bool)env->CallStaticBooleanMethod(cls, id);
    });
}

bool HasBuiltInGamepad() {
    return callStatic("hasBuiltInGamepad", "()Z", [](JNIEnv* env, jclass cls, jmethodID id) {
        return (bool)env->CallStaticBooleanMethod(cls, id);
    });
}

void SetRotation(ui::Rotation rotation) {
    const jint mode = rotation == ui::Rotation::Landscape ? 1 : rotation == ui::Rotation::Portrait ? 2 : 0;
    callStatic("setOrientation", "(I)V", [&](JNIEnv* env, jclass cls, jmethodID id) {
        env->CallStaticVoidMethod(cls, id, mode);
        return true;
    });
}

void SetEdgeGestureExclusion(float pxPerUnit) {
    callStatic("setEdgeExclusion", "(F)V", [&](JNIEnv* env, jclass cls, jmethodID id) {
        env->CallStaticVoidMethod(cls, id, (jfloat)pxPerUnit);
        return true;
    });
}

}  // namespace Platform

#else

namespace Platform {
#if defined(PLUNDER_PLATFORM_LINUX)
// The built-in browser (LinuxWeb) plays them, with the pages Android uses (WebPages).
void AttachWindow(SDL_Window* window) { LinuxWeb::Attach(window); }
void PumpWeb() { LinuxWeb::Pump(); }
bool WebTakesEvent(const SDL_Event& e) { return LinuxWeb::HandleEvent(e); }

bool CanPlayTrailers() { return LinuxWeb::Available(); }
void PlayTrailer(const std::string& url, const std::string& youtubeId) {
    LinuxWeb::OpenHtml(WebPages::TrailerPage(url, youtubeId, false), WebPointer::Mode::Trailer, nullptr);
}
bool CanPlayInlineTrailers() { return LinuxWeb::Available(); }
void ShowInlineTrailer(int x, int y, int w, int h, int radiusPx, const std::string& url, const std::string& youtubeId) {
    LinuxWeb::ShowInline(x, y, w, h, radiusPx, WebPages::TrailerPage(url, youtubeId, true));
}
void HideInlineTrailer() { LinuxWeb::HideInline(); }

namespace {
bool g_stageOpen = false;
std::string readFile(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}
}  // namespace
// The download screen: res/download-stage.html with its fonts inlined (Init chdir'd to AppDir).
bool ShowDownloadStage(const std::string& configJson) {
    if (!LinuxWeb::Available()) return false;
    const std::string page = readFile("res/download-stage.html");
    if (page.empty()) return false;
    std::map<std::string, std::string> fonts;
    for (const char* name : {"PlusJakartaSans-Regular.ttf", "PlusJakartaSans-Medium.ttf", "PlusJakartaSans-SemiBold.ttf",
                             "PlusJakartaSans-Bold.ttf", "PlusJakartaSans-ExtraBold.ttf", "MaterialIconsRound-Regular.otf"})
        fonts[name] = readFile(std::string("res/") + name);
    g_stageOpen = true;
    LinuxWeb::OpenHtml(WebPages::StagePage(page, configJson, fonts), WebPointer::Mode::Stage, [] { g_stageOpen = false; });
    return true;
}
void UpdateDownloadStage(const std::string& state, float progress, const std::string& line) {
    if (!g_stageOpen) return;
    LinuxWeb::RunJs("update(" + WebPages::JsQuote(state) + "," + std::to_string(progress) + "," + WebPages::JsQuote(line) + ")");
}
bool DownloadStageOpen() { return g_stageOpen; }
#else
#if defined(PLUNDER_PLATFORM_WINDOWS)
// The built-in browser (WinWeb): the checks (Platform.cpp) and the trailers, with Linux's pages.
void AttachWindow(SDL_Window* window) { WinWeb::Attach(window); }
void PumpWeb() { WinWeb::Pump(); }
bool WebTakesEvent(const SDL_Event& e) { return WinWeb::HandleEvent(e); }
bool CanPlayTrailers() { return WinWeb::Available(); }
void PlayTrailer(const std::string& url, const std::string& youtubeId) {
    WinWeb::OpenTrailer(WebPages::TrailerPage(url, youtubeId, false));
}
bool CanPlayInlineTrailers() { return WinWeb::Available(); }
void ShowInlineTrailer(int x, int y, int w, int h, int radiusPx, const std::string& url, const std::string& youtubeId) {
    WinWeb::ShowInline(x, y, w, h, radiusPx, WebPages::TrailerPage(url, youtubeId, true));
}
void HideInlineTrailer() { WinWeb::HideInline(); }
#else
void AttachWindow(SDL_Window*) {}
void PumpWeb() {}
bool WebTakesEvent(const SDL_Event&) { return false; }
bool CanPlayTrailers() { return false; }
void PlayTrailer(const std::string&, const std::string&) {}
bool CanPlayInlineTrailers() { return false; }
void ShowInlineTrailer(int, int, int, int, int, const std::string&, const std::string&) {}
void HideInlineTrailer() {}
#endif
bool ShowDownloadStage(const std::string&) { return false; }
void UpdateDownloadStage(const std::string&, float, const std::string&) {}
bool DownloadStageOpen() { return false; }
#endif
bool IsTv() { return false; }
#if defined(PLUNDER_PLATFORM_LINUX)
// A Linux desktop has none, unless it is a Steam Deck.
bool HasBuiltInGamepad() {
    static const bool deck = [] {
        std::string product;
        std::getline(std::ifstream("/sys/devices/virtual/dmi/id/product_name"), product);
        return Desktop::IsSteamDeck(product, std::getenv("SteamDeck"));
    }();
    return deck;
}
#elif defined(PLUNDER_PLATFORM_WINDOWS)
bool HasBuiltInGamepad() { return false; }   // a PC
#else
// The other non-Android builds are handhelds: Trimui (the default build, no macro in
// Platform.cpp's #else branch) or Knulli.
bool HasBuiltInGamepad() { return true; }
#endif
void SetRotation(ui::Rotation) {}
void SetEdgeGestureExclusion(float) {}
}  // namespace Platform

#endif
