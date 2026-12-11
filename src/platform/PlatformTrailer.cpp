// Trailers (and the device queries IsTv / HasBuiltInGamepad): Android plays them in a web view over the app (PlunderActivity.playTrailer).
// Elsewhere there's no video playback.
#include "Platform.h"

#if defined(PLUNDER_PLATFORM_ANDROID)
#include <SDL2/SDL_system.h>
#include <jni.h>

namespace Platform {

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

}  // namespace Platform

#else

namespace Platform {
bool CanPlayTrailers() { return false; }
void PlayTrailer(const std::string&, const std::string&) {}
bool ShowDownloadStage(const std::string&) { return false; }
void UpdateDownloadStage(const std::string&, float, const std::string&) {}
bool DownloadStageOpen() { return false; }
bool IsTv() { return false; }
// Trimui and Knulli are handhelds (aarch64); a desktop build has none.
bool HasBuiltInGamepad() {
#if defined(__aarch64__) || defined(PLUNDER_PLATFORM_KNULLI)
    return true;
#else
    return false;
#endif
}
}  // namespace Platform

#endif
