#!/bin/bash
# M4 on the VM (PLAN.md 8, decision 23), with M1 and M2: the real-time batch of S4 (tests/target/s04_realtime.sh:
# fs_sim -R -K, the AIs, the loops and fs_fault under fs_slm, about 10 minutes of scenarios of the equivalence set),
# with the loops recording M1 and M2 (fs_loop -M). Then, on the host: every late reflex publication, its rate and
# what the loop did each time; the missed ticks; the late commands of the other AIs; the runs against the host
# build (bit for bit, the clean ones) and against the reference's outcomes (PLAN.md 6.4, 6.7: each difference
# with what explains it, or as unexplained); M1 and M2 as nearest-rank median, 99th and 99.9th percentiles and
# maximum, and fs_sim's own work per tick, with the clock's resolution checked before measuring (decision 35; no
# time below 10 us is given if the check failed) and the times armed, the slot's order and the placement from the
# processes' own records (PLAN.md 2.1, 2.3) (tools/m4_report.py). Everything printed
# is saved as reports/m4-<date>.txt, fs_sim's lines (the label first) as reports/m4-<date>-lines.txt and the raw
# samples as reports/m4-<date>-raw-v<k>.txt.gz and reports/m4-<date>-raw-sim.txt.gz. The samples are fetched from
# the directory S4 was given, and each file must carry the batch number fs_sim printed: samples of another batch
# are never reported.
#
#   scripts/run_m4.sh            (make all build/host/fs_equiv equiv-host first)
#
# FS_M4_ENV="NAME=value ...": options of s04_realtime.sh on the target (e.g. S4_SEEDS; not S4_MDIR). FS_M4_MDIR:
# the samples' directory on the target (default /tmp/fs-m4), given to S4 and fetched from. FS_REPORT_TAG: as in
# stage0.sh. Exit status: S4's, or 1 if a sample file is missing or of another batch.
set -u
ROOT=$(cd "$(dirname "$0")/.." && pwd)
# shellcheck source=env.sh
. "$ROOT/scripts/env.sh" || exit 1
fs_lock_vm "scripts/run_m4.sh${FS_REPORT_TAG:+ ($FS_REPORT_TAG)}" || exit 1

STAMP=$(date -u +%Y%m%d)${FS_REPORT_TAG:+-$FS_REPORT_TAG}
REPORT="$ROOT/reports/m4-$STAMP.txt"
WORK="$ROOT/build/m4"
DEST=/tmp/fs
MDIR=${FS_M4_MDIR:-/tmp/fs-m4}
case " ${FS_M4_ENV:-} " in *" S4_MDIR="* | *" S4_MEASURE="*)
    echo "run_m4.sh: set the samples' directory with FS_M4_MDIR, not in FS_M4_ENV" >&2
    exit 2
    ;;
esac
mkdir -p "$ROOT/reports" "$WORK"

run() {
    local ip status=0 v raws=()
    echo "M4, missed ticks and late publications in real-time mode (PLAN.md 8, decision 23), with M1 and M2"
    echo "$(date -u '+%Y-%m-%d %H:%M:%S UTC')"
    echo "commit: $(git -C "$ROOT" rev-parse --short HEAD)$( [ -n "$(git -C "$ROOT" status --porcelain -- . ':!reports')" ] && echo ' with uncommitted changes')"
    echo "Measured on QNX 8.0 under QEMU, on a Windows laptop under WSL 2. Not representative of hardware."
    echo "It counts and times this project's own processes only (fs_sim, fs_loop, fs_ai, fs_fault), each on its own"
    echo "timer (PLAN.md 2.3). Apart from the clock's resolution check (decision 35: this transcript and the samples"
    echo "files only, both private), nothing here describes the system's own software."
    echo
    for f in build/x86_64/fs_sim build/x86_64/fs_loop build/x86_64/fs_ai build/x86_64/fs_fault build/host/fs_equiv \
             build/equiv-host.txt; do
        [ -e "$ROOT/$f" ] || { echo "M4 FAIL: $f missing (make all build/host/fs_equiv equiv-host)"; return 1; }
    done
    ip=$("$ROOT/scripts/deploy.sh") || { echo "M4 FAIL: deploy"; return 1; }
    fs_scp "$ip" "$ROOT/tests/data/scenarios-equiv.txt" "$ROOT/build/equiv-host.txt" "$DEST/" < /dev/null ||
        { echo "M4 FAIL: scp"; return 1; }
    fs_ssh "$ip" uname -a < /dev/null
    echo
    # no file of an earlier batch can be taken for this one's, here or on the target
    rm -f "$WORK"/s04.txt "$WORK"/s04-out.txt "$WORK"/m4-v[0-3].txt "$WORK"/m4-sim.txt "$WORK"/cmp.txt
    fs_ssh "$ip" "rm -rf $DEST/s04-out.txt $MDIR/loop $MDIR/sim $MDIR/m4-v0.txt $MDIR/m4-v1.txt $MDIR/m4-v2.txt $MDIR/m4-v3.txt $MDIR/m4-sim.txt" \
        < /dev/null || { echo "M4 FAIL: cannot remove the samples of an earlier batch"; return 1; }
    echo "\$ S4_MEASURE=1 S4_MDIR=$MDIR ${FS_M4_ENV:+$FS_M4_ENV }sh $DEST/s04_realtime.sh"
    fs_ssh "$ip" "cd $DEST && env S4_MEASURE=1 S4_MDIR=$MDIR ${FS_M4_ENV:-} sh ./s04_realtime.sh" < /dev/null > "$WORK/s04.txt"
    status=$?
    # S4 passed only if its last line is its PASS verdict (a status of 0 alone is not taken for a pass)
    if [ "$status" -eq 0 ] && [ "$(tail -n 1 "$WORK/s04.txt")" != "S4 PASS" ]; then
        echo "M4: S4 ended with status 0 without its PASS line: counted as a failure"
        status=1
    fi
    # S4's own lines, without fs_sim's (they are in the lines file, and summed below)
    grep -v -E '^# (realtime[a-z-]*|late|late-more|missed|foresight) ' "$WORK/s04.txt"
    echo "S4 exit status: $status"
    echo
    fs_scp_from "$ip" "$DEST/s04-out.txt" "$WORK/s04-out.txt" < /dev/null || { echo "M4 FAIL: fetch"; return 1; }
    batch=$(sed -n 's/^# realtime-batch \([0-9][0-9]*\)$/\1/p' "$WORK/s04-out.txt")
    [ -n "$batch" ] || { echo "M4 FAIL: fs_sim printed no batch number"; return 1; }
    echo "batch $batch"
    {
        [ "$(sed -n 1p "$WORK/s04-out.txt")" = "# Measured on QNX 8.0 under QEMU, on a Windows laptop under WSL 2. Not representative of hardware." ] ||
            echo "# Measured on QNX 8.0 under QEMU, on a Windows laptop under WSL 2. Not representative of hardware."
        cat "$WORK/s04-out.txt"
    } > "$ROOT/reports/m4-$STAMP-lines.txt"
    simraw=()
    for v in 0 1 2 3 sim; do
        f=m4-v$v.txt d=loop uid=982
        [ "$v" = sim ] && f=m4-sim.txt d=sim uid=981
        # each file must be its writer's own (S4 makes the directories, one per writer, 0755)
        owner=$(fs_ssh "$ip" "ls -ln $MDIR/$d/$f" < /dev/null | awk '{print $3}')
        if [ "$owner" != "$uid" ]; then
            echo "M4: $MDIR/$d/$f is missing or not of uid $uid (owner '${owner}'): not reported"
            status=1
        elif ! fs_scp_from "$ip" "$MDIR/$d/$f" "$WORK/$f" < /dev/null; then
            echo "M4: no samples in $MDIR/$d/$f"
            status=1
        elif [ "$(sed -n 's/^# batch \([0-9][0-9]*\)$/\1/p' "$WORK/$f")" != "$batch" ]; then
            echo "M4: $MDIR/$d/$f is not of batch $batch: not reported"
            status=1
        else
            gzip -9 -c "$WORK/$f" > "$ROOT/reports/m4-$STAMP-raw-${f#m4-}.gz"
            if [ "$v" = sim ]; then simraw=(--sim "$WORK/$f"); else raws+=("$WORK/$f"); fi
        fi
    done
    "$ROOT/build/host/fs_equiv" "$ROOT/tests/data/scenarios-equiv.txt" "$ROOT/tests/data/reference-equiv.txt" \
        --outcomes "$WORK/s04-out.txt" > "$WORK/cmp.txt" || { echo "M4 FAIL: compare"; return 1; }
    python3 "$ROOT/tools/m4_report.py" "$WORK/s04-out.txt" --cmp "$WORK/cmp.txt" --host "$ROOT/build/equiv-host.txt" \
        ${simraw[@]+"${simraw[@]}"} ${raws[@]+--raw "${raws[@]}"} || { echo "M4 FAIL: report"; return 1; }
    [ "$status" -eq 0 ] && echo "M4 DONE" || echo "M4: S4 failed or samples missing (above)"
    return "$status"
}

run 2>&1 | tee "$REPORT"
status=${PIPESTATUS[0]}
echo "transcript: ${REPORT#"$ROOT"/}"
exit "$status"
