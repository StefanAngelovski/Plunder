#include "HomeModel.h"
#include <algorithm>

namespace {
using Downloads::State;

// Which active state makes the better hero: lower is better, -1 = not active.
int activeRank(State s) {
    switch (s) {
        case State::Downloading: return 0;
        case State::Finishing: return 1;
        case State::Queued: return 2;
        default: return -1;
    }
}
bool finished(State s) { return s == State::Done || s == State::Canceled; }
}  // namespace

HomeModel BuildHome(const std::vector<Downloads::Entry>& queue, const std::vector<ui::RecentGame>& recent,
                    const std::vector<ListItem>& recentlyAdded) {
    HomeModel m;
    // The hero: the best active download (the first of its rank, in queue order).
    int hero = -1;
    for (size_t i = 0; i < queue.size(); ++i) {
        const int rank = activeRank(queue[i].state);
        if (rank >= 0 && (hero < 0 || rank < activeRank(queue[hero].state))) hero = (int)i;
    }
    if (hero >= 0) {
        m.heroKind = HomeModel::HeroKind::Download;
        m.heroDownload = queue[hero];
    }
    // Downloading: every unfinished download but the hero's, the active ones first.
    for (int pass = 0; pass < 2; ++pass)
        for (size_t i = 0; i < queue.size(); ++i) {
            if ((int)i == hero || finished(queue[i].state)) continue;
            if ((activeRank(queue[i].state) >= 0) == (pass == 0)) m.downloading.push_back(queue[i]);
        }

    std::vector<ui::RecentGame> byTime = recent;
    std::stable_sort(byTime.begin(), byTime.end(), [](const ui::RecentGame& a, const ui::RecentGame& b) { return a.openedAt > b.openedAt; });
    if (m.heroKind != HomeModel::HeroKind::Download && !byTime.empty()) {
        m.heroKind = HomeModel::HeroKind::Recent;
        m.heroRecent = byTime.front();
        byTime.erase(byTime.begin());
    }
    m.continueBrowsing = std::move(byTime);
    m.recentlyAdded = recentlyAdded;
    return m;
}
