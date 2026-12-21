#include "include/LiveSearch.h"

#include "../scraper/Sites.h"

#include <chrono>
#include <exception>
#include <future>
#include <set>

namespace LiveSearch {

namespace {
// One site's own search, as global-search results (console read from each card).
std::vector<Catalog::GlobalResult> searchSite(std::shared_ptr<SiteScraper> scraper, const std::string& query) {
    std::vector<Catalog::GlobalResult> out;
    for (const ListItem& item : scraper->search(query)) {
        if (item.console.empty()) continue;   // emulators, blog posts
        Catalog::GlobalResult r;
        r.title = Catalog::CleanTitle(item.label);
        r.consoleKey = Catalog::ConsoleKeyFor(item.console);
        r.consoleName = Catalog::ConsoleNameFor(item.console);
        std::string image = item.imagePath.empty() ? Catalog::ImageForGameUrl(scraper->getName(), item.downloadUrl) : item.imagePath;
        r.sources.push_back({r.title, scraper->getName(), item.console, item.downloadUrl, image});
        out.push_back(r);
    }
    return out;
}
}  // namespace

namespace {
// One site's answer: its results, or failed (the scraper threw).
struct SiteAnswer {
    std::string site;
    bool failed = false;
    std::vector<Catalog::GlobalResult> results;
};

SiteAnswer askSite(std::shared_ptr<SiteScraper> scraper, const std::string& query) {
    SiteAnswer a;
    a.site = scraper->getName();
    try {
        a.results = searchSite(scraper, query);
    } catch (...) {   // std::exception or anything else a scraper throws
        a.failed = true;
    }
    return a;
}

// Same rules as browsing: only consoles the app supports (the catalog's consoles), ranked.
std::vector<Catalog::GlobalResult> keepSupported(const std::vector<Catalog::GlobalResult>& found, const std::string& query) {
    std::set<std::string> supported;
    for (const auto& g : Catalog::ConsoleGroups()) supported.insert(g.key);
    std::vector<Catalog::GlobalResult> kept;
    for (const auto& r : found)   // store games (PC) are kept whatever the catalog has
        if (supported.empty() || supported.count(r.consoleKey) || Sites::IsStore(r.sources.front().site)) kept.push_back(r);
    return Catalog::Rank(kept, query);
}
}  // namespace

void SearchAllSites(const std::string& query, const std::function<void(const Progress&)>& onProgress) {
    std::vector<std::future<SiteAnswer>> searches;
    for (const std::string& id : Sites::Ids())
        if (auto scraper = Sites::Create(id)) searches.push_back(std::async(std::launch::async, askSite, scraper, query));
    Progress p;
    p.total = (int)searches.size();
    if (onProgress) onProgress(p);
    std::vector<Catalog::GlobalResult> found;
    std::vector<bool> taken(searches.size(), false);
    while (p.done < p.total) {
        bool any = false;
        for (size_t i = 0; i < searches.size(); ++i) {
            if (taken[i] || searches[i].wait_for(std::chrono::milliseconds(0)) != std::future_status::ready) continue;
            taken[i] = any = true;
            SiteAnswer a = searches[i].get();
            if (a.failed) p.failed.push_back(a.site);
            for (auto& r : a.results) found.push_back(std::move(r));
            ++p.done;
        }
        if (!any) {   // none answered yet: wait a little on the first one still out
            for (size_t i = 0; i < searches.size(); ++i)
                if (!taken[i]) { searches[i].wait_for(std::chrono::milliseconds(50)); break; }
            continue;
        }
        p.results = keepSupported(found, query);
        if (onProgress) onProgress(p);
    }
}

std::vector<Catalog::GlobalResult> SearchAllSites(const std::string& query) {
    std::vector<Catalog::GlobalResult> results;
    SearchAllSites(query, [&results](const Progress& p) { results = p.results; });
    return results;
}

}  // namespace LiveSearch
