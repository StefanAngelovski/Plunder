#!/usr/bin/env bash
# Builds and runs the scraper tests natively. Run from anywhere.
# Needs g++, gcc and the SDL2, SDL2_ttf, json-c and libcurl development headers.
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
out="$root/build/tests"
mkdir -p "$out"
cd "$root"
[ -f "$out/htmlq.o" ] && [ "$out/htmlq.o" -nt src/scraper/engine/htmlq.c ] && [ "$out/htmlq.o" -nt third_party/lexbor/lexbor.c ] ||
    gcc -O1 -c src/scraper/engine/htmlq.c -o "$out/htmlq.o"
g++ -O1 -std=c++17 -Isrc $(sdl2-config --cflags) \
    tests/ScraperTests.cpp tools/catalog/stubs.cpp \
    src/scraper/engine/*.cpp src/scraper/Hexrom/HexromScraper.cpp src/scraper/Romspedia/RomspediaScraper.cpp \
    src/scraper/Archive/*.cpp src/scraper/FitGirl/*.cpp src/scraper/X1337/*.cpp src/art/ArtMatch.cpp src/scraper/Vimm/*.cpp src/scraper/ConsoleRoms/*.cpp \
    src/scraper/GithubReleases/GitHubReleasesScraper.cpp \
    src/utils/HttpUtils.cpp src/net/Http.cpp src/scraper/Sites.cpp \
    "$out/htmlq.o" -o "$out/scraper_tests" -ljson-c -lcurl
"$out/scraper_tests"   # run from the repo root: fixtures and res/blacklist.txt are relative
g++ -O1 -std=c++17 -Isrc -DPLUNDER_PLATFORM_LINUX $(sdl2-config --cflags) \
    tests/SitesLinuxTests.cpp tools/catalog/stubs.cpp src/scraper/Sites.cpp \
    src/scraper/engine/*.cpp src/scraper/Hexrom/HexromScraper.cpp src/scraper/Romspedia/RomspediaScraper.cpp \
    src/scraper/Archive/*.cpp src/scraper/FitGirl/*.cpp src/scraper/X1337/*.cpp src/art/ArtMatch.cpp src/scraper/Vimm/*.cpp src/scraper/ConsoleRoms/*.cpp \
    src/scraper/GithubReleases/GitHubReleasesScraper.cpp \
    src/utils/HttpUtils.cpp src/net/Http.cpp \
    "$out/htmlq.o" -o "$out/sites_linux_tests" -ljson-c -lcurl
"$out/sites_linux_tests"

g++ -O1 -std=c++17 -Isrc tests/DownloadTests.cpp src/app/libraryScreen/LibraryModel.cpp src/net/Http.cpp src/net/FuckingFast.cpp src/net/SiteCheck.cpp src/downloads/Installer.cpp src/downloads/DownloadQueue.cpp src/downloads/GameParts.cpp src/torrent/TorrentNames.cpp \
    src/scraper/engine/Url.cpp src/utils/Archive.cpp src/art/ArtMatch.cpp src/art/ArtPacks.cpp \
    -o "$out/download_tests" -lcurl -larchive -ljson-c -lpthread
"$out/download_tests"

# The torrent engine (libtorrent-rasterbar), offline between two local sessions; skipped without it.
if pkg-config --exists libtorrent-rasterbar; then
    g++ -O1 -std=c++17 -Isrc -DPLUNDER_TORRENT $(pkg-config --cflags libtorrent-rasterbar) tests/TorrentTests.cpp \
        src/torrent/LibtorrentEngine.cpp src/torrent/TorrentNames.cpp -o "$out/torrent_tests" \
        $(pkg-config --libs libtorrent-rasterbar) -lpthread
    "$out/torrent_tests"
else
    echo "torrent tests skipped (no libtorrent-rasterbar)"
fi

g++ -O1 -std=c++17 -Isrc -DPLUNDER_HAVE_SQLITE tests/StoresTests.cpp src/stores/*.cpp src/app/libraryScreen/LibraryModel.cpp src/net/Http.cpp src/net/FuckingFast.cpp src/downloads/Installer.cpp src/downloads/DownloadQueue.cpp src/downloads/GameParts.cpp src/torrent/TorrentNames.cpp src/scraper/engine/Html.cpp "$out/htmlq.o" \
    src/scraper/engine/Url.cpp src/utils/Archive.cpp src/art/ArtMatch.cpp src/art/ArtPacks.cpp \
    -o "$out/stores_tests" -lsqlite3 -lcurl -larchive -ljson-c -lpthread
"$out/stores_tests"

# RetroAchievements: matching, the server's answers, the sign-in file and ROM hashes (rcheevos).
gcc -O1 -c src/retro/RcHash.c -Ithird_party/rcheevos/include -Ithird_party/rcheevos/src -o "$out/rchash.o"
g++ -O1 -std=c++17 -Isrc tests/RetroTests.cpp src/retro/RetroAchievements.cpp src/retro/RetroAccount.cpp src/retro/RetroHash.cpp \
    src/net/Http.cpp "$out/rchash.o" -o "$out/retro_tests" -ljson-c -larchive -lcurl
"$out/retro_tests"

g++ -O1 -std=c++17 -Isrc tests/ArtTests.cpp src/art/ArtMatch.cpp src/art/ArtPacks.cpp src/art/CoverShape.cpp src/art/ArtworkState.cpp src/art/MediaStore.cpp src/art/SteamMedia.cpp src/downloads/Installer.cpp \
    src/utils/Archive.cpp -o "$out/art_tests" -larchive -ljson-c -lpthread -lz
"$out/art_tests"

g++ -O1 -std=c++17 -Isrc $(sdl2-config --cflags) tests/SourcesTests.cpp src/sources/*.cpp src/downloads/SiteStats.cpp src/catalog/Catalog.cpp src/catalog/SiteCrawl.cpp src/art/ArtMatch.cpp src/art/SteamMedia.cpp tools/catalog/stubs.cpp \
    src/utils/HttpUtils.cpp src/net/Http.cpp src/scraper/engine/Blacklist.cpp src/scraper/Vimm/VimmAccount.cpp \
    -o "$out/sources_tests" -lcurl -ljson-c -lz -lpthread
"$out/sources_tests"

# artpack: builds a pack index from libretro names; reports match rates.
tools/art/build.sh "$out/artpack" >/dev/null
rm -rf "$out/artpack_out" && "$out/artpack" index tests/fixtures/art/names.txt "$out/artpack_out" >/dev/null
fail=0
expect() { grep -qF -- "$2" "$out/artpack_out/$1" || { echo "  FAIL artpack: $1 lacks: $2"; fail=1; }; }
refuse() { ! grep -qF -- "$2" "$out/artpack_out/$1" || { echo "  FAIL artpack: $1 has: $2"; fail=1; }; }
expect index.tsv $'#plunder-art\tkeyVersion\t1'
expect index.tsv $'advancewars\tAdvance Wars (USA).webp'
expect index.tsv $'goldensunthelostage\tGolden Sun - The Lost Age (USA, Europe).webp'
expect fetch.tsv $'Metroid Fusion (USA)\tMetroid Fusion (USA).webp'
expect fetch.tsv $'Ys I & II (Japan)\tYs I _ II (Japan).webp'
refuse fetch.tsv 'Beta'
refuse fetch.tsv 'Tetris Worlds'
refuse fetch.tsv 'Advance Wars (Europe)'
mkdir -p "$out/artpack_packs/GBA" && cp "$out/artpack_out/index.tsv" "$out/artpack_packs/GBA/"
"$out/artpack" report "$out/artpack_packs" tests/fixtures/art/catalog.tsv tests/fixtures/art/consolemap.tsv > "$out/artpack_report.md"
grep -qE '^\| GBA \| Hexrom \| 2 \| 3 \|' "$out/artpack_report.md" || { echo "  FAIL artpack report:"; cat "$out/artpack_report.md"; fail=1; }
# The report is published as-is: nothing but the Markdown table on stdout.
grep -qv '^|' "$out/artpack_report.md" && { echo "  FAIL artpack report has non-table lines:"; grep -v '^|' "$out/artpack_report.md" | head -3; fail=1; }
# artpack media: screenshots per key (from the libretro tree) and trailer links.
"$out/artpack" media tests/fixtures/media/tree.txt tests/fixtures/media/trailers.tsv libretro-thumbnails/Nintendo_-_Game_Boy_Advance "$out/artpack_out/media.tsv" >/dev/null
expect media.tsv $'#plunder-art\tkeyVersion\t1'
expect media.tsv $'#repo\tlibretro-thumbnails/Nintendo_-_Game_Boy_Advance'
expect media.tsv $'goldensun\tGolden Sun (USA, Europe)\tts\tAbCdEfGhIjK'
expect media.tsv $'advancewars\tAdvance Wars (USA)\tt\thttps://cdn.akamai.steamstatic.com/steam/apps/1/movie480.mp4'
expect media.tsv $'megamanzero\tMega Man Zero (Europe)\ts\tZyXwVuTsRqP'
expect media.tsv $'tetrisanddrmario\tTetris & Dr. Mario (USA)\ts\tQqQqQqQqQqQ'
refuse media.tsv 'Beta'
refuse media.tsv 'kirby'
[ $fail = 0 ] && echo "artpack checks passed" || exit 1

g++ -O1 -std=c++17 -Isrc $(sdl2-config --cflags) tests/UiTests.cpp src/ui/Type.cpp src/ui/LayoutMath.cpp src/ui/Layout.cpp src/ui/Prefs.cpp src/ui/Effects.cpp src/ui/Glyphs.cpp src/ui/RecentGames.cpp src/app/homeScreen/HomeModel.cpp src/app/sitesScreen/SitesModel.cpp src/app/screenListing/GridModel.cpp src/art/CoverShape.cpp src/ui/InlineTrailerMath.cpp src/app/gameDetailsScreen/GamePageLayout.cpp src/app/globalSearch/SearchGroups.cpp src/ui/Grid.cpp src/app/settingsScreen/SettingsModel.cpp src/app/screenListing/KeyboardMath.cpp src/utils/Theme.cpp src/utils/Touch.cpp -o "$out/ui_tests" -ljson-c $(sdl2-config --libs)
"$out/ui_tests"

g++ -O1 -std=c++17 -Isrc tests/DesktopTests.cpp src/platform/Desktop.cpp -o "$out/desktop_tests"
"$out/desktop_tests"
g++ -O1 -std=c++17 -Isrc tests/WebPagesTests.cpp src/platform/WebPages.cpp -o "$out/web_pages_tests"
"$out/web_pages_tests"
g++ -O1 -std=c++17 -Isrc $(sdl2-config --cflags) tests/WebPointerTests.cpp src/platform/WebPointer.cpp -o "$out/web_pointer_tests"
"$out/web_pointer_tests"
g++ -O1 -std=c++17 -Isrc -DPLUNDER_PLATFORM_LINUX $(sdl2-config --cflags) tests/LinuxPlatformTests.cpp src/platform/Platform.cpp src/platform/PlatformTrailer.cpp src/platform/Desktop.cpp \
    src/scraper/engine/Blacklist.cpp src/net/Http.cpp src/platform/LinuxWeb.cpp src/platform/WebPages.cpp src/platform/WebPointer.cpp \
    $(pkg-config --cflags gtk+-3.0 webkit2gtk-4.1) -o "$out/linux_platform_tests" -ljson-c -lcurl $(sdl2-config --libs) $(pkg-config --libs gtk+-3.0 webkit2gtk-4.1 x11)
"$out/linux_platform_tests"
