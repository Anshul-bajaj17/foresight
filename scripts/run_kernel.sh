#!/bin/bash
# The fit kernel on the VM (PLAN.md decision 6): before any porting, a C kernel with the multiply-add
# count of one reflex fit (tools/kernel/fit_kernel.c) is timed on QNX under QEMU, to learn whether one
# fit can be done within the AI's 100 ms period, and with how many threads.
#
# Runs the three builds of `make` (SSE2 -O2; AVX2 -O2; AVX2 -O3) with 1 to 4 threads, at the AI's
# priority (20, round robin; PLAN.md 2.1), on the three sizes of fit measured in the reference (p50,
# p90, max). Every run must print the same checksum for a size, and so must the host build (make
# host-kernel, run with -c, which prints no time). Everything printed is saved as a transcript under
# reports/.
#
#   scripts/run_kernel.sh        (make kernel builds first, then runs this)
#
# FS_KERNEL_REPEATS: fits timed per size and run (default 30). FS_REPORT_TAG: as in stage0.sh.
set -u
ROOT=$(cd "$(dirname "$0")/.." && pwd)
# shellcheck source=env.sh
. "$ROOT/scripts/env.sh" || exit 1
fs_lock_vm "scripts/run_kernel.sh${FS_REPORT_TAG:+ ($FS_REPORT_TAG)}" || exit 1

REPORT="$ROOT/reports/kernel-$(date -u +%Y%m%d)${FS_REPORT_TAG:+-$FS_REPORT_TAG}.txt"
N="${FS_KERNEL_REPEATS:-30}"
BUILDS="fit_kernel fit_kernel_avx2 fit_kernel_avx2_o3"
mkdir -p "$ROOT/reports"

run() {
    local ip b t out sums
    echo "Fit kernel (PLAN.md decision 6), $(date -u '+%Y-%m-%d %H:%M:%S UTC')"
    echo "commit: $(git -C "$ROOT" rev-parse --short HEAD)$( [ -n "$(git -C "$ROOT" status --porcelain -- . ':!reports')" ] && echo ' with uncommitted changes')"
    echo "Measured on QNX 8.0 under QEMU, on a Windows laptop under WSL 2. Not representative of hardware."
    echo "It times this project's own code only: tools/kernel/fit_kernel.c, with the port of NumPy's float64"
    echo "tanh (src/math/np_tanh.c). One fit = the network on 'rows' imagined inputs, the fixed random layer"
    echo "on 'samples' samples, the normal equations and the 74 x 74 solve; not the fit's geometry (M3 measures"
    echo "the AI's whole work per cycle on the port)."
    echo
    for b in $BUILDS; do
        [ -x "$ROOT/build/x86_64/$b" ] || { echo "KERNEL FAIL: build/x86_64/$b missing (run make)"; return 1; }
    done
    [ -x "$ROOT/build/host/fit_kernel" ] || { echo "KERNEL FAIL: build/host/fit_kernel missing (run make host-kernel)"; return 1; }

    ip=$(fs_vm_ip) || { echo "KERNEL FAIL: VM not reachable (is scripts/vm-run.sh running?)"; return 1; }
    fs_ssh "$ip" uname -a || { echo "KERNEL FAIL: ssh"; return 1; }
    # nothing of the target's own system state is printed (PLAN.md 12, the public cut)
    fs_ssh "$ip" "mkdir -p /tmp/fs" || { echo "KERNEL FAIL: mkdir"; return 1; }
    # shellcheck disable=SC2086
    fs_scp "$ip" $(for b in $BUILDS; do printf '%s ' "$ROOT/build/x86_64/$b"; done) /tmp/fs/ ||
        { echo "KERNEL FAIL: scp"; return 1; }
    echo

    sums=""
    for b in $BUILDS; do
        for t in 1 2 3 4; do
            echo "\$ on -p 20r /tmp/fs/$b -t $t -n $N"
            out=$(fs_ssh "$ip" "on -p 20r /tmp/fs/$b -t $t -n $N") || { echo "$out"; echo "KERNEL FAIL: $b -t $t"; return 1; }
            echo "$out"
            sums="$sums$(echo "$out" | sed -n 's/^size \([a-z0-9]*\) .*checksum \(.*\)$/\1 \2/p')"$'\n'
        done
        echo
    done

    echo "Host build (build/host/fit_kernel -c: one fit per size, checksums only, nothing timed):"
    out=$("$ROOT/build/host/fit_kernel" -c) || { echo "$out"; echo "KERNEL FAIL: host build"; return 1; }
    echo "$out"
    sums="$sums$(echo "$out" | sed -n 's/^size \([a-z0-9]*\) .*checksum \(.*\)$/\1 \2/p')"$'\n'
    echo
    if [ "$(echo "$sums" | sed '/^$/d' | sort -u | awk '{print $1}' | uniq -d)" = "" ] &&
       [ "$(echo "$sums" | sed '/^$/d' | wc -l)" -eq $(( (3 * 4 + 1) * 3 )) ]; then
        echo "checksums: for each size, the same in all 12 runs on QNX and in the host build"
    else
        echo "$sums" | sed '/^$/d' | sort | uniq -c
        echo "KERNEL FAIL: checksums differ between runs or builds"
        return 1
    fi
    echo "KERNEL DONE"
}

run 2>&1 | tee "$REPORT"
status=${PIPESTATUS[0]}
echo "transcript: ${REPORT#"$ROOT"/}"
exit "$status"
