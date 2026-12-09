#!/usr/bin/env bash
# Builds the cover pack tool natively (needs only g++).
#   tools/art/build.sh [output path]   (default: build/artpack)
set -euo pipefail
root=$(cd "$(dirname "$0")/../.." && pwd)
out=${1:-$root/build/artpack}
mkdir -p "$(dirname "$out")"
cd "$root"
g++ -O2 -std=c++17 -Isrc tools/art/artpack.cpp src/art/ArtMatch.cpp src/scraper/engine/Blacklist.cpp -o "$out"
echo "built $out"
