#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-only
# Compiles the adapter against matching release DLLs, then runs the functional
# suite and the independent editor UI with installed native plugins and resources.
set -euo pipefail
[[ "${MSYSTEM:-}" == CLANG64 ]] || { echo 'Open MSYS2 CLANG64.' >&2; exit 1; }
root="$(cd "$(dirname "$0")/.." && pwd)"
bash "$root/scripts/prepare-source.sh"
bash "$root/scripts/check-msys2-recipe.sh"
work="$root/.msys-validation"
mkdir -p "$work" "$root/artifacts"
rm -rf "$work/source" "$work/build"
bash "$root/scripts/prepare-windows-source.sh" "$work/source"
cd "$work"
MINGW_PACKAGE_PREFIX=mingw-w64-clang-x86_64
source "$root/scripts/msys2-recipe/PKGBUILD"
# The rolling MSYS2 repository may now offer a newer Krita than the pinned
# source. Install its other dependencies normally, then fetch the exact
# signed binary release from the official package archive.
pacman -S --needed --noconfirm "${depends[@]}" "${makedepends[@]}" "${MINGW_PACKAGE_PREFIX}-qt6-multimedia"
expected="$pkgver-$pkgrel"
installed="$(pacman -Q "$pkgname" 2>/dev/null | awk '{print $2}' || true)"
if [[ "$installed" != "$expected" ]]; then
    package="$pkgname-$expected-any.pkg.tar.zst"
    url="https://repo.msys2.org/mingw/clang64/$package"
    curl --fail --location --retry 5 --retry-all-errors --output "$package" "$url"
    curl --fail --location --retry 5 --retry-all-errors --output "$package.sig" "$url.sig"
    # pacman-key's shell permission check can fail on Windows even when
    # pacman successfully verifies packages. Require a trusted signature
    # directly in the local-file installation transaction instead. Keep
    # the system configuration and trusted keyring unchanged.
    awk '
        /^[[:space:]]*LocalFileSigLevel[[:space:]]*=/ { next }
        { print }
        /^[[:space:]]*\[options\][[:space:]]*$/ {
            print "LocalFileSigLevel = Required TrustedOnly"
        }
    ' /etc/pacman.conf > "$work/pacman-pinned.conf"
    grep -qx 'LocalFileSigLevel = Required TrustedOnly' "$work/pacman-pinned.conf"
    pacman --config "$work/pacman-pinned.conf" -U --noconfirm "$package"
fi
installed="$(pacman -Q "$pkgname" | awk '{print $2}')"
[[ "$installed" == "$expected" ]] || { echo "Engine version mismatch: $installed, expected $expected" >&2; exit 1; }
printf 'Krita native package: %s %s\n' "$pkgname" "$installed" | tee "$root/artifacts/native-engine-version.txt"
MSYS2_ARG_CONV_EXCL="-DCMAKE_INSTALL_PREFIX=" cmake -S source -B build -GNinja \
    -DCMAKE_INSTALL_PREFIX="$(cygpath -m "$MINGW_PREFIX")" \
    -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_STANDARD=17 \
    -DBUILD_TESTING=OFF -DBUILD_WITH_QT6=ON -DALLOW_UNSTABLE=QT6 \
    -DENABLE_UPDATERS=OFF -DPython_EXECUTABLE="$MINGW_PREFIX/bin/python" \
    -DCMAKE_INSTALL_DATAROOTDIR=share \
    -DCMAKE_PROJECT_krita_INCLUDE="$(cygpath -m "$root/cmake/AttachRebuild.cmake")" \
    -DREBUILD_VALIDATE_INSTALLED=ON 2>&1 | tee "$root/artifacts/adapter-configure.txt"
cmake --build build --target rebuild-engine-smoke rebuild-studio rebuild-ui-smoke --parallel 2 2>&1 | tee "$root/artifacts/adapter-build.txt"
exe="$(find build -name rebuild-engine-smoke.exe -type f -print -quit)"
test -s "$exe"
cp "$exe" "$MINGW_PREFIX/bin/rebuild-engine-smoke.exe"
for target in rebuild-studio rebuild-ui-smoke; do
    binary="$(find build -name "$target.exe" -type f -print -quit)"
    test -s "$binary"
    cp "$binary" "$MINGW_PREFIX/bin/$target.exe"
done
# Native Python retains the actual Windows process exit codes and runs
# the independent groups even after an assertion or a crash in one group.
run_smoke() {
    "$MINGW_PREFIX/bin/python.exe" "$(cygpath -m "$root/scripts/run-windows-smoke.py")" \
        "$(cygpath -m "$MINGW_PREFIX/bin/rebuild-engine-smoke.exe")" \
        "$(cygpath -m "$1")"
}
run_ui_smoke() {
    REBUILD_UI_SCREENSHOT="$(cygpath -m "$root/artifacts/workspace-preview.png")" \
    "$MINGW_PREFIX/bin/python.exe" "$(cygpath -m "$root/scripts/run-windows-smoke.py")" \
        "$(cygpath -m "$MINGW_PREFIX/bin/rebuild-ui-smoke.exe")" \
        "$(cygpath -m "$1")"
}
status=0
run_smoke "$root/artifacts/engine-smoke.txt" || status=$?
if [[ "$status" == 0 ]]; then
    run_ui_smoke "$root/artifacts/interface-smoke.txt"
    PAINT_CAPTURE_DIR="$(cygpath -m "$root/artifacts")" QT_QPA_PLATFORM=offscreen "$MINGW_PREFIX/bin/rebuild-studio.exe" --native-smoke 2>&1 | tee "$root/artifacts/native-interface.txt"
    exit 0
fi
# Only a real failure before entering main() warrants rebuilding the
# archived native DLLs. Do not retry functional failures or runner errors.
if [[ "$status" != 125 ]]; then
    exit "$status"
fi
echo 'Archived engine failed before main; rebuilding native libraries from the pinned source.'
cmake -S source -B build -DREBUILD_VALIDATE_INSTALLED=OFF 2>&1 | tee "$root/artifacts/source-configure.txt"
cmake --build build --target rebuild-native-validation --parallel 4 2>&1 | tee "$root/artifacts/source-build.txt"
# All native shared libraries were built against the same current Qt/KF
# toolchain. Use only the matching, freshly built plugin modules for tests;
# the installed archive provides the original resource bundles.
find build/bin -maxdepth 1 -type f -iname '*.dll' -exec cp -f '{}' "$MINGW_PREFIX/bin/" ';'
mkdir -p "$work/native-plugins"
while IFS= read -r dll; do
    dll="${dll%$'\r'}"
    [[ -n "$dll" ]] || continue
    cp -f "$(cygpath -u "$dll")" "$work/native-plugins/"
done < build/rebuild-validation-plugins.txt
export KRITA_PLUGIN_PATH="$(cygpath -m "$work/native-plugins")"
cp -f build/bin/rebuild-engine-smoke.exe "$MINGW_PREFIX/bin/rebuild-engine-smoke.exe"
run_smoke "$root/artifacts/source-engine-smoke.txt"

cp -f build/bin/rebuild-ui-smoke.exe "$MINGW_PREFIX/bin/rebuild-ui-smoke.exe"
run_ui_smoke "$root/artifacts/source-interface-smoke.txt"
cp -f build/bin/rebuild-studio.exe "$MINGW_PREFIX/bin/rebuild-studio.exe"
PAINT_CAPTURE_DIR="$(cygpath -m "$root/artifacts")" QT_QPA_PLATFORM=offscreen "$MINGW_PREFIX/bin/rebuild-studio.exe" --native-smoke 2>&1 | tee "$root/artifacts/native-interface.txt"
