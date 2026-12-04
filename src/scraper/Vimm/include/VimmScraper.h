#pragma once
#include <string>
#include <utility>
#include <vector>

#include "../../SiteScraper.h"

// Vimm's Lair (vimm.net/vault).
//
//   consoles      https://vimm.net/vault                  -> https://vimm.net/vault/<system>
//   a console     https://vimm.net/vault/<system>         (the site splits it into #, A..Z pages:
//                                                          page N of the list is the N-th of those)
//   search        https://vimm.net/vault/?p=list[&system=<system>]&q=<text>[&page=N]
//   game          https://vimm.net/vault/<id>             (box art: dl.vimm.net/image.php?type=box&id=<id>)
//   download      https://dl3.vimm.net/?mediaId=<media>&token=<token from the game page>
//
// Game pages sit behind a "are you human" check that only a person in a real
// browser can pass. Once they have (VimmAccount holds the session), the page
// opens normally. Without it, fetchGameDetails returns the list's info with
// GameDetails::verifyUrl set and no download link.
//
// The site rate-limits bursts (HTTP 429): requests go out one at a time, about
// one a second, with retries when it asks to slow down.
class VimmScraper : public SiteScraper {
public:
    static const char* const kId;   // "Vimm's Lair"

    // SiteScraper
    std::string getName() const override { return kId; }
    std::vector<ListItem> fetchConsoles() override;
    std::pair<std::vector<ListItem>, PaginationInfo> fetchGames(const std::string& url, int page = 1) override;
    GameDetails fetchGameDetails(const std::string& gameUrl) override;
    std::pair<std::vector<ListItem>, PaginationInfo> filterGames(const std::string& consoleUrl, const std::string& search,
                                                                 const std::vector<int>& choices, int page = 1) override;
    std::vector<ListItem> search(const std::string& query) override;
    std::vector<ListItem> fetchAllGames(const std::string& consoleUrl) override;

    // Parsing only (tests run these on saved pages)
    std::vector<ListItem> parseConsoles(const std::string& html) const;
    // Games in a list or search page, and the highest page number linked from it.
    std::pair<std::vector<ListItem>, int> parseList(const std::string& html) const;
    // A game page. `needsCheck` is set if it is the human check instead.
    // Download links are complete except for the file names (HEAD requests).
    GameDetails parseDetails(const std::string& html, bool& needsCheck) const;

    // "GBA" -> "Game Boy Advance" (the name Plunder maps to a ROM folder);
    // unknown ids are returned as they are.
    static std::string ConsoleName(const std::string& systemId);
    // The catalog crawler: slower requests, and wait out "too many requests"
    // instead of giving up (the app gives up so its screens don't hang).
    static void SetPatient(bool patient);
    // The pages a console's list is split into: "#", then A to Z.
    static std::vector<std::string> SectionUrls(const std::string& consoleUrl);
};
