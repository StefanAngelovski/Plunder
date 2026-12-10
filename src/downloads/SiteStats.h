#pragma once
#include <map>
#include <mutex>
#include <string>

namespace Downloads {

// How downloads from each ROM site went on this device: a smoothed speed and
// success / failure counts. Picks the best source for a game (Sources::Rank).
class SiteStats {
public:
    explicit SiteStats(std::string path);   // "" = not saved
    // A finished download (bytes per second over its transfer) or a failed one.
    void Record(const std::string& site, double bytesPerSecond, bool ok);
    bool Known(const std::string& site) const;     // any finished download yet
    double Speed(const std::string& site) const;   // bytes per second; 0 = unknown
    int Successes(const std::string& site) const;
    int Failures(const std::string& site) const;

private:
    struct Site { double speed = 0; int ok = 0, failed = 0; };
    void save() const;
    std::string path_;
    mutable std::mutex m_;
    std::map<std::string, Site> sites_;
};

// The app's stats (Platform::AppPath("site_stats.json")); see SiteStatsApp.cpp.
SiteStats& AppSiteStats();

}  // namespace Downloads
