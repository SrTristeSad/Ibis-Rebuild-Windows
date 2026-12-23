#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-only
# Build using the MSYS2 packaging recipe and its existing Windows fixes.
# Use a disposable CLANG64 environment; this installs build dependencies.
set -euo pipefail
[[ "${MSYSTEM:-}" == CLANG64 ]] || { echo 'Open the MSYS2 CLANG64 shell.' >&2; exit 1; }
root="$(cd "$(dirname "$0")/.." && pwd)"
work="$root/.msys-build"
mkdir -p "$work" "$root/artifacts"
cd "$work"
recipe_commit=f90165f34bf6c68090d3c3e779b5d28372ae1050
url="https://raw.githubusercontent.com/msys2/MINGW-packages/$recipe_commit/mingw-w64-krita"
fetch() { curl -fsSL --retry 3 "$url/$1" -o "$1"; }
fetch PKGBUILD
echo 'b0b94ee82f98ad372edb6070a5fbb0fed9b4858d437fafc0519ac0d76de204bb  PKGBUILD' | sha256sum -c -
# The pinned PKGBUILD uses this release tarball and verifies all patch hashes
# via makepkg before running prepare().
grep -qx 'pkgver=6.0.4.1' PKGBUILD
for patch in 001-mingw-interface-conflict.patch 002-exiv2-missing-wpath.patch \
             003-use-default-abi-version.patch 005-no-installer.patch \
             006-fix-kf-flag-conflict.patch 007-fix-missing-standard-includes.patch \
             008-workaround-clang-inherited-constructor-crash.patch; do
    fetch "$patch"
done

# Keep the upstream recipe intact except for the developer package name and
# an additional checked patch series appended to prepare().
sed -i 's/^prepare() {/prepare_upstream() {/' PKGBUILD
grep -qx 'prepare_upstream() {' PKGBUILD
cat >> PKGBUILD <<'RECIPE'

pkgname="${MINGW_PACKAGE_PREFIX}-rebuild-studio-dev"
pkgdesc='Experimental Studio interface on the Krita drawing engine'
conflicts=("${MINGW_PACKAGE_PREFIX}-krita")
RECIPE
for patch in "$root"/patches/*.patch; do
    name="$(basename "$patch")"
    cp "$patch" "$name"
    digest="$(sha256sum "$name" | cut -d' ' -f1)"
    printf "source+=('%s')\nsha256sums+=('%s')\n" "$name" "$digest" >> PKGBUILD
done
cat >> PKGBUILD <<'RECIPE'

prepare() {
    prepare_upstream
    for studio_patch in "${srcdir}"/[0-9][0-9][0-9][0-9]-*.patch; do
        patch --batch --forward -p1 -i "$studio_patch"
    done
}
RECIPE
export MINGW_ARCH=clang64
export CMAKE_BUILD_PARALLEL_LEVEL="${CMAKE_BUILD_PARALLEL_LEVEL:-2}"
# --syncdeps resolves the recipe's native Qt6/KDE dependencies.
# No unverified downloads or prebuilt Krita executable are substituted.
makepkg-mingw --syncdeps --noconfirm --cleanbuild --force --noprogressbar
shopt -s nullglob
packages=(mingw-w64-clang-x86_64-rebuild-studio-dev-*.pkg.tar.zst)
(( ${#packages[@]} == 1 )) || { echo 'Expected one development package' >&2; exit 1; }
cp "${packages[0]}" "$root/artifacts/"
# Install on this disposable build environment and exercise the real console entrypoint.
pacman -U --noconfirm "${packages[0]}"
test -s "$MINGW_PREFIX/bin/krita.exe"
test -s "$MINGW_PREFIX/bin/krita.com"
timeout 90s "$MINGW_PREFIX/bin/krita.com" --version | tee "$root/artifacts/version.txt"
grep -F '6.0.4.1' "$root/artifacts/version.txt"
