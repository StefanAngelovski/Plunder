#pragma once
#include <string>
#include <vector>

#include "../../engine/DefinedScraper.h"

// consoleroms.com, described in ConsoleRomsScraper.cpp. A sister site of
// Romspedia: same search and download pages, different markup.
class ConsoleRomsScraper : public DefinedScraper {
public:
    static const char* const kId;   // "ConsoleRoms"

    ConsoleRomsScraper();

    // The site's menu shows only 10 consoles; its sitemap lists all of them.
    std::vector<ListItem> fetchConsoles() override;
    // Consoles in the sitemap (https://www.consoleroms.com/sitemaps/consoles.xml),
    // named so Plunder finds their ROM folders, blacklisted ones left out.
    std::vector<ListItem> parseConsoleSitemap(const std::string& xml) const;

    // "sega-genesis" -> "Sega Genesis"; unknown slugs are tidied up ("foo-bar" -> "Foo Bar").
    static std::string ConsoleName(const std::string& slug);
};
