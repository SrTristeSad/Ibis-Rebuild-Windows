#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-only
set -euo pipefail
root="$(cd "$(dirname "$0")/.." && pwd)"
cd "$root"
expected="$(sed -n 's/^commit=//p' UPSTREAM.lock)"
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
