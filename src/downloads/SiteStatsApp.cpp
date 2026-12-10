// The app's site speeds, kept next to the queue's state. Not in the unit tests.
#include "SiteStats.h"

#include "../platform/Platform.h"

namespace Downloads {

SiteStats& AppSiteStats() {
    static SiteStats stats(Platform::AppPath("site_stats.json"));
    return stats;
}

}  // namespace Downloads
