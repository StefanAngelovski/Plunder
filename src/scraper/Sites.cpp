#include "Sites.h"

#include "Hexrom/include/HexromScraper.h"
#include "Romspedia/include/RomspediaScraper.h"
#include "Archive/include/ArchiveScraper.h"
#include "Vimm/include/VimmScraper.h"
#include "ConsoleRoms/include/ConsoleRomsScraper.h"
#include "FitGirl/include/FitGirlScraper.h"

namespace Sites {

std::vector<std::string> Ids() {
    std::vector<std::string> ids = {"Hexrom", "Romspedia", ArchiveScraper::kId, VimmScraper::kId, ConsoleRomsScraper::kId};
#if defined(PLUNDER_PLATFORM_ANDROID) || defined(PLUNDER_PLATFORM_LINUX)
    // Its file host's check is passed in a browser: Android's web view, Linux's built-in one.
    ids.push_back(FitGirlScraper::kId);
#endif
    return ids;
}

std::shared_ptr<SiteScraper> Create(const std::string& id) {
    if (id == "Hexrom") return std::make_shared<HexromScraper>();
    if (id == "Romspedia") return std::make_shared<RomspediaScraper>();
    if (id == ArchiveScraper::kId) return std::make_shared<ArchiveScraper>();
    if (id == VimmScraper::kId) return std::make_shared<VimmScraper>();
    if (id == ConsoleRomsScraper::kId) return std::make_shared<ConsoleRomsScraper>();
    if (id == FitGirlScraper::kId) return std::make_shared<FitGirlScraper>();
    return nullptr;
}

std::string LogoPath(const std::string& id) {
    if (id == "Hexrom") return "images/consoles/hexrom.png";
    if (id == "Romspedia") return "images/consoles/romspedia.png";
    if (id == ArchiveScraper::kId) return "images/consoles/archive.png";
    if (id == VimmScraper::kId) return "images/consoles/vimm.png";
    if (id == ConsoleRomsScraper::kId) return "images/consoles/consoleroms.png";
    if (id == FitGirlScraper::kId) return "images/consoles/fitgirl.png";
    return "";
}

std::string MissingSitesNote() {
#if defined(PLUNDER_PLATFORM_WINDOWS)
    return "FitGirl isn't in the Windows app yet: its downloads need a browser check that only the Linux and Android apps can do.";
#else
    return "";
#endif
}

}  // namespace Sites
