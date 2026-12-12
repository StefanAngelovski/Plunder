#pragma once
#include <functional>
#include <string>
#include <vector>

#include "Catalog.h"

// Fallback for global search: asks every ROM site's own search at the same
// time and combines the answers. Slower than the catalog (a request per site)
// but always current, e.g. for games added since the last catalog crawl.
namespace LiveSearch {
    // Blocking: call from a background thread.
    std::vector<Catalog::GlobalResult> SearchAllSites(const std::string& query);

    // Where a live search is: sites asked and answered so far, the ones that failed (an error,
    // not "no matches"), and the results of every site that answered, ranked.
    struct Progress {
        int total = 0, done = 0;
        std::vector<std::string> failed;
        std::vector<Catalog::GlobalResult> results;
    };
    // Blocking, as above; onProgress (on this thread) once before any site answers, then after
    // each site, in the order they answer. The last call has done == total.
    void SearchAllSites(const std::string& query, const std::function<void(const Progress&)>& onProgress);
}
