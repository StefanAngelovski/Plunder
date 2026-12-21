// The native text box over a field being typed into (Android's EditText: PlunderActivity.showTextField).
// Elsewhere Plunder's own drawn field types (OnscreenKeyboard), and these do nothing.
#include "Platform.h"
#include <SDL2/SDL.h>
#include <atomic>
#include <mutex>
#if defined(PLUNDER_PLATFORM_ANDROID)
#include <SDL2/SDL_system.h>
#include <jni.h>
#endif

namespace Platform {
namespace {
std::atomic<unsigned> g_event{0};
std::mutex g_mutex;
std::string g_text;   // the box's latest text (TakeNativeText)

#if defined(PLUNDER_PLATFORM_ANDROID)
// UTF-8 to a Java string through UTF-16 (NewStringUTF wants "modified UTF-8": emoji would abort).
jstring javaString(JNIEnv* env, const std::string& s) {
    std::basic_string<jchar> u;
    for (size_t i = 0; i < s.size();) {
        const unsigned char b = s[i];
        unsigned cp = b, extra = 0;
        if (b >= 0xF0) { cp = b & 0x07; extra = 3; }
        else if (b >= 0xE0) { cp = b & 0x0F; extra = 2; }
        else if (b >= 0xC0) { cp = b & 0x1F; extra = 1; }
        ++i;
        for (unsigned k = 0; k < extra && i < s.size(); ++k, ++i) cp = (cp << 6) | (s[i] & 0x3F);
        if (cp >= 0x10000) { cp -= 0x10000; u += (jchar)(0xD800 + (cp >> 10)); u += (jchar)(0xDC00 + (cp & 0x3FF)); }
        else u += (jchar)cp;
    }
    return env->NewString(u.data(), (jsize)u.size());
}

template <typename F>
void callStatic(const char* name, const char* sig, F f) {
    JNIEnv* env = (JNIEnv*)SDL_AndroidGetJNIEnv();
    jobject activity = (jobject)SDL_AndroidGetActivity();
    if (!env || !activity) return;
    jclass cls = env->GetObjectClass(activity);
    if (jmethodID id = env->GetStaticMethodID(cls, name, sig)) f(env, cls, id);
    if (env->ExceptionCheck()) env->ExceptionClear();
    env->DeleteLocalRef(cls);
    env->DeleteLocalRef(activity);
}
#endif

void push(int code) {
    const unsigned type = g_event.load();
    if (!type) return;
    SDL_Event ev;
    SDL_zero(ev);
    ev.type = type;
    ev.user.code = code;
    SDL_PushEvent(&ev);   // safe from any thread (the box's edits arrive on Android's UI thread)
}
}  // namespace

unsigned NativeTextEvent() { return g_event.load(); }

std::string TakeNativeText() {
    std::lock_guard<std::mutex> lock(g_mutex);
    return g_text;
}

#if defined(PLUNDER_PLATFORM_ANDROID)
bool HasNativeTextField() { return true; }

void ShowNativeTextField(int x, int y, int w, int h, const std::string& text, bool setText, int textPx, unsigned textArgb,
                         unsigned accentArgb, const std::string& hint, unsigned hintArgb) {
    // Two reserved, the second used: the first registration returns SDL_USEREVENT itself, which
    // MenuApplication already uses for its own messages (codes 1, 2 = consoles / games loaded),
    // so the box's edits were taken for those and dropped.
    if (!g_event.load()) {
        const Uint32 base = SDL_RegisterEvents(2);
        if (base != (Uint32)-1) g_event = base + 1;
    }
    callStatic("showTextField", "(IIIILjava/lang/String;ZIIILjava/lang/String;I)V", [&](JNIEnv* env, jclass cls, jmethodID id) {
        jstring t = javaString(env, text), hs = javaString(env, hint);
        env->CallStaticVoidMethod(cls, id, (jint)x, (jint)y, (jint)w, (jint)h, t, (jboolean)setText, (jint)textPx,
                                  (jint)textArgb, (jint)accentArgb, hs, (jint)hintArgb);
        env->DeleteLocalRef(t);
        env->DeleteLocalRef(hs);
    });
}

void FocusNativeTextField() {
    callStatic("focusTextField", "()V", [](JNIEnv* env, jclass cls, jmethodID id) { env->CallStaticVoidMethod(cls, id); });
}

void HideNativeTextField() {
    callStatic("hideTextField", "()V", [](JNIEnv* env, jclass cls, jmethodID id) { env->CallStaticVoidMethod(cls, id); });
}
#else
bool HasNativeTextField() { return false; }
void ShowNativeTextField(int, int, int, int, const std::string&, bool, int, unsigned, unsigned, const std::string&, unsigned) {}
void FocusNativeTextField() {}
void HideNativeTextField() {}
#endif

}  // namespace Platform

#if defined(PLUNDER_PLATFORM_ANDROID)
extern "C" JNIEXPORT void JNICALL Java_io_github_stefanangelovski_plunder_PlunderActivity_nativeTextChanged(JNIEnv* env, jclass,
                                                                                                         jstring text) {
    // UTF-16 to UTF-8 by hand: GetStringUTFChars gives "modified UTF-8", which splits emoji in two.
    std::string out;
    if (text) {
        const jsize n = env->GetStringLength(text);
        const jchar* c = env->GetStringChars(text, nullptr);
        for (jsize i = 0; c && i < n; ++i) {
            unsigned cp = c[i];
            if (cp >= 0xD800 && cp < 0xDC00 && i + 1 < n && c[i + 1] >= 0xDC00 && c[i + 1] < 0xE000)
                cp = 0x10000 + ((cp - 0xD800) << 10) + (c[++i] - 0xDC00);
            if (cp < 0x80) out += (char)cp;
            else if (cp < 0x800) { out += (char)(0xC0 | (cp >> 6)); out += (char)(0x80 | (cp & 0x3F)); }
            else if (cp < 0x10000) { out += (char)(0xE0 | (cp >> 12)); out += (char)(0x80 | ((cp >> 6) & 0x3F)); out += (char)(0x80 | (cp & 0x3F)); }
            else { out += (char)(0xF0 | (cp >> 18)); out += (char)(0x80 | ((cp >> 12) & 0x3F)); out += (char)(0x80 | ((cp >> 6) & 0x3F)); out += (char)(0x80 | (cp & 0x3F)); }
        }
        if (c) env->ReleaseStringChars(text, c);
    }
    {
        std::lock_guard<std::mutex> lock(Platform::g_mutex);
        Platform::g_text = std::move(out);
    }
    Platform::push(Platform::kNativeTextChanged);
}

extern "C" JNIEXPORT void JNICALL Java_io_github_stefanangelovski_plunder_PlunderActivity_nativeTextDone(JNIEnv*, jclass) {
    Platform::push(Platform::kNativeTextDone);
}
#endif
