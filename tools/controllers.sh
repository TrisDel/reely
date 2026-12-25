#!/usr/bin/env bash
# Makes data/controllers.txt anew: the button layouts of controllers that
# RetroArch's project keeps, in one file that goes into reely.
# Usage: tools/controllers.sh   (needs git)
set -euo pipefail
cd "$(dirname "$0")/.."
tmp=$(mktemp -d); trap 'rm -rf "$tmp"' EXIT
git clone -q --depth 1 https://github.com/libretro/retroarch-joypad-autoconfig "$tmp/src"
{
    echo "# Button layouts of controllers, for RetroArch (udev), from"
    echo "# https://github.com/libretro/retroarch-joypad-autoconfig (tools/controllers.sh)."
    echo "#"
    sed 's/^/# /; s/ *$//' "$tmp/src/COPYING"
    for f in "$tmp"/src/udev/*.cfg; do
        echo "@@$(basename "$f")"
        tr -d '\r' < "$f" | sed 's/^[ \t]*//; s/[ \t]*$//' | grep -v -E '^(#|$)|^[a-z0-9_]*_label[ =]' || true
    done
} > data/controllers.txt
echo "$(grep -c '^@@' data/controllers.txt) controllers"
