#!/bin/bash
# Stage 0 (PLAN.md section 12): the toolchain, a periodic 1 ms timer pulse and a shared
# memory object on the target.
#
# Cross-builds tests/stage0/stage0.c with qcc, copies it to the running QEMU VM
# over ssh, runs it there, and checks for "STAGE0 PASS". Everything printed is
# also saved as a transcript under reports/.
# Copied from Trimaran's scripts/stage0.sh (bcfe765, MIT) and adapted.
#
# Needs the VM to be running already (scripts/vm-run.sh in another terminal).
# Exit status: 0 on PASS, 1 on FAIL.
set -uo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
. "$ROOT/scripts/env.sh" || exit 1
fs_lock_vm "scripts/stage0.sh${FS_REPORT_TAG:+ ($FS_REPORT_TAG)} $*" || exit 1

mkdir -p "$ROOT/reports" "$ROOT/build/x86_64/stage0"
REPORT="$ROOT/reports/stage0-$(date -u +%Y%m%d)${FS_REPORT_TAG:+-$FS_REPORT_TAG}.txt"

run() {
    echo "== toolchain =="
    echo "QNX_HOST=$QNX_HOST"
    echo "QNX_TARGET=$QNX_TARGET"
    qcc -V 2>&1 | grep -E 'ntox86_64' | sed 's/^[[:space:]]*/  /'
    ntox86_64-gcc --version | head -1

    echo "== build =="
    echo "qcc -Vgcc_ntox86_64 -std=c11 -D_QNX_SOURCE -Wall -Wextra -Werror -g tests/stage0/stage0.c"
    qcc -Vgcc_ntox86_64 -std=c11 -D_QNX_SOURCE -Wall -Wextra -Werror -g \
        -o "$ROOT/build/x86_64/stage0/stage0" "$ROOT/tests/stage0/stage0.c" || { echo "STAGE0 FAIL: build"; return 1; }
    file "$ROOT/build/x86_64/stage0/stage0" | sed "s|$ROOT/||"

    echo "== target =="
    local ip
    ip=$(fs_vm_ip) || { echo "STAGE0 FAIL: VM not reachable (is scripts/vm-run.sh running?)"; return 1; }
    echo "VM address: $ip"
    fs_ssh "$ip" uname -a || { echo "STAGE0 FAIL: ssh"; return 1; }

    echo "== deploy and run =="
    fs_scp "$ip" "$ROOT/build/x86_64/stage0/stage0" /tmp/ || { echo "STAGE0 FAIL: scp"; return 1; }
    local out
    out=$(fs_ssh "$ip" /tmp/stage0)
    local rc=$?
    echo "$out"
    echo "exit status on target: $rc"
    if [ $rc -eq 0 ] && echo "$out" | grep -q '^STAGE0 PASS$'; then
        echo "== result: PASS =="
        return 0
    fi
    echo "== result: FAIL =="
    return 1
}

{
    echo "Stage 0, $(date -u +'%Y-%m-%d %H:%M:%S UTC')"
    echo "commit: $(git -C "$ROOT" rev-parse --short HEAD)$( [ -n "$(git -C "$ROOT" status --porcelain -- . ':!reports')" ] && echo ' with uncommitted changes')"
    run
} 2>&1 | tee "$REPORT"
rc=${PIPESTATUS[0]}
echo "transcript: ${REPORT#"$ROOT"/}"
exit "$rc"
