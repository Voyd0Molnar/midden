#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# Completes what macdeployqt leaves out: libraries that other bundled libraries
# load through @rpath (md4c-html -> md4c, Qt's image plugins -> webp, brotli).
# Each missing one is copied into Contents/Frameworks from the folders given,
# and every file that loads it gets an rpath to Frameworks. Repeats until
# nothing is missing, then signs the bundle again (ad hoc).
#   packaging/macos/complete-bundle.sh MIDDEN.app <lib folder>...
set -eu
app=$1
shift
fw="$app/Contents/Frameworks"
mkdir -p "$fw"

# macdeployqt brings Qt's on-screen keyboard along: nothing here uses it, and it is
# the one part of Qt in the bundle that is under the GPL only, not the LGPL.
rm -f "$app/Contents/PlugIns/platforminputcontexts/libqtvirtualkeyboardplugin.dylib"
rm -rf "$fw"/QtVirtualKeyboard*.framework
rmdir "$app/Contents/PlugIns/platforminputcontexts" 2>/dev/null || true

machos() {
    find "$app/Contents/MacOS" "$fw" "$app/Contents/PlugIns" -type f \( -perm -u+x -o -name '*.dylib' \) 2>/dev/null |
        while read -r f; do file "$f" | grep -q 'Mach-O' && echo "$f"; done
}

# The folder relative to which a file finds Frameworks.
rpath_for() {
    dir=$(cd "$(dirname "$1")" && pwd)
    target=$(cd "$fw" && pwd)
    python3 -c 'import os,sys; print("@loader_path/" + os.path.relpath(sys.argv[2], sys.argv[1]))' "$dir" "$target"
}

pass=0
while :; do
    pass=$((pass + 1))
    added=0
    for f in $(machos); do
        for name in $(otool -L "$f" | awk 'NR > 1 && $1 ~ /^@rpath\// { sub("@rpath/", "", $1); print $1 }'); do
            case $name in *.framework/*) continue ;; esac
            if [ ! -e "$fw/$name" ]; then
                found=
                for dir in "$@"; do
                    if [ -e "$dir/$name" ]; then found="$dir/$name"; break; fi
                done
                [ -n "$found" ] || { echo "not found: $name (needed by $f)"; exit 1; }
                cp -L "$found" "$fw/$name"
                chmod u+w "$fw/$name"
                install_name_tool -id "@rpath/$name" "$fw/$name"
                echo "added $name"
                added=1
            fi
            want=$(rpath_for "$f")
            if ! otool -l "$f" | grep -A2 LC_RPATH | grep -q "path $want "; then
                install_name_tool -add_rpath "$want" "$f" 2>/dev/null || true
            fi
        done
    done
    [ "$added" = 1 ] && [ "$pass" -lt 10 ] || break
done

# Nothing may still point into the build machine's own folders.
for f in $(machos); do
    if otool -L "$f" | awk 'NR > 1 { print $1 }' | grep -qE '^/(opt/homebrew|usr/local)/'; then
        echo "outside the bundle: $f"
        otool -L "$f"
        exit 1
    fi
done

"$(dirname "$0")/collect-licences.sh" "$app"

codesign --force --deep --sign - "$app"
codesign --verify --deep "$app"
