#include "Sites.h"

#include "Hexrom/include/HexromScraper.h"
#include "Romspedia/include/RomspediaScraper.h"
#include "Archive/include/ArchiveScraper.h"
#include "Vimm/include/VimmScraper.h"
#include "ConsoleRoms/include/ConsoleRomsScraper.h"
#include "FitGirl/include/FitGirlScraper.h"
#include "X1337/include/X1337Scraper.h"
#ifdef PLUNDER_STORES   // the app's Linux and Windows builds (Makefile); not the catalog crawler
#include "Stores/include/StoreScraper.h"
#include "../stores/StoreCatalog.h"
#include "../stores/StoreLibrary.h"
#endif

namespace Sites {

std::vector<std::string> Ids() {
    std::vector<std::string> ids = {"Hexrom", "Romspedia", ArchiveScraper::kId, VimmScraper::kId, ConsoleRomsScraper::kId};
#if defined(PLUNDER_PLATFORM_ANDROID) || defined(PLUNDER_PLATFORM_LINUX) || defined(PLUNDER_PLATFORM_WINDOWS)
    // Its file host's check is passed in a browser: Android's web view, Linux's and Windows'
    // built-in ones (and its torrents need none).
    ids.push_back(FitGirlScraper::kId);
#endif
#if defined(PLUNDER_PLATFORM_ANDROID) || defined(PLUNDER_PLATFORM_LINUX) || defined(PLUNDER_PLATFORM_WINDOWS)
    // Every page behind a check passed in a browser (SiteCheck: Android's web view, the desktops'
    // built-in ones); downloads are torrents.
    ids.push_back(X1337Scraper::kId);
#endif
#ifdef PLUNDER_STORES
    // The PC stores, where Plunder can start their launchers (Linux and Windows desktops).
    if (Stores::Supported())
        for (const auto& store : Stores::CatalogStores()) ids.push_back(Stores::StoreName(store));
#endif
    return ids;
}

bool IsStore(const std::string& id) {
#ifdef PLUNDER_STORES
    return !StoreScraper::StoreOf(id).empty();
#else
    (void)id;
    return false;
#endif
}

std::shared_ptr<SiteScraper> Create(const std::string& id) {
    if (id == "Hexrom") return std::make_shared<HexromScraper>();
    if (id == "Romspedia") return std::make_shared<RomspediaScraper>();
    if (id == ArchiveScraper::kId) return std::make_shared<ArchiveScraper>();
    if (id == VimmScraper::kId) return std::make_shared<VimmScraper>();
    if (id == ConsoleRomsScraper::kId) return std::make_shared<ConsoleRomsScraper>();
    if (id == FitGirlScraper::kId) return std::make_shared<FitGirlScraper>();
    if (id == X1337Scraper::kId) return std::make_shared<X1337Scraper>();
#ifdef PLUNDER_STORES
    const std::string store = StoreScraper::StoreOf(id);
    if (!store.empty() && Stores::Supported()) return std::make_shared<StoreScraper>(store);
#endif
    return nullptr;
}

std::string LogoPath(const std::string& id) {
    if (id == "Hexrom") return "images/consoles/hexrom.png";
    if (id == "Romspedia") return "images/consoles/romspedia.png";
    if (id == ArchiveScraper::kId) return "images/consoles/archive.png";
    if (id == VimmScraper::kId) return "images/consoles/vimm.png";
    if (id == ConsoleRomsScraper::kId) return "images/consoles/consoleroms.png";
    if (id == FitGirlScraper::kId) return "images/consoles/fitgirl.png";
    if (id == X1337Scraper::kId) return "images/consoles/1337x.png";
#ifdef PLUNDER_STORES
    const std::string store = StoreScraper::StoreOf(id);
    if (!store.empty()) return "images/consoles/store-" + store + ".png";
#endif
    return "";
}

std::string MissingSitesNote() {
    return "";
}

}  // namespace Sites
