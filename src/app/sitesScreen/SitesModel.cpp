#include "SitesModel.h"
#include <algorithm>
#include "../../model/Consoles.h"
#include "../../utils/include/NameMatch.h"

namespace SitesModel {

void SplitCount(const std::string& label, std::string& name, std::string& count) {
    name = label; count.clear();
    const size_t end = label.find_last_not_of(' ');
    if (end == std::string::npos || label[end] != ')') return;
    const size_t open = label.rfind('(', end);
    if (open == std::string::npos || open + 1 >= end) return;
    for (size_t i = open + 1; i < end; ++i) if (label[i] < '0' || label[i] > '9') return;
    count = label.substr(open + 1, end - open - 1);
    name = label.substr(0, open);
    while (!name.empty() && name.back() == ' ') name.pop_back();
}

ConsoleTotals TotalsOf(const std::vector<std::string>& labels) {
    ConsoleTotals t;
    for (const auto& l : labels) {
        std::string name, count;
        SplitCount(l, name, count);
        ++t.consoles;
        t.games += ToCount(count);
    }
    return t;
}

bool ConsoleMatches(const std::string& query, const std::string& name, const std::string& key) {
    std::vector<std::string> names{name};
    if (!key.empty()) names.push_back(key[0] == '@' ? key.substr(1) : key);
    for (const auto& c : AllConsoles())
        if (c.id == key) names.push_back(c.name);
    return NameMatch::Matches(query, names);
}

std::string FormatCount(size_t n) {
    std::string digits = std::to_string(n), out;
    for (size_t i = 0; i < digits.size(); ++i) {
        if (i > 0 && (digits.size() - i) % 3 == 0) out += ',';
        out += digits[i];
    }
    return out;
}

size_t ToCount(const std::string& digits) {
    if (digits.empty() || digits.size() > 12) return 0;
    size_t n = 0;
    for (char c : digits) {
        if (c < '0' || c > '9') return 0;
        n = n * 10 + (size_t)(c - '0');
    }
    return n;
}

std::string ConsolesText(size_t n) { return FormatCount(n) + (n == 1 ? " console" : " consoles"); }
std::string GamesText(size_t n) { return FormatCount(n) + (n == 1 ? " game" : " games"); }

std::string SiteLine(const std::string& siteId, size_t consoles, size_t games) {
    // The PC stores (Sites::IsStore): your games, and the store's whole catalog where it can be searched.
    if (siteId == "Steam" || siteId == "Epic Games" || siteId == "GOG" || siteId == "itch.io") return "PC store \xC2\xB7 your games and the whole store";
    if (siteId == "EA" || siteId == "Ubisoft") return "PC store \xC2\xB7 your games";
    if (consoles > 0) return ConsolesText(consoles) + (games > 0 ? " \xC2\xB7 " + GamesText(games) : "");
    if (siteId == "FitGirl") return "Windows game repacks";   // FitGirlScraper::kId
    if (siteId == "1337x") return "Game torrents";            // X1337Scraper::kId
    if (siteId == "Internet Archive") return "Archive.org collections";
    return "Retro game ROMs";
}

std::string SitesEyebrow(size_t sites, size_t games) {
    return std::to_string(sites) + (sites == 1 ? " site" : " sites") + (games > 0 ? " \xC2\xB7 " + GamesText(games) : "");
}

std::string ConsoleTileLine(const std::string& countDigits) {
    const size_t n = ToCount(countDigits);
    return n > 0 || countDigits == "0" ? GamesText(n) : "";
}

std::string ConsolesEyebrow(const std::string& siteId, size_t consoles) {
    return siteId + (consoles > 0 ? " \xC2\xB7 " + ConsolesText(consoles) : "");
}

SitesMetrics SitesLayoutFor(int contentW, ui::SizeClass cls) {
    using ui::SizeClass;
    int columns = 3, gap = 18, cardH = 118, heroH = 150;
    switch (cls) {
        case SizeClass::Compact:  columns = 2; gap = 12; cardH = 84;  heroH = 104; break;
        case SizeClass::TV:       columns = 3; gap = 22; cardH = 138; heroH = 176; break;
        case SizeClass::Portrait: columns = 1; gap = 12; cardH = 92;  heroH = 124; break;
        default: break;
    }
    const int cardW = std::max(1, (contentW - (columns - 1) * gap) / columns);
    return {heroH, {columns, cardW, cardH, 0, gap}};
}

ui::GridMetrics ConsolesGridFor(int contentW, ui::SizeClass cls) {
    using ui::SizeClass;
    int minW = 280, gap = 16, tileH = 96;
    switch (cls) {
        case SizeClass::Compact:  minW = 250; gap = 12; tileH = 72;  break;
        case SizeClass::TV:       minW = 340; gap = 20; tileH = 112; break;
        case SizeClass::Portrait: minW = 10000; gap = 10; tileH = 68; break;   // one per row
        default: break;
    }
    const int columns = std::max(1, std::min(5, (contentW + gap) / (minW + gap)));
    const int tileW = std::max(1, (contentW - (columns - 1) * gap) / columns);
    return {columns, tileW, tileH, 0, gap};
}

std::vector<std::string> UseSite(std::vector<std::string> recent, const std::string& id, size_t max) {
    if (id.empty()) return recent;
    recent.erase(std::remove(recent.begin(), recent.end(), id), recent.end());
    recent.insert(recent.begin(), id);
    if (max > 0 && recent.size() > max) recent.resize(max);
    return recent;
}

std::string ConsoleRecentKey(const std::string& siteId, const std::string& label) {
    std::string name, count;
    SplitCount(label, name, count);
    return siteId + "|" + name;
}

std::vector<size_t> OrderByRecent(const std::vector<std::string>& ids, const std::vector<std::string>& recent, size_t pinned) {
    std::vector<size_t> order;
    std::vector<bool> placed(ids.size(), false);
    for (size_t i = 0; i < pinned && i < ids.size(); ++i) { order.push_back(i); placed[i] = true; }
    for (const auto& r : recent)
        for (size_t i = 0; i < ids.size(); ++i)
            if (!placed[i] && ids[i] == r) { order.push_back(i); placed[i] = true; break; }
    for (size_t i = 0; i < ids.size(); ++i) if (!placed[i]) order.push_back(i);
    return order;
}

}  // namespace SitesModel
