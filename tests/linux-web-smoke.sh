#!/bin/bash
# The Linux built-in browser smoke test (tests/LinuxWebSmoke.cpp), in the plunder-demo image:
#   docker run --rm -v $PWD:/app -w /app plunder-demo tests/linux-web-smoke.sh
set -e -o pipefail
out=build/tests
mkdir -p "$out"
W="$(pkg-config --cflags --libs gtk+-3.0 webkit2gtk-4.1 x11)"
g++ -O1 -std=c++17 -Isrc -DPLUNDER_PLATFORM_LINUX $(sdl2-config --cflags) tests/LinuxWebSmoke.cpp \
    src/platform/Platform.cpp src/platform/PlatformTrailer.cpp src/platform/Desktop.cpp src/platform/LinuxWeb.cpp \
    src/platform/WebPages.cpp src/platform/WebPointer.cpp src/scraper/engine/Blacklist.cpp src/net/Http.cpp \
    -o "$out/linux_web_smoke" -ljson-c -lcurl $(sdl2-config --libs) $W
(cd tests/fixtures/web/a && exec python3 -m http.server 8701 --bind 127.0.0.1 >/dev/null 2>&1) &
A=$!
(cd tests/fixtures/web/b && exec python3 -m http.server 8702 --bind 127.0.0.1 >/dev/null 2>&1) &
B=$!
sleep 1
status=0
# A home of its own: a saved download would show up here.
export HOME="$(mktemp -d)"
mkdir -p "$HOME/Downloads" "$HOME/.config"
echo 'XDG_DOWNLOAD_DIR="$HOME/Downloads"' > "$HOME/.config/user-dirs.dirs"   # as on a desktop
xvfb-run -a -s "-screen 0 1280x720x24" "$out/linux_web_smoke" 2>&1 | grep -v "libEGL\|DRI3" || status=1
kill $A $B 2>/dev/null || true
exit $status
