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
    src/scraper/Archive/*.cpp src/scraper/Vimm/*.cpp src/scraper/ConsoleRoms/*.cpp \
    src/scraper/GithubReleases/GitHubReleasesScraper.cpp \
    src/utils/HttpUtils.cpp src/net/Http.cpp \
    "$out/htmlq.o" -o "$out/scraper_tests" -ljson-c -lcurl
"$out/scraper_tests"   # run from the repo root: fixtures and res/blacklist.txt are relative

g++ -O1 -std=c++17 -Isrc tests/DownloadTests.cpp src/net/Http.cpp src/downloads/Installer.cpp src/downloads/DownloadQueue.cpp src/downloads/GameParts.cpp \
    src/scraper/engine/Url.cpp src/utils/Archive.cpp \
    -o "$out/download_tests" -lcurl -larchive -ljson-c -lpthread
"$out/download_tests"

g++ -O1 -std=c++17 -Isrc tests/ArtTests.cpp src/art/ArtMatch.cpp -o "$out/art_tests"
"$out/art_tests"
