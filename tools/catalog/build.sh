#!/usr/bin/env bash
# Builds the catalog crawler natively (needs g++, gcc, SDL2 + SDL2_ttf, json-c and libcurl headers).
#   tools/catalog/build.sh [output path]   (default: build/crawler)
set -euo pipefail
root=$(cd "$(dirname "$0")/../.." && pwd)
out=${1:-$root/build/crawler}
mkdir -p "$(dirname "$out")" "$root/build/obj/crawler"
cd "$root"
# lexbor (via htmlq.c) is C: compile it once on its own.
htmlq_obj="$root/build/obj/crawler/htmlq.o"
gcc -O2 -c src/scraper/engine/htmlq.c -o "$htmlq_obj"
g++ -O2 -std=c++17 -Isrc $(sdl2-config --cflags) \
    tools/catalog/crawler.cpp tools/catalog/stubs.cpp \
    src/scraper/Sites.cpp src/scraper/Hexrom/*.cpp src/scraper/Romspedia/*.cpp src/scraper/Archive/*.cpp src/scraper/Vimm/*.cpp src/scraper/ConsoleRoms/*.cpp src/scraper/FitGirl/*.cpp src/scraper/X1337/*.cpp src/art/ArtMatch.cpp \
    src/scraper/engine/*.cpp \
    src/utils/HttpUtils.cpp src/net/Http.cpp src/utils/StringUtils.cpp \
    "$htmlq_obj" -o "$out" -lpthread -ljson-c -lcurl
echo "built $out"
