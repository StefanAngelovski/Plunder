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
}
