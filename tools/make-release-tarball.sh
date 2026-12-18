#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# Source tarball of a tagged release with MicroTeX included (GitHub's own archives
# leave submodules out). Attach the result to the GitHub release.
#   tools/make-release-tarball.sh [ref] [outdir]
set -eu
cd "$(dirname "$0")/.."
ref=${1:-HEAD}
out=${2:-.}
version=$(sed -n 's/^project(midden VERSION \([0-9.]*\).*/\1/p' CMakeLists.txt)
name=midden-$version
microtex=$(git ls-tree "$ref" third_party/microtex | awk '{print $3}')
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
git archive --format=tar --prefix="$name/" "$ref" > "$tmp/main.tar"
git -C third_party/microtex archive --format=tar --prefix="$name/third_party/microtex/" "$microtex" > "$tmp/microtex.tar"
tar -C "$tmp" -xf "$tmp/main.tar"
tar -C "$tmp" -xf "$tmp/microtex.tar"
tar -C "$tmp" --sort=name --owner=0 --group=0 --numeric-owner \
    --mtime="@$(git log -1 --format=%ct "$ref")" -czf "$out/$name.tar.gz" "$name"
sha256sum "$out/$name.tar.gz"
