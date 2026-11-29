#pragma once
#include <string>
#include <vector>

// Every console Plunder can save games for: its id (the Trimui ROM folder name,
// used everywhere internally, see consolePolicies/ConsoleFolderMap.h) and a
// name to show. Sorted by name.
struct ConsoleInfo {
    std::string id;
    std::string name;
};

inline const std::vector<ConsoleInfo>& AllConsoles() {
    static const std::vector<ConsoleInfo> consoles = {
        {"PANASONIC", "3DO"},
        {"AMIGA", "Amiga"},
        {"CPC", "Amstrad CPC"},
        {"ATARI2600", "Atari 2600"},
        {"ATARI5200", "Atari 5200"},
        {"ATARI7800", "Atari 7800"},
        {"ATARI800", "Atari 8-bit"},
        {"LYNX", "Atari Lynx"},
        {"ATARIST", "Atari ST"},
        {"CPS1", "Capcom Play System"},
        {"CPS2", "Capcom Play System 2"},
        {"CPS3", "Capcom Play System 3"},
        {"COLECO", "ColecoVision"},
        {"C64", "Commodore 64"},
        {"CPET", "Commodore PET"},
        {"VIC20", "Commodore VIC-20"},
        {"DOS", "DOS"},
        {"DC", "Dreamcast"},
        {"ENTERPRISE", "Enterprise 128"},
        {"CHANNELF", "Fairchild Channel F"},
        {"FDS", "Famicom Disk System"},
        {"GB", "Game Boy"},
        {"GBA", "Game Boy Advance"},
        {"GBC", "Game Boy Color"},
        {"GG", "Game Gear"},
        {"INTELLIVISION", "Intellivision"},
        {"MAME", "MAME"},
        {"MS", "Master System"},
        {"SEGACD", "Mega-CD / Sega CD"},
        {"MD", "Mega Drive / Genesis"},
        {"MSX", "MSX"},
        {"MSX2", "MSX2"},
        {"NAOMI", "Naomi"},
        {"NEOGEO", "Neo Geo"},
        {"NGP", "Neo Geo Pocket"},
        {"NGC", "Neo Geo Pocket Color"},
        {"FC", "NES / Famicom"},
        {"N64", "Nintendo 64"},
        {"NDS", "Nintendo DS"},
        {"VIDEOPAC", "Odyssey 2 / Videopac"},
        {"PCE", "PC Engine / TurboGrafx-16"},
        {"TURBODUO", "PC Engine CD / TurboDuo"},
        {"SFX", "PC Engine SuperGrafx"},
        {"PCFX", "PC-FX"},
        {"PS", "PlayStation"},
        {"PSP", "PlayStation Portable"},
        {"POKEMINI", "Pokemon mini"},
        {"SAMCOUPE", "SAM Coupe"},
        {"SATELLAVIEW", "Satellaview"},
        {"SATURN", "Saturn"},
        {"SCUMMVM", "ScummVM"},
        {"SEGA32X", "Sega 32X"},
        {"SG1000", "SG-1000"},
        {"SFC", "SNES / Super Famicom"},
        {"SUFAMI", "Sufami Turbo"},
        {"VECTREX", "Vectrex"},
        {"VB", "Virtual Boy"},
        {"SUPERVISION", "Watara Supervision"},
        {"WS", "WonderSwan"},
        {"WSC", "WonderSwan Color"},
        {"X68000", "X68000"},
        {"ZXS", "ZX Spectrum"},
    };
    return consoles;
}
