#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-only
# One-time import of the exact pinned Krita source. Run in a clean main checkout.
# Changes are staged only; the caller reviews/commits/pushes them.
set -euo pipefail
root="$(cd "$(dirname "$0")/.." && pwd)"
cd "$root"
pin="$(sed -n 's/^commit=//p' UPSTREAM.lock)"
url="$(sed -n 's/^repository=//p' UPSTREAM.lock)"
[[ "$pin" =~ ^[0-9a-f]{40}$ ]] || { echo 'Invalid pinned revision' >&2; exit 1; }
[[ "$url" == https://github.com/KDE/krita.git ]] || { echo 'Unexpected upstream repository' >&2; exit 1; }
entry="$(git ls-tree HEAD -- upstream/krita)"
if [[ "$entry" == 040000\ tree\ * ]]; then
    echo 'Krita is already tracked as source files.'
    exit 0
fi
[[ "$entry" == "160000 commit $pin"$'\t'upstream/krita ]] || { echo 'Unexpected existing source reference' >&2; exit 1; }
[[ -z "$(git status --porcelain)" ]] || { echo 'Use a clean checkout; no local changes will be overwritten.' >&2; exit 1; }
if [[ -d upstream/krita && -n "$(find upstream/krita -mindepth 1 -maxdepth 1 -print -quit)" ]]; then
    echo 'Submodule is populated; use a fresh clone without submodules.' >&2
    exit 1
fi

git fetch --depth 1 --no-tags "$url" "$pin"
[[ "$(git rev-parse FETCH_HEAD)" == "$pin" ]] || { echo 'Fetched a different revision' >&2; exit 1; }
# The pinned tree is self-contained. Reject nested submodules and files too
# large for GitHub rather than silently importing an incomplete snapshot.
git ls-tree -r -l "$pin" | awk '
    $1 == "160000" { print "Nested gitlink:", $0; bad=1 }
    $2 == "blob" && $4 > 104857600 { print "Oversize blob:", $0; bad=1 }
    END { exit bad }
'

mkdir -p tests/reference
git show "$pin:krita/krita5.xmlgui" > tests/reference/krita5-upstream.xmlgui
git add tests/reference/krita5-upstream.xmlgui
git rm --cached -- upstream/krita
git rm -- .gitmodules
git read-tree --prefix=upstream/krita/ -u "$pin^{tree}"

# The published adaptation becomes ordinary, directly editable C++/Qt files.
for patch in "$root"/patches/*.patch; do
    git apply --index --check --directory=upstream/krita "$patch"
    git apply --index --directory=upstream/krita "$patch"
done
git diff --cached --check -- upstream/krita/libs/ui/KisStudioActionAdapter.cpp
test -s upstream/krita/CMakeLists.txt
test -s upstream/krita/COPYING
test -s upstream/krita/libs/ui/KisStudioActionAdapter.cpp
python3 tests/test_studio_contract.py upstream/krita
echo "Staged $(git ls-files upstream/krita | wc -l) tracked Krita files, including the existing Studio adaptation."
