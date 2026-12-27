#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-only
# Produce a disposable Windows build tree without modifying the pinned source.
set -euo pipefail
root="$(cd "$(dirname "$0")/.." && pwd)"
[[ $# == 1 ]] || { echo 'Usage: prepare-windows-source.sh EMPTY_DIRECTORY' >&2; exit 1; }
destination="$1"
mkdir -p "$destination"
destination="$(cd "$destination" && pwd)"
[[ -z "$(ls -A "$destination")" ]] || { echo 'Build source destination is not empty' >&2; exit 1; }
bash "$root/scripts/prepare-source.sh"
bash "$root/scripts/check-msys2-recipe.sh"
# The only upstream symlink is a Linux AppImage loader-test fixture. Windows
# tar cannot create it on an ordinary runner. Exclude that exact fixture
# from the extracted build copy, not from the vendored Git tree.
fixture='packaging/linux/appimage/krita-apprun/test-root/usr/libstdcpp-fallback/libstdc++.so.6'
links="$(git -C "$root" ls-tree -r HEAD:upstream/krita | awk '$1=="120000" { sub(/^[^\t]*\t/, ""); print }')"
[[ "$links" == "$fixture" ]] || { echo 'Unexpected upstream symlink inventory; review build extraction' >&2; exit 1; }
git -C "$root" archive HEAD:upstream/krita | tar --exclude="$fixture" -xf - -C "$destination"
for item in "$root/scripts/msys2-recipe/"*.patch; do
    (cd "$destination"; patch --batch -Np1 -i "$item")
done
test -s "$destination/CMakeLists.txt"
echo 'Windows build source prepared; original upstream tree unchanged.'
