#!/bin/sh
# The contact sheet: every app (and its + menu), the home screen and the
# launcher, in every skin, at the default settings and at the extreme ones
# (widest margins, widest font), one PNG per skin and setting, each picture
# captioned with what it is and the layout notes it made (things a scene had
# to drop or squeeze). Check it after a change to the skins or a scene.
#
#   tools/contact-sheet.sh [build dir] [output dir]
#
# Runs the desktop build headless (no window), with a scratch data folder:
# your own settings are untouched. The weather app shows Lisbon, fetched
# from MET Norway if online. Takes about a minute.
set -e
build=${1:-build}
out=${2:-contact-sheet}
bin="$build/padshell"
[ -x "$bin" ] || { echo "no $bin: build the desktop version first" >&2; exit 1; }

data=$(mktemp -d)
trap 'rm -rf "$data"' EXIT
printf 'current=Lisbon\n[Lisbon]\nlat=38.7200\nlon=-9.1400\n' > "$data/weather_places.ini"
mkdir -p "$out"

SDL_VIDEODRIVER=dummy SDL_RENDER_DRIVER=software SDL_AUDIODRIVER=dummy PADSHELL_DATA="$data" \
    "$bin" --contact-sheet "$out" 2>&1 | sed -n 's/^INFO: //p' | grep -v '^renderer\|^render output'
echo "sheets in $out/"
