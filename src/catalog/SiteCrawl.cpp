#include "SiteCrawl.h"

#include "../scraper/SiteScraper.h"

#include <set>
#include <sstream>

namespace SiteCrawl {

namespace {
// One field: no tabs or line breaks, no spaces around.
std::string clean(std::string s) {
    for (auto& c : s)
        if (c == '\t' || c == '\n' || c == '\r') c = ' ';
    const size_t b = s.find_first_not_of(' '), e = s.find_last_not_of(' ');
    return b == std::string::npos ? "" : s.substr(b, e - b + 1);
}
}  // namespace

std::string Crawl(SiteScraper& site, const std::string& siteId, int maxPages,
                  const std::function<void(const std::string&)>& log, const std::string& only) {
    std::ostringstream out;
    for (const ListItem& system : site.fetchConsoles()) {
        const std::string label = clean(system.label), url = clean(system.downloadUrl);
        if (url.empty() || (!only.empty() && label != clean(only))) continue;
        out << "C\t" << siteId << "\t" << label << "\t" << url << "\n";
        std::set<std::string> seen;
        int pages = 0;
        size_t games = 0;
        for (int page = 1; page <= maxPages; ++page) {
            const std::vector<ListItem> items = site.fetchGames(url, page).first;
            ++pages;
            int added = 0;
            for (const ListItem& it : items) {
                const std::string game = clean(it.downloadUrl);
                if (game.empty() || !seen.insert(game).second) continue;
                out << "G\t" << siteId << "\t" << url << "\t" << clean(it.label) << "\t" << game << "\t" << clean(it.imagePath) << "\n";
                ++added;
            }
            games += added;
            if (added == 0) break;   // empty, or the last page again
        }
        if (log) log(label + ": " + std::to_string(games) + " games, " + std::to_string(pages) + " pages");
    }
    return out.str();
}

std::string Header(const std::string& generatedIso) { return "#plunder-catalog\t1\t" + generatedIso + "\n"; }

}  // namespace SiteCrawl
