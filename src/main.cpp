#include "app/menuApp/include/MenuApplication.h"
#include "platform/Platform.h"
#include <SDL2/SDL.h>   // on Android, SDL renames main() to SDL_main
#include <sys/stat.h>
#include <cstdlib>
#include <iostream>
#include <sys/wait.h>
#include <unistd.h>

int main(int argc, char* argv[]) {
    (void)argc; (void)argv;
    Platform::Init();
    {
        MenuApplication app;   // torn down (windows, fonts, audio) at the end of this block
        if (!app.initialize()) return 1;
        app.run();
    }
    Platform::Quit();
    return 0;
}
