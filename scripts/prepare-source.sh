#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-only
set -euo pipefail
root="$(cd "$(dirname "$0")/.." && pwd)"
cd "$root"
expected="$(sed -n 's/^commit=//p' UPSTREAM.lock)"
entry="$(git ls-tree HEAD -- upstream/krita)"
if [[ "$entry" == 040000\ tree\ * ]]; then
    # Ordinary tracked files: no fetch, patch replay or reset of edits.
    test -s upstream/krita/CMakeLists.txt
    test -s upstream/krita/COPYING
    test -s upstream/krita/libs/ui/KisStudioActionAdapter.cpp
    test -s tests/reference/krita5-upstream.xmlgui
    [[ ! -e upstream/krita/.git ]] || { echo 'Unexpected nested Git repository' >&2; exit 1; }
    echo 'Krita source is included; ready to build.'
    exit 0
fi
# Compatibility while the one-time migration is pending.
[[ "$entry" == "160000 commit $expected"$'\t'upstream/krita ]] || { echo 'Unexpected source tree' >&2; exit 1; }
git submodule update --init --depth 1 -- upstream/krita
actual="$(git -C upstream/krita rev-parse HEAD)"
[[ "$actual" == "$expected" ]] || { echo "Unexpected upstream revision: $actual" >&2; exit 1; }
for patch in "$root"/patches/*.patch; do
    if git -C upstream/krita apply --check "$patch"; then
        git -C upstream/krita apply "$patch"
    elif git -C upstream/krita apply --reverse --check "$patch"; then
        echo "Already applied: $(basename "$patch")"
    else
        echo "Cannot apply $(basename "$patch"); inspect the source first." >&2
        exit 1
    fi
done
git -C upstream/krita diff --check
