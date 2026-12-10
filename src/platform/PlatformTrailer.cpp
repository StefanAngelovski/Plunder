// Trailers: Android plays them in a web view over the app (PlunderActivity.playTrailer).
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

}  // namespace Platform

#else

namespace Platform {
bool CanPlayTrailers() { return false; }
void PlayTrailer(const std::string&, const std::string&) {}
}  // namespace Platform

#endif
