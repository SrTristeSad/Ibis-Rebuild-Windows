#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-only
# Compiles the adapter against matching release DLLs, then runs the functional
# suite with installed native plugins and resources. No editor UI is built.
set -euo pipefail
[[ "${MSYSTEM:-}" == CLANG64 ]] || { echo 'Open MSYS2 CLANG64.' >&2; exit 1; }
root="$(cd "$(dirname "$0")/.." && pwd)"
bash "$root/scripts/prepare-source.sh"
bash "$root/scripts/check-msys2-recipe.sh"
work="$root/.msys-validation"
mkdir -p "$work" "$root/artifacts"
rm -rf "$work/source" "$work/build"
mkdir -p "$work/source"
cd "$work"
MINGW_PACKAGE_PREFIX=mingw-w64-clang-x86_64
source "$root/scripts/msys2-recipe/PKGBUILD"
pacman -S --needed --noconfirm "${depends[@]}" "${makedepends[@]}" "$pkgname"
installed="$(pacman -Q "$pkgname" | awk '{print $2}')"
[[ "$installed" == "$pkgver-$pkgrel" ]] || { echo "Engine version mismatch: $installed, expected $pkgver-$pkgrel" >&2; exit 1; }
git -C "$root" archive HEAD:upstream/krita | tar -xf - -C source
for item in "$root/scripts/msys2-recipe/"*.patch; do
    (cd source; patch --batch -Np1 -i "$item")
done
MSYS2_ARG_CONV_EXCL="-DCMAKE_INSTALL_PREFIX=" cmake -S source -B build -GNinja \
    -DCMAKE_INSTALL_PREFIX="$(cygpath -m "$MINGW_PREFIX")" \
    -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_STANDARD=17 \
    -DBUILD_TESTING=OFF -DBUILD_WITH_QT6=ON -DALLOW_UNSTABLE=QT6 \
    -DENABLE_UPDATERS=OFF -DPython_EXECUTABLE="$MINGW_PREFIX/bin/python" \
    -DCMAKE_INSTALL_DATAROOTDIR=share \
    -DCMAKE_PROJECT_krita_INCLUDE="$(cygpath -m "$root/cmake/AttachRebuild.cmake")" \
    -DREBUILD_VALIDATE_INSTALLED=ON
cmake --build build --target rebuild-engine-smoke --parallel 2 2>&1 | tee "$root/artifacts/adapter-build.txt"
exe="$(find build -name rebuild-engine-smoke.exe -type f -print -quit)"
test -s "$exe"
cp "$exe" "$MINGW_PREFIX/bin/rebuild-engine-smoke.exe"
QT_QPA_PLATFORM=offscreen timeout 180s "$MINGW_PREFIX/bin/rebuild-engine-smoke.exe" 2>&1 | tee "$root/artifacts/engine-smoke.txt"
