#!/bin/bash
# The identity of the tree and of the QNX build that E3 and E4 judge (scripts/run_step.sh) and that the five scenes are
# recorded with on QNX (scripts/record_scenes_qnx.sh; decision 37), one field per line: scripts/e2_identity.sh's six
# fields (the commit, whether the tree has changes and their sha256, the sha256 of build/host/fs_equiv and of the
# scenario and reference files), then
#
#   target_sha256=<64 hex>   the sha256 of sha256sum's lines for the QNX programs that compute a run and record it,
#                            build/x86_64/fs_sim, fs_loop, fs_ai, fs_fault and fs_rec, in that order
#
#   scripts/step_identity.sh
#
# Exit 2 when it cannot be made.
set -u -o pipefail
cd "$(dirname "$0")/.." || exit 2
scripts/e2_identity.sh || exit 2
for p in fs_sim fs_loop fs_ai fs_fault fs_rec; do
    [ -f "build/x86_64/$p" ] || { echo "step_identity: build/x86_64/$p is missing" >&2; exit 2; }
done
t=$(cd build/x86_64 && sha256sum fs_sim fs_loop fs_ai fs_fault fs_rec | sha256sum | cut -c1-64) || exit 2
echo "target_sha256=$t"
