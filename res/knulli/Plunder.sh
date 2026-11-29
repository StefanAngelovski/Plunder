#!/bin/bash
# Plunder for Knulli. EmulationStation lists this script under Ports; the app
# itself lives in the Plunder/ folder next to it (/userdata/roms/ports/Plunder).
DIR="$(dirname "$(readlink -f "$0")")/Plunder"
cd "$DIR" || exit 1

rm -f .roms_changed
./launch.sh > /tmp/plunder.log 2>&1

# Games were downloaded: have EmulationStation reload its game lists so they
# show up without a manual "Update gamelists".
if [ -f .roms_changed ]; then
    rm -f .roms_changed
    curl -s -m 10 http://127.0.0.1:1234/reloadgames > /dev/null 2>&1
fi
exit 0
