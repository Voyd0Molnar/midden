#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# An archive to pass on for Arch Linux: unpack, cd, makepkg -si. It holds a PKGBUILD that
# builds from the release tarball inside it (no network, no tag needed), instructions in
# Polish and the example projects; further project folders given here go in too.
#   tools/make-arch-bundle.sh [outdir] [project folder...]
set -eu
cd "$(dirname "$0")/.."
out=$(cd "${1:-.}" && pwd)
[ $# -gt 0 ] && shift
version=$(sed -n 's/^project(midden VERSION \([0-9.]*\).*/\1/p' CMakeLists.txt)
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
dir=$tmp/midden-$version
mkdir -p "$dir/przyklady"
sh tools/make-release-tarball.sh HEAD "$dir" > /dev/null
sum=$(sha256sum "$dir/midden-$version.tar.gz" | cut -d' ' -f1)
sed -e "s/@VERSION@/$version/g" -e "s/@SHA256@/$sum/" packaging/arch/local/PKGBUILD.in > "$dir/PKGBUILD"
sed -e "s/@VERSION@/$version/g" packaging/arch/local/INSTRUKCJA.txt > "$dir/INSTRUKCJA.txt"
cp -R examples/. "$dir/przyklady/"
for project in "$@"; do
    # The cache in .midden is rebuilt when a project opens.
    cp -R "$project" "$dir/przyklady/"
    rm -rf "$dir/przyklady/$(basename "$project")/.midden"
done
tar -C "$tmp" --sort=name --owner=0 --group=0 --numeric-owner -czf "$out/midden-$version-arch.tar.gz" "midden-$version"
echo "$out/midden-$version-arch.tar.gz"
