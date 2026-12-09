#include "Sites.h"

#include "Hexrom/include/HexromScraper.h"
#include "Romspedia/include/RomspediaScraper.h"
#include "Archive/include/ArchiveScraper.h"
#include "Vimm/include/VimmScraper.h"
#include "ConsoleRoms/include/ConsoleRomsScraper.h"

namespace Sites {

std::vector<std::string> Ids() { return {"Hexrom", "Romspedia", ArchiveScraper::kId, VimmScraper::kId, ConsoleRomsScraper::kId}; }

std::shared_ptr<SiteScraper> Create(const std::string& id) {
    if (id == "Hexrom") return std::make_shared<HexromScraper>();
    if (id == "Romspedia") return std::make_shared<RomspediaScraper>();
    if (id == ArchiveScraper::kId) return std::make_shared<ArchiveScraper>();
    if (id == VimmScraper::kId) return std::make_shared<VimmScraper>();
    if (id == ConsoleRomsScraper::kId) return std::make_shared<ConsoleRomsScraper>();
    return nullptr;
}

std::string LogoPath(const std::string& id) {
    if (id == "Hexrom") return "images/consoles/hexrom.png";
    if (id == "Romspedia") return "images/consoles/romspedia.png";
    if (id == ArchiveScraper::kId) return "images/consoles/archive.png";
    if (id == VimmScraper::kId) return "images/consoles/vimm.png";
    if (id == ConsoleRomsScraper::kId) return "images/consoles/consoleroms.png";
    return "";
}

}  // namespace Sites
