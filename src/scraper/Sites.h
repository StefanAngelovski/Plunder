#pragma once
#include <memory>
#include <string>
#include <vector>

#include "SiteScraper.h"

// Every supported ROM site, by id ("Hexrom", "Romspedia", "Internet Archive", "Vimm's Lair", "ConsoleRoms").
namespace Sites {
    std::vector<std::string> Ids();
    // A scraper for the site, or nullptr for an unknown id.
    std::shared_ptr<SiteScraper> Create(const std::string& id);
    // The site's logo (relative to the app folder): its carousel picture, and the
    // stand-in for games without cover art. "" for an unknown id.
    std::string LogoPath(const std::string& id);
    // Why sites the other builds have are missing from this one (the Rom Sites page says it under
    // the cards), or "" when every site is here. Windows: FitGirl, whose file host's check takes a
    // built-in browser that only the Linux and Android apps have.
    std::string MissingSitesNote();
}
