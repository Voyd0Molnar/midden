#!/bin/sh
# Makes packaging/macos/midden.icns from the SVG icon (on macOS: rsvg-convert and iconutil).
set -eu
here=$(cd "$(dirname "$0")" && pwd)
set_dir=$(mktemp -d)/midden.iconset
mkdir -p "$set_dir"
for s in 16 32 128 256 512; do
    rsvg-convert -w $s -h $s "$here/../../resources/icons/midden.svg" -o "$set_dir/icon_${s}x${s}.png"
    rsvg-convert -w $((s * 2)) -h $((s * 2)) "$here/../../resources/icons/midden.svg" -o "$set_dir/icon_${s}x${s}@2x.png"
done
iconutil -c icns "$set_dir" -o "$here/midden.icns"
