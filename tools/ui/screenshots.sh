#!/usr/bin/env bash
# Screenshots of Plunder's screens at every screen size, offline (sample data from
# tests/fixtures/ui). Run it inside the plunder-demo image (build it from demo/):
#
#   docker run --rm -v "$PWD":/src:ro -v "$PWD/build/screens":/out plunder-demo \
#       bash /src/tools/ui/screenshots.sh [screen...]
#
# Screens: home sites consoles grid game downloads library settings menu (default: all); also
#          grid-controls (the game grid, focus on its controls row), game-installed game-remove game-sources game-popup game-media game-viewer game-touch (the game page's states and overlays), grid-filtered (a long filter search), home-recent (nothing downloading), home-new (first run: no downloads, nothing opened), home-touch, downloads-empty (an empty queue), library-empty (nothing installed), library-remove (the Library's Remove confirmation), library-removing (a row while its game is removed), library-pc (the Library's PC tab with sample store games), game-removing (the game page while it is removed);
#          settings-scrolled (Settings, About in view), settings-clear (its Clear cache dialog), settings-effects
#          (the middle rows: accent, effects, intro), settings-themes,
#          settings-folders, settings-archive, settings-vimm (its sub-screens; settings-folders-edit,
#          settings-archive-typing, settings-vimm-typing with the keyboard up), patch-notes (sample notes, offline);
#          search (global search results with the console chips), search-typing (the keyboard up), search-filtered (a console chip chosen),
#          search-filters, search-filters-list, search-filters-scrolled (its Filters sheet, the Console list open, a long one dragged);
#          grid-filter, grid-filter-typing, grid-filter-list, grid-filter-scrolled, grid-filter-many (the game grid's Search & filter
#          sheet with sample fields: the keyboard up, a field's options open, a long list dragged, more fields than fit dragged); artwork, artwork-typing, artwork-downloading (Settings > Artwork, sample packs); loading (a loading screen);
#          toast (the "Saved" message over Home);
#          kit, kit-controls, kit-cards, kit-rows, kit-dialog, kit-touch (the UI kit gallery), kit-grid, kit-grid-scrolled.
# Sizes:   set SIZES="640x480 1080x2400" to take fewer (default: the 8 below).
# Grid:    PLUNDER_COVER_SHAPE=wide|square|portrait and PLUNDER_CARD_SIZE=small|medium|big (docker -e)
#          set the game grid's cover shape and card size for the run (never saved).
# Output:  /out/<screen>-<w>x<h>.png (inside the container; with the mount above that
# is build/screens/ in the repo). Each size runs its own Xvfb display, one app at a time.
set -u

SRC=${SRC:-/src}
OUT=${OUT:-/out}
WORK=${WORK:-/tmp/plunder-shots}
APP=/mnt/SDCARD/Apps/Plunder        # where the app expects its files
SIZES=${SIZES:-"640x480 720x720 1024x768 1280x720 1920x1080 2560x1440 3840x2160 1080x2400"}
SCREENS=("$@")
[ ${#SCREENS[@]} -gt 0 ] || SCREENS=(home sites grid game downloads library settings menu)

mkdir -p "$WORK" "$APP" "$OUT"
export SDL_AUDIODRIVER=dummy SDL_VIDEODRIVER=x11 LIBGL_ALWAYS_SOFTWARE=1

# Build the desktop app (same flags as demo/entrypoint.sh), from a copy of the repo.
rsync -a --delete --exclude .git --exclude build --exclude demo --exclude .superpowers \
    --exclude 'android/app/build' --exclude 'android/.gradle' "$SRC/" "$WORK/src/"
if ! (cd "$WORK/src" && make -j4 PLATFORM_FLAGS= CXX=g++ CC=gcc CFLAGS="-O1 -g" \
        CXXFLAGS="-I. -O1 -g $(sdl2-config --cflags)" LDFLAGS="" \
        LIBS="-lSDL2 -lSDL2_ttf -lSDL2_image -lSDL2_mixer -ljson-c -lcurl -larchive -lwebp -lz -lpthread -lm" \
        > "$WORK/build.log" 2>&1); then
    tail -30 "$WORK/build.log"; echo "build failed" >&2; exit 1
fi
rsync -a "$WORK/src/build/Plunder/" "$APP/"
rm -rf "$APP/fixtures" "$APP/downloads"
mkdir -p "$APP/fixtures" && cp -r "$SRC/tests/fixtures/ui" "$APP/fixtures/ui"

fail=0
for size in $SIZES; do
    export DISPLAY=:77
    rm -f /tmp/.X77-lock /tmp/.X11-unix/X77
    Xvfb :77 -screen 0 "${size}x24" -nolisten tcp >/dev/null 2>&1 &
    xpid=$!
    for _ in $(seq 1 50); do [ -S /tmp/.X11-unix/X77 ] && break; sleep 0.1; done
    for screen in "${SCREENS[@]}"; do
        png="$OUT/$screen-$size.png"
        rm -f "$png"
        (cd "$APP" && PLUNDER_WINDOW="$size" PLUNDER_FIXTURES=1 PLUNDER_START="$screen" \
            PLUNDER_SCREENSHOT="$png" PLUNDER_SCREENSHOT_FRAMES=${FRAMES:-90} \
            timeout 60 ./Plunder) > "$WORK/$screen-$size.log" 2>&1
        if [ -s "$png" ]; then echo "ok   $png"
        else echo "FAIL $screen $size (log: $WORK/$screen-$size.log)"; tail -5 "$WORK/$screen-$size.log"; fail=1; fi
    done
    kill "$xpid" 2>/dev/null; wait "$xpid" 2>/dev/null
done
exit $fail
