#!/usr/bin/env bash
#
# GEdit Studio - an open-source editor for making DJ edits.
# Copyright (C) 2026 James Gibbons
#
# Author:   James Gibbons
# Created:  2026-12-08
# Modified: 2026-12-08
#
# This program is free software: you can redistribute it and/or modify it under the terms of the
# GNU General Public License as published by the Free Software Foundation, either version 3 of the
# License, or (at your option) any later version.
#
# This program is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without
# even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU
# General Public License for more details.
#
# You should have received a copy of the GNU General Public License along with this program.
# If not, see <https://www.gnu.org/licenses/>.
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Regenerate the product screenshots in docs/screenshots from a Debug build.
#
# Usage: tools/screenshots.sh [build dir] [shot ...]
#   tools/screenshots.sh                       # every shot, from ./build
#   tools/screenshots.sh build master devices  # just those two
#
# It synthesises a copyright-free demo track (124 BPM: kick, hats, chords and a breakdown) with
# ffmpeg, so no real music or personal file names end up in the docs.
# Shots run one at a time; each app instance quits after its snapshot. The app remembers the last
# section shown, so the next normal launch may open on that section.

set -euo pipefail

root="$(cd "$(dirname "$0")/.." && pwd)"
build="${1:-build}"
[[ $# -gt 0 ]] && shift
[[ "$build" = /* ]] || build="$root/$build"
app="$build/GEditStudio_artefacts/Debug/GEdit Studio.app/Contents/MacOS/GEdit Studio"
out="$root/docs/screenshots"

[[ -x "$app" ]] || { echo "No Debug app at: $app (build it first)" >&2; exit 1; }
command -v ffmpeg >/dev/null || { echo "ffmpeg is needed to make the demo track" >&2; exit 1; }
mkdir -p "$out"

work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT
demo="$work/GEdit Demo - 124 BPM.wav"

# 96 s at 124 BPM. Sections of 16 bars: intro (hats + chords), drop (everything), breakdown (chords),
# drop. The kick sweeps 170 to 50 Hz, the hats are short noise bursts on the off-beat.
beat=$(echo "60/124" | bc -l)
kick="exp(-mod(t,$beat)*9)*sin(2*PI*(50*mod(t,$beat)+(120/30)*(1-exp(-mod(t,$beat)*30))))"
hats="(random(0)*2-1)*exp(-mod(t+$beat/2,$beat)*70)*0.25"
chord="(sin(2*PI*220*t)+sin(2*PI*261.63*t)+sin(2*PI*329.63*t))*0.09*(0.6+0.4*sin(2*PI*t/($beat*8)))"
bar=$(echo "$beat*4" | bc -l)
section="floor(t/($bar*16))"
drums="if(eq($section,1)+eq($section,3),1,0)"
intro="if(eq($section,0),1,0)"
expr="0.8*($drums*$kick + ($drums+$intro)*$hats + $chord)"
ffmpeg -loglevel error -y -f lavfi -i "aevalsrc='${expr}|${expr}':s=44100:d=96" -c:a pcm_s16le "$demo"

# name | menu commands (comma-separated) | wait before the snapshot (ms). Each starts with Studio (the app
# reopens the last section) and hides the browser, which would show your own folders.
shots=(
    "studio|Studio,Browser|8000"
    "devices|Studio,Browser,Devices|8000"
    "mixer|Studio,Browser,Mixer|8000"
    "restore|Studio,Browser,Restore|9000"
    "master|Studio,Browser,Master|20000"
    "stems|Studio,Browser,Stems|8000"
)

wanted=("$@")
for shot in "${shots[@]}"; do
    IFS='|' read -r name commands delay <<<"$shot"
    if [[ ${#wanted[@]} -gt 0 && ! " ${wanted[*]} " =~ " $name " ]]; then
        continue
    fi
    echo "Shooting $name..."
    GEDIT_SNAPSHOT="$out/$name.png" GEDIT_SNAPSHOT_COMMANDS="$commands" GEDIT_SNAPSHOT_COMMANDS_DELAY_MS=3000 \
        GEDIT_SNAPSHOT_DELAY_MS="$delay" "$app" "$demo" >/dev/null 2>&1 || true
    [[ -f "$out/$name.png" ]] && echo "  $out/$name.png" || echo "  (no image for $name)"
done
