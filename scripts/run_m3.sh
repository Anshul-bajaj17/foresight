#!/bin/bash
# M3 on the VM (PLAN.md 8): the AI's own work per cycle. tests/timing/fs_m3.c runs foresight's AI
# (fs_fit_reflex: its drive, the street's thresholds, the imagined futures and the fit) on the inputs of
# every cycle recorded from the reference's closed-loop runs, and the other vehicles' AI (the network once),
# at the AI's priority (20, round robin; PLAN.md 2.1), with 1 and 4 worker threads (decision 13). The
# target's build of the AI's code is -O3 -mavx2 (decision 13). Each cycle's result is also checked against
# the reference's. Everything printed is saved as a transcript under reports/, the raw samples beside it.
#
#   scripts/run_m3.sh            (make m3 builds first, then runs this)
#
# FS_M3_REPEATS: times each recorded cycle is timed (default 3). FS_REPORT_TAG: as in stage0.sh.
set -u
ROOT=$(cd "$(dirname "$0")/.." && pwd)
# shellcheck source=env.sh
. "$ROOT/scripts/env.sh" || exit 1
fs_lock_vm "scripts/run_m3.sh${FS_REPORT_TAG:+ ($FS_REPORT_TAG)}" || exit 1

STAMP=$(date -u +%Y%m%d)${FS_REPORT_TAG:+-$FS_REPORT_TAG}
REPORT="$ROOT/reports/m3-$STAMP.txt"
N="${FS_M3_REPEATS:-3}"
DATA="$ROOT/build/data"
STRIP="$ROOT/build/m3-data"
mkdir -p "$ROOT/reports" "$STRIP"

run() {
    local ip t out status=0
    echo "M3, the AI's own work per cycle (PLAN.md 8), $(date -u '+%Y-%m-%d %H:%M:%S UTC')"
    echo "commit: $(git -C "$ROOT" rev-parse --short HEAD)$( [ -n "$(git -C "$ROOT" status --porcelain -- . ':!reports')" ] && echo ' with uncommitted changes')"
    echo "Measured on QNX 8.0 under QEMU, on a Windows laptop under WSL 2. Not representative of hardware."
    echo "It times this project's own code only (tests/timing/fs_m3.c with the port of foresight's AI, the"
    echo "network, the copies of musl's maths and the port of NumPy's tanh). Inputs: every cycle of foresight's"
    echo "AI recorded from the Python reference's closed-loop runs (tools/record_inputs.py reflex; the runs in"
    echo "build/data/h9_runs.txt), each timed on its own, $N times."
    echo
    [ -x "$ROOT/build/x86_64/fs_m3" ] || { echo "M3 FAIL: build/x86_64/fs_m3 missing (run make m3)"; return 1; }
    [ -f "$DATA/h6_reflex.bin" ] || { echo "M3 FAIL: $DATA/h6_reflex.bin missing (tools/record_inputs.py reflex)"; return 1; }
    sha256sum --quiet -c "$ROOT/tests/data/build-data.sha256" || { echo "M3 FAIL: build/data is not the recorded one"; return 1; }
    # the cycles' inputs and results without the futures' samples (fs_m3 does not read them): smaller to copy
    python3 "$ROOT/tools/strip_reflex.py" "$DATA/h6_reflex.bin" "$STRIP/h6_reflex.bin" || { echo "M3 FAIL: strip"; return 1; }
    cp "$DATA/h6_scenarios.txt" "$STRIP/" || return 1
    cat "$DATA/h9_runs.txt"
    echo

    ip=$(fs_vm_ip) || { echo "M3 FAIL: VM not reachable (is scripts/vm-run.sh running?)"; return 1; }
    fs_ssh "$ip" uname -a || { echo "M3 FAIL: ssh"; return 1; }
    # nothing of the target's own system state is printed (PLAN.md 12, the public cut)
    # the inputs (49 MB) go to /dev/shmem, not to /tmp
    fs_ssh "$ip" "mkdir -p /tmp/fs" || { echo "M3 FAIL: mkdir"; return 1; }
    fs_scp "$ip" "$ROOT/build/x86_64/fs_m3" /tmp/fs/ || { echo "M3 FAIL: scp"; return 1; }
    fs_scp "$ip" "$STRIP/h6_reflex.bin" "$STRIP/h6_scenarios.txt" /dev/shmem/ || { echo "M3 FAIL: scp"; return 1; }
    echo
    digests=""
    for t in 1 4; do
        echo "\$ /tmp/fs/fs_m3 -t $t -n $N -d /dev/shmem -o /tmp/fs/m3-raw-t$t.txt"
        out=$(fs_ssh "$ip" "/tmp/fs/fs_m3 -t $t -n $N -d /dev/shmem -o /tmp/fs/m3-raw-t$t.txt") || status=1
        echo "$out"
        digests="$digests$(echo "$out" | sed -n 's/^digest of every cycle.s reflex: //p')"$'\n'
        fs_scp_from "$ip" "/tmp/fs/m3-raw-t$t.txt" "$ROOT/reports/m3-$STAMP-raw-t$t.txt" || status=1
        echo
    done
    # the host's build computes the same bits (its times are not printed: host timings are never shown
    # beside QNX ones)
    out=$("$ROOT/build/host/fs_m3" -t 4 -n 1 -d "$STRIP") || status=1
    host=$(echo "$out" | sed -n 's/^digest of every cycle.s reflex: //p')
    echo "host build (build/host/fs_m3, nothing timed shown): digest of every cycle's reflex: $host"
    if [ -n "$host" ] && [ "$(printf '%s\n%s' "$digests" "$host" | sed '/^$/d' | sort -u | wc -l)" -eq 1 ]; then
        echo "digests: the same on QNX (1 and 4 threads) and on the host"
    else
        echo "M3 FAIL: digests differ"
        status=1
    fi
    [ "$status" -eq 0 ] && echo "M3 DONE" || echo "M3 FAIL: a run failed or differed from the reference"
    return "$status"
}

run 2>&1 | tee "$REPORT"
status=${PIPESTATUS[0]}
echo "transcript: ${REPORT#"$ROOT"/}"
exit "$status"
