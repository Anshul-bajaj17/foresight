#!/bin/bash
# Run the on-target tests (tests/target/run_all.sh) on the running VM, after Trimaran's
# scripts/run_target_tests.sh (bcfe765, MIT). Everything printed is also saved as a transcript under
# reports/.
#
# Usage: scripts/run_target_tests.sh [test ...]    default: all of them
# Build first with "make". FS_TEST_ENV="NAME=value ..." sets options of the test scripts on the target (for
# example FS_TEST_ENV="S5_N=100000"). The transcript is reports/target-tests-<date>.txt; FS_REPORT_TAG=<tag>
# gives reports/target-tests-<date>-<tag>.txt (a tag ending in -wip is not kept by git).
# Exit status: 0 if every test passed, 1 otherwise.
set -uo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
. "$ROOT/scripts/env.sh" || exit 1
fs_lock_vm "the target tests${FS_REPORT_TAG:+ ($FS_REPORT_TAG)} $*" || exit 1

DEST="${FS_TARGET_DIR:-/tmp/fs}"
mkdir -p "$ROOT/reports"
REPORT="$ROOT/reports/target-tests-$(date -u +%Y%m%d)${FS_REPORT_TAG:+-$FS_REPORT_TAG}.txt"

run() {
    local ip rc
    echo "== build =="
    if [ -n "$(git -C "$ROOT" status --porcelain -- . ':!reports' 2>/dev/null)" ]; then
        echo "commit: $(git -C "$ROOT" rev-parse --short HEAD 2>/dev/null) with uncommitted changes"
    else
        echo "commit: $(git -C "$ROOT" rev-parse --short HEAD 2>/dev/null)"
    fi
    ip=$("$ROOT/scripts/deploy.sh") || { echo "TARGET TESTS FAIL: deploy"; return 1; }
    fs_scp "$ip" "$ROOT/tests/data/scenarios-equiv.txt" "$DEST/" || { echo "TARGET TESTS FAIL: scp"; return 1; }
    # the host build's digests (make equiv-host), for the tests that compare runs bit for bit (S4, S6)
    # (if it is missing here, any copy left on the target is removed, so that those tests fail with their message)
    if [ -f "$ROOT/build/equiv-host.txt" ]; then
        fs_scp "$ip" "$ROOT/build/equiv-host.txt" "$DEST/" || { echo "TARGET TESTS FAIL: scp"; return 1; }
    else
        echo "build/equiv-host.txt is missing (make equiv-host): S4 and S6 will fail"
        fs_ssh "$ip" "rm -f $DEST/equiv-host.txt" < /dev/null || { echo "TARGET TESTS FAIL: ssh"; return 1; }
    fi
    [ -n "${FS_TEST_ENV:-}" ] && echo "options: $FS_TEST_ENV"
    fs_ssh "$ip" "${FS_TEST_ENV:+env $FS_TEST_ENV }sh $DEST/run_all.sh $*" < /dev/null
    rc=$?
    echo "exit status on target: $rc"
    if [ $rc -eq 0 ]; then
        echo "== result: PASS =="
        return 0
    fi
    echo "== result: FAIL =="
    return 1
}

{
    # the date only, and the licence's label (PLAN.md decision 64: the transcripts print what the public copy shows)
    echo "On-target tests, $(date -u +%Y-%m-%d)"
    echo "# Measured on QNX 8.0 under QEMU, on a Windows laptop under WSL 2. Not representative of hardware."
    run "$@"
} 2>&1 | tee "$REPORT"
rc=${PIPESTATUS[0]}
echo "transcript: ${REPORT#"$ROOT"/}"
exit "$rc"
