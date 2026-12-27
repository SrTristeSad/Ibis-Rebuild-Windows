#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-only
set -euo pipefail
root="$(cd "$(dirname "$0")/.." && pwd)"
cd "$root"
expected="$(sed -n 's/^tree=//p' UPSTREAM.lock)"
actual="$(git rev-parse HEAD:upstream/krita)"
[[ "$expected" =~ ^[0-9a-f]{40}$ && "$actual" == "$expected" ]] || {
    echo "Krita tree mismatch: expected $expected, found $actual" >&2
    exit 1
}
git diff --quiet HEAD -- upstream/krita || { echo 'Krita source modified' >&2; exit 1; }
[[ -z "$(git ls-files --others --exclude-standard upstream/krita)" ]] || { echo 'Unexpected Krita files' >&2; exit 1; }
echo "Verified original Krita tree $actual"
