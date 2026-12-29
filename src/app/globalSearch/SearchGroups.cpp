#include "SearchGroups.h"

#include <algorithm>
#include <cctype>
#include <sstream>
#include <map>

#include "../../ui/LayoutMath.h"

namespace SearchGroups {

namespace {
const char* const kDot = " \xC2\xB7 ";

std::string withCommas(size_t n) {
    std::string s = std::to_string(n);
    for (int i = (int)s.size() - 3; i > 0; i -= 3) s.insert((size_t)i, ",");
    return s;
}

std::string plural(size_t n, const char* one, const char* many) { return withCommas(n) + " " + (n == 1 ? one : many); }
}  // namespace

const char* const kOther = "Other";

std::string ConsoleOf(const ListItem& item) {
    if (!item.consoleName.empty()) return item.consoleName;
    if (!item.console.empty()) return item.console;
    return kOther;
}

std::vector<ConsoleGroup> GroupByConsole(const std::vector<ListItem>& items) {
    std::map<std::string, int> counts;
    for (const ListItem& it : items) ++counts[ConsoleOf(it)];
    std::vector<ConsoleGroup> groups;
    for (const auto& kv : counts) groups.push_back({kv.first, kv.second});
    std::stable_sort(groups.begin(), groups.end(), [](const ConsoleGroup& a, const ConsoleGroup& b) {
        const bool ao = a.name == kOther, bo = b.name == kOther;
        if (ao != bo) return bo;            // Other last
        if (a.count != b.count) return a.count > b.count;
        return a.name < b.name;
    });
    return groups;
}

std::vector<Chip> Chips(const std::vector<ConsoleGroup>& groups, const std::string& selected) {
    std::vector<Chip> chips = {{"", "All consoles"}};
    bool found = selected.empty();
    for (const ConsoleGroup& g : groups) {
        chips.push_back({g.name, g.name + kDot + std::to_string(g.count)});
        if (g.name == selected) found = true;
    }
    if (!found) chips.push_back({selected, selected + kDot + "0"});
    return chips;
}

int ChipIndex(const std::vector<Chip>& chips, const std::string& selected) {
    for (size_t i = 0; i < chips.size(); ++i)
        if (chips[i].console == selected) return (int)i;
    return 0;
}

std::vector<ListItem> OfConsole(const std::vector<ListItem>& items, const std::string& console) {
    if (console.empty()) return items;
    std::vector<ListItem> out;
    for (const ListItem& it : items)
        if (ConsoleOf(it) == console) out.push_back(it);
    return out;
}

int RefocusIndex(const std::vector<ListItem>& before, int focused, const std::vector<ListItem>& after) {
    if (focused < 0 || focused >= (int)before.size()) return 0;
    const ListItem& was = before[(size_t)focused];
    for (size_t i = 0; i < after.size(); ++i)
        if (after[i].site == was.site && after[i].downloadUrl == was.downloadUrl) return (int)i;
    return 0;
}

std::string SitesText(const ListItem& item) {
    return item.siteCount > 1 ? "On " + std::to_string(item.siteCount) + " sites" : item.site;
}

std::string RowSub(const ListItem& item, bool withDetails) {
    std::string s = ConsoleOf(item);
    if (!withDetails) return s;
    const std::string sites = SitesText(item);
    if (!sites.empty()) s += kDot + sites;
    if (!item.size.empty()) s += kDot + item.size;
    return s;
}

std::string CountText(size_t games, size_t sites) {
    if (games == 0) return "";
    return plural(games, "game", "games") + kDot + plural(sites, "site", "sites");
}

std::string ProgressText(int done, int total) {
    return "Searching " + std::to_string(done) + " of " + std::to_string(total) + (total == 1 ? " site" : " sites") +
           "\xE2\x80\xA6";
}

std::string FailedText(const std::vector<std::string>& sites) {
    if (sites.empty()) return "";
    if (sites.size() == 1) return sites[0] + " didn't answer";
    if (sites.size() == 2) return sites[0] + " and " + sites[1] + " didn't answer";
    return std::to_string(sites.size()) + " sites didn't answer";
}

int ChipsWidth(const std::vector<int>& widths, int gap) {
    int w = 0;
    for (size_t i = 0; i < widths.size(); ++i) w += widths[i] + (i ? gap : 0);
    return w;
}

float ChipScroll(const std::vector<int>& widths, int gap, int index, int viewW, int peek, float current) {
    if (index < 0 || index >= (int)widths.size()) return current;
    int start = 0;
    for (int i = 0; i < index; ++i) start += widths[(size_t)i] + gap;
    const float maxScroll = (float)std::max(0, ChipsWidth(widths, gap) - viewW);
    return ui::RevealScroll((float)start, (float)widths[(size_t)index], (float)viewW, (float)peek, current, maxScroll);
}

}  // namespace SearchGroups

namespace SearchGroups {

std::vector<int> FilterOptions(const std::vector<std::string>& options, const std::string& text,
                               const std::vector<std::string>& also) {
    auto lower = [](std::string s) {
        for (auto& c : s) c = (char)std::tolower((unsigned char)c);
        return s;
    };
    std::vector<std::string> words;
    {
        std::istringstream in(lower(text));
        for (std::string w; in >> w;) words.push_back(w);
    }
    std::vector<int> out;
    for (size_t i = 0; i < options.size(); ++i) {
        const std::string o = lower(options[i] + (i < also.size() ? "\n" + also[i] : ""));
        bool all = true;
        for (const auto& w : words) all = all && o.find(w) != std::string::npos;
        if (i == 0 || all) out.push_back((int)i);
    }
    return out;
}

}  // namespace SearchGroups
