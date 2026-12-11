#pragma once
// What Home shows, picked from the download queue, the recently opened games and the
// newest games of the user's site (pure: no SDL, no I/O; tested in tests/UiTests.cpp).
#include <vector>
#include "../../downloads/DownloadQueue.h"
#include "../../model/ListItem.h"
#include "../../ui/RecentGames.h"

struct HomeModel {
    // Download: the active download (downloading, then finishing, then queued).
    // Recent: no active download, the newest recently opened game.
    // PickSite: neither (first run): a card that opens Rom Sites.
    enum class HeroKind { Download, Recent, PickSite } heroKind = HeroKind::PickSite;
    Downloads::Entry heroDownload;   // heroKind == Download
    ui::RecentGame heroRecent;       // heroKind == Recent

    // The rows, each hidden when empty.
    std::vector<Downloads::Entry> downloading;     // unfinished downloads but the hero's, active first
    std::vector<ListItem> recentlyAdded;           // the newest games of the user's latest site
    std::vector<ui::RecentGame> continueBrowsing;  // recently opened games but the hero's, newest first
};

// `recent` is newest first (ui::RecentGames::all()).
HomeModel BuildHome(const std::vector<Downloads::Entry>& queue, const std::vector<ui::RecentGame>& recent,
                    const std::vector<ListItem>& recentlyAdded);
