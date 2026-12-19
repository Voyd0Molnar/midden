#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# Store screenshots: six per interface language, 1920x1080 (the window at
# 1280x720, scaled 150 %), each of the language's own example project.
# Offscreen: no window appears.
#
#   tools/store-screenshots.sh <midden binary> <output folder>
set -eu
bin=$1
out=$2
here=$(cd "$(dirname "$0")/.." && pwd)
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
export QT_QPA_PLATFORM=offscreen MIDDEN_MUTE=1 QT_SCALE_FACTOR=1.5
# language | example | chapter | n-th citation | conclusion | search | chapter in the dark theme
while IFS='|' read -r lang example chapter citation conclusion search dark; do
    [ -n "$lang" ] || continue
    cp -R "$here/examples/$example" "$work/$lang"
    rm -rf "$work/$lang/.midden"
    mkdir -p "$out/$lang"
    p=$work/$lang
    s=$out/$lang
    run() { "$bin" --lang "$lang" --size 1280x720 "$@" "$p" >/dev/null 2>&1; }
    run --file "text/$chapter" --screenshot "$s/1-writing.png"
    run --file "text/$chapter" --citation "$citation" --screenshot "$s/2-source.png"
    run --conclusion "$conclusion" --screenshot "$s/3-conclusions.png"
    run --map --screenshot "$s/4-map.png"
    run --search "$search" --screenshot "$s/5-search.png"
    run --theme "Slate Dark" --file "text/$dark" --screenshot "$s/6-dark.png"
    echo "$lang: $(ls "$s" | wc -l) pictures"
done <<'TABLE'
en|Mill-example|02-fallibility.md|1|to-silence-an-opinion-is-to|infallibility|03-persecution.md
pl|Kant-przyklad|02-dobra-wola.md|2|wartosc-dobrej-woli-nie-zalezy-od|dobra wola|03-obowiazek.md
ru|Solovyov-primer|02-lestnica.md|3|смысл-половой-любви-не-в-размножении|любовь|03-hitrost-prirody.md
da|Kierkegaard-eksempel|02-a-og-b.md|1|enten-eller-er-for-b-ikke|Valget|03-valget.md
zh_CN|Mengzi-shili|02-bianlun.md|3|人性本善-如水之就下|人性|03-xiuyang.md
ja|Nishida-rei|02-katsudosetsu.md|3|善とは意志の発展完成-即ち理想の実現である|人格|03-jinkakuteki-zen.md
TABLE
