#pragma once
#include <string>
#include <unordered_map>
#include <algorithm>
#include <cctype>
#include <cstdio>

#include "../../scraper/engine/Blacklist.h"

// Only include consoles that are actually supported (present in your supported consoles list)
static const std::unordered_map<std::string, std::string> SCRAPED_TO_FOLDER = {
    // Vimm's Lair names (VimmScraper::ConsoleName)
    {"Nintendo Entertainment System", "FC"}, {"Super Nintendo", "SFC"}, {"Nintendo DS", "NDS"}, {"Nintendo DSi", "NDS"}, {"Sega Genesis", "MD"}, {"TurboGrafx-16", "PCE"}, {"TurboGrafx-CD", "TURBODUO"}, {"PlayStation Portable", "PSP"},
    // ConsoleRoms names (ConsoleRomsScraper::ConsoleName) not covered elsewhere
    {"MAME", "MAME"}, {"Turbo Duo", "TURBODUO"}, {"Sega NAOMI", "NAOMI"}, {"ScummVM", "SCUMMVM"}, {"Atari 2600", "ATARI2600"}, {"ZX Spectrum", "ZXS"}, {"Sega Dreamcast", "DC"}, {"Sega CD", "SEGACD"},
    {"Commodore 64 Tapes", "C64"}, {"Commodore 64 Preservation", "C64"}, {"DOS", "DOS"}, {"CPS 1", "CPS1"}, {"CPS 2", "CPS2"}, {"Famicom", "FC"}, {"Sega Saturn", "SATURN"},
    // Hexrom mappings
    {"Amstrad CPC (CPC)", "CPC"},
    {"Atari 2600 (A2600)", "ATARI2600"},
    {"Atari 5200 SuperSystem (A5200)", "ATARI5200"},
    {"Atari 7800 ProSystem (A7800)", "ATARI7800"},
    {"MAME ROMs", "MAME"},
    {"Atari 800 ROMs", "ATARI800"},
    {"C64 Preservation ROMs", "C64"},
    {"SAM Coup ROMs", "SAMCOUPE"},
    {"C64 Tapes ROMs", "C64"},
    {"Pokemon Mini ROMs", "POKEMINI"},
    {"Commodore VIC-20 ROMs", "VIC20"},
    {"Turbo Duo ROMs", "TURBODUO"},
    {"SG-1000 ROMs", "SG1000"},
    {"Enterprise ROMs", "ENTERPRISE"},
    {"Channel Fun ROMs", "CHANNELF"},
    {"SuFami Turbo ROMs", "SUFAMI"},
    {"Commodore PET ROMs", "CPET"},
    {"Atari 800 (A800)", "ATARI800"},
    {"Atari Lynx (ALYNX)", "LYNX"},
    {"Atari ST (AST)", "ATARIST"},
    {"ColecoVision (CV)", "COLECO"},
    {"Commodore 64 (C64)", "C64"},
    {"Fairchild Channel F", "CHANNELF"},
    {"Game Gear (GG)", "GG"},
    {"Gameboy (GB)", "GB"},
    {"Gameboy Color (GBC)", "GBC"},
    {"GBA ROMs", "GBA"},
    {"GCE Vectrex", "VECTREX"},
    {"Intellivision", "INTELLIVISION"},
    {"Magnavox Odyssey 2", "VIDEOPAC"},
    {"MSX Computer (MSXC)", "MSX"},
    {"MSX-2 (MSX2)", "MSX2"},
    {"Neo Geo", "NEOGEO"},
    {"Neo Geo Pocket (NGP)", "NGP"},
    {"Neo Geo Pocket Color (NPC)", "NGC"},
    {"Nintendo (NES)", "FC"},
    {"Nintendo 64", "N64"},
    {"Nintendo DS (NDS)", "NDS"},
    {"Nintendo Famicom Disk System (NFDS)", "FDS"},
    {"Nintendo Pokemon Mini", "POKEMINI"},
    {"Nintendo Virtual Boy (NVB)", "VB"},
    {"Philips Videopac", "VIDEOPAC"},
    {"Playstation 1 (PSX) Roms", "PS"},
    {"Playstation Portable (PSP ISOs)", "PSP"},
    {"Sega 32X (S32X)", "SEGA32X"},
    {"Sega Dreamcast (DC)", "DC"},
    {"SEGA Genesis (SG)", "MD"},
    {"Sega Master System (SMS)", "MS"},
    {"Sega SG1000 (SG1000)", "SG1000"},
    {"SNES Super Nintendo", "SFC"},
    {"SuFami Turbo (ST)", "SUFAMI"},
    {"Super Grafx (SGFX)", "SFX"},
    {"TurboGrafx-16 (T16)", "PCE"},
    {"Watara Supervision", "SUPERVISION"},
    {"WonderSwan (WS)", "WS"},
    {"ZX Spectrum (TAP)", "ZXS"},
    {"Capcom Play System (CPS)", "CPS1"},
    {"Capcom Play System 2 (CPS2)", "CPS2"},
    
    // Short console-name mappings (originally added for Gamulator; kept as generic fallbacks)
    {"PSP", "PSP"},
    {"NDS", "NDS"},
    {"GBA", "GBA"},
    {"N64", "N64"},
    {"SNES", "SFC"},
    {"Mame", "MAME"},
    {"PSX", "PS"},
    {"NES", "FC"},
    {"GBC", "GBC"},
    {"Megadrive", "MD"},
    {"Sega Dreamcast", "DC"},
    {"GB", "GB"},
    {"Neo Geo", "NEOGEO"},
    {"Sega Saturn", "SATURN"},
    {"Sega CD", "SEGACD"},
    {"Sega NAOMI", "NAOMI"},
    {"Atari 2600", "ATARI2600"},
    {"Sega Master System", "MS"},
    {"Sega Game Gear", "GG"},
    {"CPS 2", "CPS2"},
    {"CPS 1", "CPS1"},
    {"Dos", "DOS"},
    {"ScummVM", "SCUMMVM"},
    {"Famicom", "FC"},
    {"ZX Spectrum", "ZXS"},
    {"TurboGrafx16", "PCE"},
    {"CPS 3", "CPS3"},
    {"Neo Geo Pocket", "NGP"},
    {"Amiga", "AMIGA"},
    {"Sega 32X", "SEGA32X"},
    {"X68000", "X68000"},
    {"Atari 5200", "ATARI5200"},
    {"Atari ST", "ATARIST"},
    {"Atari Lynx", "LYNX"},
    {"Virtual Boy", "VB"},
    {"Atari 7800", "ATARI7800"},
    {"3DO", "PANASONIC"},
    {"PC-FX", "PCFX"},
    {"Wonderswan", "WS"},
    {"Wonderswan Color", "WSC"},

   // Romspedia mappings (added by audit)
    {"PSP ROMs", "PSP"},
    {"PSX ROMs", "PS"},
    {"NES ROMs", "FC"},
    {"GBC ROMs", "GBC"},
    {"Megadrive ROMs", "MD"},
    {"ZX Spectrum ROMs", "ZXS"},
    {"Dreamcast ROMs", "DC"},
    {"Amstrad CPC ROMs", "CPC"},
    {"Dos ROMs", "DOS"},
    {"Amiga ROMs", "AMIGA"},
    {"Neo Geo ROMs", "NEOGEO"},
    {"Sega CD ROMs", "SEGACD"},
    {"GB ROMs", "GB"},
    {"Atari ST ROMs", "ATARIST"},
    {"X68000 ROMs", "X68000"},
    {"Sega Saturn ROMs", "SATURN"},
    {"NAOMI ROMs", "NAOMI"},
    {"Atari 2600 ROMs", "ATARI2600"},
    {"Game Gear ROMs", "GG"},
    {"Master System ROMs", "MS"},
    {"MSX ROMs", "MSX"},
    {"TurboGrafx16 ROMs", "PCE"},
    {"CPS 1 ROMs", "CPS1"},
    {"CPS 2 ROMs", "CPS2"},
    {"Satellaview ROMs", "SATELLAVIEW"},
    {"Intellivision ROMs", "INTELLIVISION"},
    {"32X ROMs", "SEGA32X"},
    {"ColecoVision ROMs", "COLECO"},
    {"MSX2 ROMs", "MSX2"},
    {"Famicom ROMs", "FC"},
    {"3DO ROMs", "PANASONIC"},
    {"ScummVM ROMs", "SCUMMVM"},
    {"Vectrex ROMs", "VECTREX"},
    {"Atari Lynx ROMs", "LYNX"},
    {"Atari 5200 ROMs", "ATARI5200"},
    {"Neo Geo Pocket ROMs", "NGP"},
    {"Atari 7800 ROMs", "ATARI7800"},
    {"Wonderswan Color ROMs", "WSC"},
    {"Wonderswan ROMs", "WS"},

    // Internet Archive consoles (src/scraper/Archive/ArchiveScraper.cpp)
    {"Game Boy", "GB"},
    {"Game Boy Color", "GBC"},
    {"Game Boy Advance", "GBA"},
    {"NES / Famicom", "FC"},
    {"SNES / Super Famicom", "SFC"},
    {"Mega Drive / Genesis", "MD"},
    {"Master System", "MS"},
    {"Game Gear", "GG"},
    {"SG-1000", "SG1000"},
    {"PlayStation", "PS"},
    {"PC Engine / TurboGrafx-16", "PCE"},
    {"WonderSwan", "WS"},
    {"WonderSwan Color", "WSC"},
    {"ColecoVision", "COLECO"},
    {"Odyssey 2 / Videopac", "VIDEOPAC"},
    {"Vectrex", "VECTREX"},
};


// Consoles only Knulli / Android list (the Trimui build hides them, see
// res/blacklist.txt), by Blacklist::Normalize()d name -> console id. Checked
// before the fuzzy matching below, which maps several of these to the wrong
// console ("Apple II (A2)" -> Atari 2600). "" = no id: the console gets a
// folder named after it (ConsoleIdFor).
static const std::unordered_map<std::string, std::string> FULL_ACCESS_CONSOLES = {
    {"ps2", "PS2"}, {"ps2 s", "PS2"}, {"ps3", "PS3"}, {"ps 4", "PS4"}, {"ps vita", "PSV"},
    {"gamecube", "GAMECUBE"}, {"wii", "WII"}, {"nintendo wii", "WII"}, {"wii u", "WIIU"}, {"switch", "SWITCH"},
    {"3ds", "3DS"}, {"nintendo 3ds", "3DS"}, {"xbox", "XBOX"}, {"microsoft xbox", "XBOX"}, {"xbox 360", "XBOX360"},
    {"pc", "PC"}, {"atari jaguar", "JAGUAR"}, {"apple ii", "APPLE2"}, {"apple ii gs", "APPLE2GS"},
    {"acorn archimedes", "ARCHIMEDES"}, {"acorn electron", "ELECTRON"}, {"acorn atom", "ATOM"}, {"bbc micro", "BBC"},
    {"amstrad gx4000", "GX4000"}, {"gx4000", "GX4000"}, {"bally arcade", "ASTROCADE"}, {"bally pro arcade astrocade", "ASTROCADE"},
    {"camputers lynx", "CAMPLYNX"}, {"casio pv1000", "PV1000"}, {"pv-1000", "PV1000"}, {"cd-i", "CDI"},
    {"coleco adam", "ADAM"}, {"colecovision adam", "ADAM"}, {"commodore plus4 c16", "PLUS4"},
    {"emerson arcadia 2001", "ARCADIA"}, {"arcadia-2001", "ARCADIA"},
    {"epoch super cassette vision", "SCV"}, {"super cassette vision", "SCV"}, {"fm-7", "FM7"},
    {"funtech super acan", "SUPERACAN"}, {"super a'can", "SUPERACAN"}, {"gamate", "GAMATE"},
    {"game com", "GAMECOM"}, {"tiger game com", "GAMECOM"}, {"game master", "GMASTER"}, {"hartung game master", "GMASTER"},
    {"gamepark gp32", "GP32"}, {"gp32", "GP32"}, {"n-gage", "NGAGE"}, {"nokia n gage", "NGAGE"}, {"sega pico", "PICO"},
    {"sinclair zx81", "ZX81"}, {"zx81", "ZX81"}, {"timex sinclair 1000", "ZX81"}, {"tandy color computer", "COCO"},
    {"tangerine oric", "ORIC"}, {"thomson mo5", "THOMSON"}, {"ti-99/4a", "TI99"}, {"vtech creativision", "CREATIVISION"},
    {"vtech laser 200", "LASER310"}, {"vtech v smile", "VSMILE"}, {"adventure vision", "ADVISION"},
    {"victor wondermega", "SEGACD"},
    // Vimm's Lair names
    {"playstation 2", "PS2"}, {"playstation 3", "PS3"}, {"wiiware", "WII"}, {"new nintendo 3ds", "3DS"},
    {"philips cd-i", "CDI"}, {"atari jaguar cd", ""},
    // Already known consoles under names the fuzzy match could get wrong
    {"amiga 500", "AMIGA"}, {"gce vectrex", "VECTREX"}, {"magnavox odyssey 2", "VIDEOPAC"}, {"mame 037b11", "MAME"},
    {"sharp x68000", "X68000"}, {"commodore pet", "CPET"}, {"commodore vic20", "VIC20"},
    {"miles gordon sam coupe", "SAMCOUPE"}, {"sam coup\xc3\xa9", "SAMCOUPE"},
    // No id: a folder named after the console
    {"apple i", ""}, {"acorn 8 bit", ""}, {"abc 800", ""}, {"action max", ""}, {"amstrad pcw", ""}, {"casio loopy", ""},
    {"pv-2000", ""}, {"commodore max machine", ""}, {"dragon data", ""}, {"dragon data dragon", ""}, {"electronika bk", ""},
    {"elektronika bk", ""}, {"exidy sorcerer", ""}, {"galaksija", ""}, {"interact family computer", ""},
    {"interact home computer", ""}, {"kaypro ii", ""}, {"laseractive", ""}, {"mattel aquarius", ""}, {"memotech mtx512", ""},
    {"pel varazdin orao", ""}, {"varazdin orao", ""}, {"rca studio ii", ""}, {"robotron z1013", ""},
    {"sega super control station", ""}, {"sega visual memory system", ""}, {"sf-7000", ""}, {"sharp mz 700", ""},
    {"sharp mz-700", ""}, {"sinclair ql", ""}, {"tandy trs-80", ""}, {"tatung einstein", ""}, {"wang vs", ""}, {"z-machine", ""},
};

// Helper: strip trailing bracketed numbers, e.g. "Gameboy Color (GBC) (1094)" -> "Gameboy Color (GBC)"
inline std::string stripBracketedCount(const std::string& name) {
    size_t pos = name.find_last_of('(');
    if (pos != std::string::npos && name.back() == ')') {
        // Check if the part inside the brackets is a number
        size_t numStart = pos + 1;
        size_t numLen = name.size() - numStart - 1;
        if (numLen > 0 && std::all_of(name.begin() + numStart, name.begin() + numStart + numLen, ::isdigit)) {
            return name.substr(0, pos - 1); // Remove space before (
        }
    }
    return name;
}

// "@<name>" for a console with no known id: its ROM folder is named after it
// ("Tandy TRS-80 ROMs" -> "@tandytrs80", folder "tandytrs80"; Platform::RomFolder).
inline std::string ConsoleIdFromName(const std::string& scrapedName) {
    std::string slug;
    for (unsigned char c : Blacklist::Normalize(scrapedName))
        if (std::isalnum(c)) slug += (char)std::tolower(c);
    return slug.empty() ? "" : "@" + slug;
}

// Fuzzy match: try exact, then stripped, then substring/abbreviation
inline std::string getFolderForScrapedConsole(const std::string& scrapedName) {
    std::string result;
    // 0. Consoles listed only on Knulli / Android: their own ids, never fuzzy-matched.
    {
        auto full = FULL_ACCESS_CONSOLES.find(Blacklist::Normalize(scrapedName));
        if (full != FULL_ACCESS_CONSOLES.end()) {
            if (!full->second.empty() || Blacklist::Enabled()) return full->second;
            return ConsoleIdFromName(scrapedName);
        }
    }
    // 1. Exact match
    auto it = SCRAPED_TO_FOLDER.find(scrapedName);
    if (it != SCRAPED_TO_FOLDER.end()) {
        result = it->second;
    } else {
        // 2. Strip trailing bracketed count
        std::string stripped = stripBracketedCount(scrapedName);
        it = SCRAPED_TO_FOLDER.find(stripped);
        if (it != SCRAPED_TO_FOLDER.end()) {
            result = it->second;
        } else {
            // 3. Substring/abbreviation fuzzy match
            for (const auto& pair : SCRAPED_TO_FOLDER) {
                if (scrapedName.find(pair.first) != std::string::npos ||
                    stripped.find(pair.first) != std::string::npos ||
                    pair.first.find(scrapedName) != std::string::npos) {
                    result = pair.second;
                    break;
                }
            }
            // 4. Try matching by abbreviation in parentheses
            if (result.empty()) {
                size_t l = scrapedName.find('('), r = scrapedName.find(')');
                if (l != std::string::npos && r != std::string::npos && r > l + 1) {
                    std::string abbr = scrapedName.substr(l + 1, r - l - 1);
                    for (const auto& pair : SCRAPED_TO_FOLDER) {
                        if (pair.first.find(abbr) != std::string::npos) { result = pair.second; break; }
                    }
                }
            }
        }
    }
    // Everything shown on Knulli / Android gets a folder, even consoles with no known id.
    if (result.empty() && !Blacklist::Enabled()) result = ConsoleIdFromName(scrapedName);
    // Debug print only when the console name changes to avoid flooding
    static std::string lastLoggedName;
    if (scrapedName != lastLoggedName) {
        printf("[ConsoleMap] '%s' -> '%s'\n", scrapedName.c_str(), result.c_str());
        lastLoggedName = scrapedName;
    }
    return result;
}