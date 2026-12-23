#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# Writes the licences of the Homebrew libraries in the bundle to
# Contents/Resources/licenses/homebrew: the texts each package installs, and
# VERSIONS.txt with every package's version, licence and source address.
# Run by complete-bundle.sh, before the bundle is signed. Needs brew and jq.
#   packaging/macos/collect-licences.sh MIDDEN.app
set -eu
app=$1
fw="$app/Contents/Frameworks"
out="$app/Contents/Resources/licenses/homebrew"
cellar=$(brew --cellar)
mkdir -p "$out"

formulas=
for f in "$fw"/*; do
    name=$(basename "$f")
    case $name in libKF6*) continue ;; esac # built from KDE's source: THIRD-PARTY-NOTICES.txt
    # .../Cellar/<formula>/<version>/lib/<library>
    found=
    for path in "$cellar"/*/*/lib/"$name"; do
        if [ -e "$path" ]; then found=$path; break; fi
    done
    [ -n "$found" ] || { echo "no Homebrew package has $name"; exit 1; }
    rest=${found#"$cellar"/}
    formula=${rest%%/*}
    case " $formulas " in *" $formula "*) continue ;; esac
    formulas="$formulas $formula"
    keg=$cellar/$formula/$(echo "$rest" | cut -d/ -f2)
    for text in "$keg"/LICEN* "$keg"/COPYING* "$keg"/COPYRIGHT* "$keg"/NOTICE* "$keg"/LICENSES/*; do
        [ -f "$text" ] || continue
        mkdir -p "$out/$formula"
        cp -L "$text" "$out/$formula/$(basename "$text")"
        chmod u+w "$out/$formula/$(basename "$text")"
    done
    [ -d "$out/$formula" ] || echo "note: $formula installs no licence text"
done

# shellcheck disable=SC2086 # a list of names
brew info --json=v2 $formulas |
    jq -r '.formulae[] | "\(.name) \(.installed[0].version // .versions.stable)\n  Licence: \(.license)\n  Source:  \(.urls.stable.url)\n"' \
        > "$out/VERSIONS.txt"
[ "$(grep -c '^  Source:  http' "$out/VERSIONS.txt")" = "$(echo $formulas | wc -w | tr -d ' ')" ] ||
    { echo "VERSIONS.txt is not complete"; cat "$out/VERSIONS.txt"; exit 1; }
cat "$out/VERSIONS.txt"
