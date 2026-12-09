#include "Blacklist.h"

#include <algorithm>
#include <atomic>
#include <fstream>
#include <map>
#include <mutex>
#include <regex>
#include <set>

namespace Blacklist {

namespace {
const char* kPath = "res/blacklist.txt";   // relative to the app folder (cwd)

struct Lists {
    std::set<std::string> all;
    std::map<std::string, std::set<std::string>> bySite;
    std::map<std::string, std::set<std::string>> androidOnly;   // not in `all`: Hexrom never checks them
};

std::string trim(const std::string& s) {
    size_t b = s.find_first_not_of(" \t\r\n"), e = s.find_last_not_of(" \t\r\n");
    return b == std::string::npos ? "" : s.substr(b, e - b + 1);
}

const Lists& lists() {
    static Lists l;
    static std::once_flag once;
    std::call_once(once, [] {
        std::ifstream in(kPath);
        std::string line, section;
        bool androidSection = false;
        auto endsWith = [](const std::string& h, const std::string& suffix) {
            return h.size() > suffix.size() && h.compare(h.size() - suffix.size(), suffix.size(), suffix) == 0;
        };
        while (std::getline(in, line)) {
            std::string t = trim(line);
            // Section headers look like "# Hexrom unsupported consoles" or
            // "# Internet Archive Android-only consoles".
            if (t.rfind("#", 0) == 0) {
                std::string h = trim(t.substr(1));
                for (const std::string suffix : {" unsupported consoles", " Android-only consoles"})
                    if (endsWith(h, suffix)) {
                        section = h.substr(0, h.size() - suffix.size());
                        androidSection = suffix == " Android-only consoles";
                    }
                continue;
            }
            t = trim(t.substr(0, t.find('#')));
            if (t.empty()) continue;
            std::string n = Normalize(t);
            if (androidSection) {
                if (!section.empty()) l.androidOnly[section].insert(n);
                continue;
            }
            l.all.insert(n);
            if (!section.empty()) l.bySite[section].insert(n);
        }
    });
    return l;
}
}  // namespace

std::string Normalize(const std::string& name) {
    std::string s = name;
    s = std::regex_replace(s, std::regex(R"(\s*\([^\)]*\))"), "");
    s = std::regex_replace(s, std::regex(R"(\s*\[[^\]]*\])"), "");
    s = std::regex_replace(s, std::regex(R"(ROMs?|ISO|&amp;|&|\s{2,})", std::regex_constants::icase), " ");
    s = std::regex_replace(s, std::regex(R"(^\s+|\s+$)"), "");
    std::transform(s.begin(), s.end(), s.begin(), ::tolower);
    s = std::regex_replace(s, std::regex(R"(\s{2,})"), " ");
    return s;
}

namespace {
std::atomic<bool> g_enabled{true};
std::atomic<bool> g_android{false};
}

void SetEnabled(bool enabled) { g_enabled = enabled; }
bool Enabled() { return g_enabled; }

void SetAndroidOnlyShown(bool shown) { g_android = shown; }
bool AndroidOnlyShown() { return g_android; }

bool AndroidOnly(const std::string& site, const std::string& consoleLabel) {
    const Lists& l = lists();
    auto it = l.androidOnly.find(site);
    return it != l.androidOnly.end() && it->second.count(Normalize(consoleLabel)) > 0;
}

bool Hides(const std::string& site, const std::string& consoleLabel) {
    if (!g_android && AndroidOnly(site, consoleLabel)) return true;
    return Contains(site, consoleLabel, site == "Hexrom");
}

bool Contains(const std::string& site, const std::string& consoleLabel, bool wholeFile) {
    if (!g_enabled) return false;
    const Lists& l = lists();
    std::string n = Normalize(consoleLabel);
    if (wholeFile) return l.all.count(n) > 0;
    auto it = l.bySite.find(site);
    return it != l.bySite.end() && it->second.count(n) > 0;
}

}  // namespace Blacklist
