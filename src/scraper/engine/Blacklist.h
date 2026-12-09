#pragma once
#include <string>

// Consoles hidden from each site (res/blacklist.txt) on devices that can't
// play them. Only the Trimui (stock / CrossMix) build turns it on; Knulli and
// Android list every console, and the nightly catalog keeps them all.
//
// The file has one section per site ("# Hexrom unsupported consoles", ...).
// "# <site> Android-only consoles" sections list consoles shown only on
// Android (and kept in the catalog), whatever the blacklist setting.
// Hexrom has always been checked against every line of the file; other sites
// only against their own section. Names are compared after Normalize().
namespace Blacklist {
    // "GBA ROMs (1963)" -> "gba": bracketed parts, ROM/ROMs/ISO/& removed, lower-case.
    std::string Normalize(const std::string& consoleLabel);

    bool Contains(const std::string& site, const std::string& consoleLabel, bool wholeFile);
    // Whether a site's console is hidden here (Hexrom: checked against every line;
    // Android-only consoles everywhere but Android and the catalog crawler).
    bool Hides(const std::string& site, const std::string& consoleLabel);

    // On by default; off = nothing is hidden (Contains/Hides return false).
    void SetEnabled(bool enabled);
    bool Enabled();

    // Android-only consoles: off by default; Android and the catalog crawler turn them on.
    void SetAndroidOnlyShown(bool shown);
    bool AndroidOnlyShown();
    // Whether a site's console is in its "Android-only consoles" section.
    bool AndroidOnly(const std::string& site, const std::string& consoleLabel);
}
