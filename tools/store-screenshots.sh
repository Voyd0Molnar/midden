#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# Store screenshots: nine per interface language, 1920x1080 (the window at
# 1280x720, scaled 150 %), each of the language's own example project.
# Offscreen: no window appears. The languages run side by side.
#
#   tools/store-screenshots.sh <build folder> <output folder>
#
# The build folder is configured with -DMIDDEN_PACKAGING_TOOLS=ON and holds
# midden and midden-store-shots.
set -eu
build=$1
out=$2
test -x "$build/midden" && test -x "$build/midden-store-shots"
here=$(cd "$(dirname "$0")/.." && pwd)
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
# With the examples beside the program, as when installed: the start page offers them.
mkdir "$work/app"
cp "$build/midden" "$build/midden-store-shots" "$build"/midden_*.qm "$work/app/"
ln -s "$here/examples" "$work/app/examples"
bin=$work/app/midden
shots=$work/app/midden-store-shots
export QT_QPA_PLATFORM=offscreen MIDDEN_MUTE=1 QT_SCALE_FACTOR=1.5
# The program's own light look, whatever the desktop of this machine is.
export QT_QPA_PLATFORMTHEME= XDG_CURRENT_DESKTOP=

# The pictures show Windows, which brings its own dictionaries; here a list of the words of
# the examples stands in for them, so no picture says that a dictionary is missing.
export MIDDEN_DICTIONARIES="$work/dictionaries"
mkdir -p "$MIDDEN_DICTIONARIES"

words() { # <dictionary> <example>
    printf 'SET UTF-8\n' > "$MIDDEN_DICTIONARIES/$1.aff"
    python3 - "$here/examples/$2" > "$MIDDEN_DICTIONARIES/$1.dic" <<'PY'
import pathlib, re, sys
found = set()
for file in pathlib.Path(sys.argv[1]).rglob("*.md"):
    found.update(re.findall(r"[^\W\d_]+(?:['’][^\W\d_]+)*", file.read_text(encoding="utf-8")))
print(len(found), *sorted(found), sep="\n")
PY
}
words en_GB Mill-example
words pl_PL Kant-przyklad
words ru_RU Solovyov-primer
words da_DK Kierkegaard-eksempel

# Only these fonts, so that the pictures do not depend on what else is installed. Chinese and
# Japanese share characters but not their shapes: each gets the Source Han Sans of its region.
fonts() { # <lang>
    region=CN
    [ "$1" = ja ] && region=JP
    {
        printf '<?xml version="1.0"?>\n<!DOCTYPE fontconfig SYSTEM "urn:fontconfig:fonts.dtd">\n<fontconfig>\n'
        printf '<include>/etc/fonts/fonts.conf</include>\n<selectfont>\n<rejectfont>\n'
        for scalable in true false; do
            printf '<pattern><patelt name="scalable"><bool>%s</bool></patelt></pattern>\n' $scalable
        done
        printf '</rejectfont>\n<acceptfont>\n'
        for family in "Noto Sans" "Noto Serif" "Noto Sans Mono" "Noto Sans Math" "Noto Sans Symbols" "Noto Sans Symbols 2" \
            "Source Han Sans $region"; do
            printf '<pattern><patelt name="family"><string>%s</string></patelt></pattern>\n' "$family"
        done
        printf '</acceptfont>\n</selectfont>\n</fontconfig>\n'
    } > "$work/fonts-$1.conf"
    test -n "$(FONTCONFIG_FILE="$work/fonts-$1.conf" fc-list "Source Han Sans $region")" ||
        { echo "$1: Source Han Sans $region is not installed" >&2; exit 1; }
}

language() { # lang example chapter citation conclusion search dark
    lang=$1
    p=$work/$lang
    s=$out/$lang
    cp -R "$here/examples/$2" "$p"
    rm -rf "$p/.midden"
    mkdir -p "$s"
    fonts "$lang"
    export FONTCONFIG_FILE="$work/fonts-$lang.conf"
    run() { "$bin" --lang "$lang" --size 1280x720 "$@" >/dev/null 2>&1; }
    run --file "text/$3" --screenshot "$s/1-writing.png" "$p"
    run --file "text/$3" --citation "$4" --screenshot "$s/2-source.png" "$p"
    run --conclusion "$5" --screenshot "$s/3-conclusions.png" "$p"
    run --map --screenshot "$s/4-map.png" "$p"
    run --search "$6" --screenshot "$s/5-search.png" "$p"
    run --theme "Slate Dark" --file "text/$7" --screenshot "$s/6-dark.png" "$p"
    run --screenshot "$s/7-start.png"
    "$shots" "$lang" "$p" "text/$3" 1 "$s/8-menu.png" "$s/9-shortcuts.png" >/dev/null 2>&1
    echo "$lang: $(ls "$s" | wc -l) pictures"
}

# language | example | chapter | n-th citation | conclusion | search | chapter in the dark theme
pids=
while IFS='|' read -r lang example chapter citation conclusion search dark; do
    [ -n "$lang" ] || continue
    language "$lang" "$example" "$chapter" "$citation" "$conclusion" "$search" "$dark" </dev/null &
    pids="$pids $!"
done <<'TABLE'
en|Mill-example|02-fallibility.md|1|to-silence-an-opinion-is-to|infallibility|03-persecution.md
pl|Kant-przyklad|02-dobra-wola.md|2|wartosc-dobrej-woli-nie-zalezy-od|dobra wola|03-obowiazek.md
ru|Solovyov-primer|02-lestnica.md|3|смысл-половой-любви-не-в-размножении|любовь|03-hitrost-prirody.md
da|Kierkegaard-eksempel|02-a-og-b.md|1|enten-eller-er-for-b-ikke|Valget|03-valget.md
zh_CN|Mengzi-shili|02-bianlun.md|3|人性本善-如水之就下|人性|03-xiuyang.md
ja|Nishida-rei|02-katsudosetsu.md|3|善とは意志の発展完成-即ち理想の実現である|人格|03-jinkakuteki-zen.md
TABLE
failed=0
for pid in $pids; do
    wait "$pid" || failed=1
done
exit $failed
