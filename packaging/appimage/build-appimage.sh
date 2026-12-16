#!/bin/sh
# Builds MIDDEN-x86_64.AppImage with linuxdeploy and its Qt plugin.
# Needs linuxdeploy-x86_64.AppImage and linuxdeploy-plugin-qt-x86_64.AppImage on PATH
# (from github.com/linuxdeploy); this script downloads nothing.
#   packaging/appimage/build-appimage.sh [build-dir]
set -eu
src=$(cd "$(dirname "$0")/../.." && pwd)
build=${1:-"$src/build-appimage"}
appdir="$build/AppDir"

cmake -S "$src" -B "$build" -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr -DMIDDEN_BUILD_TESTS=OFF
cmake --build "$build"
rm -rf "$appdir"
DESTDIR="$appdir" cmake --install "$build"

# Qt plugins MIDDEN needs besides the platform ones: SVG icons, SQLite, multimedia, PDF.
export EXTRA_QT_MODULES="svg;sql;multimedia;pdf"
export EXTRA_PLATFORM_PLUGINS="libqwayland-generic.so"
export QMAKE=${QMAKE:-qmake6}
cd "$build"
linuxdeploy-x86_64.AppImage --appdir "$appdir" \
    --desktop-file "$appdir/usr/share/applications/io.github.re_v0.Midden.desktop" \
    --icon-file "$appdir/usr/share/icons/hicolor/scalable/apps/io.github.re_v0.Midden.svg" \
    --plugin qt --output appimage
