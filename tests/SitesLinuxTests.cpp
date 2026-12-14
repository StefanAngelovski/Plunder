// The sites the Linux build lists (src/scraper/Sites.cpp, built with PLUNDER_PLATFORM_LINUX):
// FitGirl too, since its file host's check is passed in the built-in browser.
#include <algorithm>
#include <cstdio>
#include "../src/scraper/Sites.h"

int main() {
    const std::vector<std::string> ids = Sites::Ids();
    const bool fitgirl = std::find(ids.begin(), ids.end(), "FitGirl") != ids.end();
    if (!fitgirl) { std::printf("  FAIL FitGirl not listed on Linux\n"); return 1; }
    std::printf("sites linux tests passed\n");
    return 0;
}
