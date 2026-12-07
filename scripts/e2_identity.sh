#!/bin/bash
# The identity of the tree and of the build that E2 judges (viewer/DESIGN.md 3.2), one field per line:
#
#   commit=<HEAD, 40 hex>
#   changes=yes|no             whether the tree has changes not committed
#   changes_sha256=<64 hex>    the sha256 of those changes: git diff HEAD --binary, then each file not tracked
#                              (and not ignored) with its sha256, so that two trees with different changes on one
#                              commit differ
#   fs_equiv_sha256=<64 hex>   build/host/fs_equiv
#   scenarios_sha256=<64 hex>  tests/data/scenarios-equiv.txt
#   reference_sha256=<64 hex>  tests/data/reference-equiv.txt
#
#   scripts/e2_identity.sh
#
# reports/ and viewer/screenshots/ are left out of the changes: a recording and the viewer test write there.
# scripts/equiv_host.sh keeps this with its result (build/equiv-host.id); scripts/record_scenes.sh records only
# when it is the current one, and writes it into the stream. Exit 2 when it cannot be made.
set -u -o pipefail
cd "$(dirname "$0")/.." || exit 2
commit=$(git rev-parse --verify HEAD 2>/dev/null) || { echo "e2_identity: not a git checkout" >&2; exit 2; }
for f in build/host/fs_equiv tests/data/scenarios-equiv.txt tests/data/reference-equiv.txt; do
    [ -f "$f" ] || { echo "e2_identity: $f is missing" >&2; exit 2; }
done
ex=(':(exclude)reports' ':(exclude)viewer/screenshots')
status=$(git status --porcelain --untracked-files=all -- . "${ex[@]}") || exit 2
changes=no
[ -n "$status" ] && changes=yes
diffsum=$({
    git -c core.quotepath=off diff --no-color --no-ext-diff --no-textconv --binary HEAD -- . "${ex[@]}" || exit 2
    git ls-files --others --exclude-standard -z -- . "${ex[@]}" | sort -z | xargs -0 -r sha256sum -- || exit 2
} | sha256sum | cut -c1-64) || exit 2
sha() { sha256sum < "$1" | cut -c1-64; }
echo "commit=$commit"
echo "changes=$changes"
echo "changes_sha256=$diffsum"
echo "fs_equiv_sha256=$(sha build/host/fs_equiv)"
echo "scenarios_sha256=$(sha tests/data/scenarios-equiv.txt)"
echo "reference_sha256=$(sha tests/data/reference-equiv.txt)"
