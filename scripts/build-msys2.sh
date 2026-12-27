#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-only
set -euo pipefail
[[ "${MSYSTEM:-}" == CLANG64 ]] || { echo 'Open MSYS2 CLANG64.' >&2; exit 1; }
root="$(cd "$(dirname "$0")/.." && pwd)"
bash "$root/scripts/prepare-source.sh"
work="$root/.msys-build"
mkdir -p "$work" "$root/artifacts"
cd "$work"
recipe_commit=f90165f34bf6c68090d3c3e779b5d28372ae1050
url="https://raw.githubusercontent.com/msys2/MINGW-packages/$recipe_commit/mingw-w64-krita"
fetch() { curl -fsSL --retry 3 "$url/$1" -o "$1"; }
fetch PKGBUILD
echo 'b0b94ee82f98ad372edb6070a5fbb0fed9b4858d437fafc0519ac0d76de204bb  PKGBUILD' | sha256sum -c -
grep -qx 'pkgver=6.0.4.1' PKGBUILD
for patch in 001-mingw-interface-conflict.patch 002-exiv2-missing-wpath.patch \
             003-use-default-abi-version.patch 005-no-installer.patch \
             006-fix-kf-flag-conflict.patch 007-fix-missing-standard-includes.patch \
             008-workaround-clang-inherited-constructor-crash.patch; do
    fetch "$patch"
done
# The vendor source is immutable; MSYS2 portability patches apply ONLY in
# makepkg's extracted build copy. Attach the independent executable through CMake.
archive=krita-6.0.4.1.tar.xz
git -C "$root" archive --format=tar --prefix=krita-6.0.4.1/ HEAD:upstream/krita | xz -T2 -3 > "${archive}.tmp"
mv "${archive}.tmp" "$archive"
digest="$(sha256sum "$archive" | cut -d' ' -f1)"
export REBUILD_HOOK="$(cygpath -m "$root/cmake/AttachRebuild.cmake")"
# Insert the hook at the one known configure argument in the verified recipe.
python3 - <<'PY'
from pathlib import Path
p = Path("PKGBUILD")
s = p.read_text()
needle = "    -DBUILD_WITH_QT6=ON \\" + "\n"
assert s.count(needle) == 1
s = s.replace(needle, needle + '    -DCMAKE_PROJECT_krita_INCLUDE="${REBUILD_HOOK}" \\' + "\n")
p.write_text(s)
PY
cat >> PKGBUILD <<'RECIPE'

pkgname="${MINGW_PACKAGE_PREFIX}-rebuild-studio-dev"
pkgdesc='Independent Rebuild Studio application with native Krita libraries'
conflicts=("${MINGW_PACKAGE_PREFIX}-krita")
RECIPE
printf 'source[0]=%s\nsha256sums[0]=%s\n' "$archive" "$digest" >> PKGBUILD
export MINGW_ARCH=clang64
export CMAKE_BUILD_PARALLEL_LEVEL="${CMAKE_BUILD_PARALLEL_LEVEL:-2}"
makepkg-mingw --syncdeps --noconfirm --cleanbuild --force --noprogressbar
shopt -s nullglob
packages=(mingw-w64-clang-x86_64-rebuild-studio-dev-*.pkg.tar.zst)
(( ${#packages[@]} == 1 )) || { echo 'Expected one development package' >&2; exit 1; }
pacman -U --noconfirm "${packages[0]}"
test -s "$MINGW_PREFIX/bin/rebuild-studio.exe"
test -s "$MINGW_PREFIX/bin/rebuild-engine-smoke.exe"
QT_QPA_PLATFORM=offscreen timeout 90s "$MINGW_PREFIX/bin/rebuild-engine-smoke.exe" 2>&1 | tee "$root/artifacts/engine-smoke.txt"
cp "${packages[0]}" "$root/artifacts/"
