#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# Checks an installed package the way it is used: its files, and the program
# opening an example project and drawing its window (offscreen).
set -eu

test -x /usr/bin/midden
test -f /usr/share/applications/io.github.re_v0.Midden.desktop
test -f /usr/share/icons/hicolor/scalable/apps/io.github.re_v0.Midden.svg
test -f /usr/share/metainfo/io.github.re_v0.Midden.metainfo.xml
for example in Mill-example Kant-przyklad Solovyov-primer Kierkegaard-eksempel Mengzi-shili Nishida-rei; do
    test -f "/usr/share/midden/examples/$example/project.sql"
done
test -d /usr/share/midden/microtex-res

home=$(mktemp -d)
export HOME="$home" XDG_DATA_HOME="$home/data" XDG_CONFIG_HOME="$home/config" XDG_CACHE_HOME="$home/cache"
export QT_QPA_PLATFORM=offscreen MIDDEN_MUTE=1 LANG=C.UTF-8
cp -R /usr/share/midden/examples/Mill-example "$home/project"
chmod -R u+w "$home/project"
midden --lang en --size 1000x700 --file text/02-fallibility.md --screenshot "$home/shot.png" "$home/project"
test -s "$home/shot.png"
echo "installed package works"
