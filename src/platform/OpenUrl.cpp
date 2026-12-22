// Platform::CanOpenUrl / OpenUrl: the browser, through SDL (Android: an intent; Linux: xdg-open,
// or the Flatpak portal; Windows: the shell). The handhelds have no browser.
#include "Platform.h"

#include <SDL2/SDL.h>

namespace Platform {

#if (defined(PLUNDER_PLATFORM_ANDROID) || defined(PLUNDER_PLATFORM_LINUX) || defined(PLUNDER_PLATFORM_WINDOWS)) && \
    SDL_VERSION_ATLEAST(2, 0, 14)
bool CanOpenUrl() { return true; }
bool OpenUrl(const std::string& url) { return SDL_OpenURL(url.c_str()) == 0; }
#else
bool CanOpenUrl() { return false; }
bool OpenUrl(const std::string&) { return false; }
#endif

}  // namespace Platform
