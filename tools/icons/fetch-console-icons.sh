#!/usr/bin/env bash
# Downloads the console icons listed in console-icons.tsv from RetroArch's monochrome
# XMB theme (libretro/retroarch-assets, CC-BY 4.0), shrinks them to 64x64 white-on-
# transparent PNGs and writes src/images/systems/<key>.png (+ default.png).
# Needs curl and ImageMagick (convert). Run from the repo root.
set -euo pipefail
base=https://raw.githubusercontent.com/libretro/retroarch-assets/master/xmb/monochrome/png
out=src/images/systems
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
mkdir -p "$out"
fetch() {   # icon name, output file
    local enc
    enc=$(python3 -c 'import sys,urllib.parse;print(urllib.parse.quote(sys.argv[1]))' "$1.png")
    curl -sfL "$base/$enc" -o "$tmp/in.png" || { echo "missing: $1" >&2; return 1; }
    convert "$tmp/in.png" -resize 64x64 -background none -gravity center -extent 64x64 -strip "PNG32:$2"
}
fetch "Arcade Controller" "$out/default.png"
while IFS=$'\t' read -r key icon; do
    [[ -z "$key" || "$key" == \#* ]] && continue
    fetch "$icon" "$out/${key/@/at-}.png"
done < tools/icons/console-icons.tsv
cat > "$out/CREDITS.txt" <<'TXT'
Console icons: RetroArch "monochrome" XMB theme, libretro/retroarch-assets
https://github.com/libretro/retroarch-assets, licensed CC-BY 4.0
(https://creativecommons.org/licenses/by/4.0/). Resized to 64x64.
TXT
ls "$out" | wc -l
