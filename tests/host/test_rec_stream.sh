#!/bin/bash
# The host check of decision 37 (PLAN.md 2.2, viewer/DESIGN.md 3.9): fs_rec's stream-making code, fed the truth of
# the host closed loop through a stand-in for what fs_sim and the loops write on QNX (build/host/fs_rec_host,
# src/rec/rec_host.c: the loop's object filled as fs_loop fills it, fs_sim's copy of the AI's timing, fs_sim's
# truth records, the truth object's ring and fs_rec's reading of it), must give fs_scene's stream for each of the
# five scenes byte for byte:
#  - with --source host, every byte of the scene's stream is fs_scene's;
#  - with --source qnx, every line but the scene line is fs_scene's, and the scene line is fs_scene's once the four
#    texts that say where it was recorded are put back to the host's: the source, the panel's p.head.src2, and the
#    approved wording of foot.right and p.c5 for a QNX build (decision 36, F-Q1), each of which must be there
#    exactly once. This is tools/same_but_source.py, the comparison scripts/record_scenes_qnx.sh makes of each
#    recording on the VM; three controls check that it refuses the host's stream, a byte changed in a frame line and
#    a scene line with its source twice. And the five scenes taken in one process, as fs_rec takes them from one batch
#    on QNX, must give each scene's stream as it is alone; record_scenes_qnx.sh's split of such streams by scene
#    (--split) must give them back, and refuse streams with a stray line, a scene line with no number, or not the five
#    scenes once each.
# This is the strongest check there is without the VM; the recordings on QNX are checked against the host build's
# stream bit for bit by scripts/record_scenes_qnx.sh.
#
#   tests/host/test_rec_stream.sh [BIN_DIR]        (default build/host: fs_scene and fs_rec_host)
#
# Prints "  ok:   ..." or "  FAIL: ..." per check, then PASS or FAIL. Exit 0 on a pass, 1 on a failure, 2 when it
# cannot run. Nothing is timed.
set -u
cd "$(dirname "$0")/../.." || exit 2
B=${1:-build/host}
SCEN=tests/data/scenarios-equiv.txt
REF=tests/data/reference-equiv.txt
for f in "$B/fs_scene" "$B/fs_rec_host" "$SCEN" "$REF"; do
    [ -e "$f" ] || { echo "test_rec_stream: CANNOT RUN: $f is missing"; exit 2; }
done
mkdir -p build
work=$(mktemp -d build/rec-stream.XXXXXX) || exit 2
trap 'rm -rf "$work"' EXIT

fail=0
ok() { echo "  ok:   $*"; }
bad() { echo "  FAIL: $*"; fail=1; }

echo "== the host check of decision 37: fs_rec's stream from the truth, against fs_scene's =="
# every run at once (fs_scene, and fs_rec_host with each source, for each scene), each with its own files and status
pids=()
for n in 1 2 3 4 5; do
    ( "$B/fs_scene" "$SCEN" "$REF" "$n" > "$work/scene$n.jsonl" 2> "$work/scene$n.txt"; echo $? > "$work/scene$n.rc" ) &
    pids+=($!)
    for src in host qnx; do
        ( "$B/fs_rec_host" "$SCEN" "$REF" "$n" --source "$src" > "$work/rec$n-$src.jsonl" 2> "$work/rec$n-$src.txt"
          echo $? > "$work/rec$n-$src.rc" ) &
        pids+=($!)
    done
done
# and the five in one process, as fs_rec takes them from one batch on QNX (in fs_sim's order: scenes 5, 3, 2, 4, 1)
( "$B/fs_rec_host" "$SCEN" "$REF" all --source qnx > "$work/rec-all.jsonl" 2> "$work/rec-all.txt"
  echo $? > "$work/rec-all.rc" ) &
pids+=($!)
for p in "${pids[@]}"; do wait "$p"; done
for n in 1 2 3 4 5; do
    if [ "$(cat "$work/scene$n.rc" 2>/dev/null)" != 0 ]; then
        bad "scene $n: fs_scene failed: $(tail -n 3 "$work/scene$n.txt" | tr '\n' ' ')"
        continue
    fi
    for src in host qnx; do
        if [ "$(cat "$work/rec$n-$src.rc" 2>/dev/null)" != 0 ]; then
            bad "scene $n, source $src: fs_rec_host failed: $(tail -n 3 "$work/rec$n-$src.txt" | tr '\n' ' ')"
            continue
        fi
        grep -q "^  fs_rec_host: .* records through the ring; each vehicle's outcome from its records is the closed loop's, digest included$" \
            "$work/rec$n-$src.txt" ||
            bad "scene $n, source $src: fs_rec_host did not say that each outcome from the records is the closed loop's"
        lines=$(wc -l < "$work/scene$n.jsonl")
        if [ "$src" = host ]; then
            if cmp -s "$work/scene$n.jsonl" "$work/rec$n-$src.jsonl"; then
                ok "scene $n, source host: fs_rec's stream is fs_scene's byte for byte ($lines lines)"
            else
                bad "scene $n, source host: fs_rec's stream differs from fs_scene's: $(cmp "$work/scene$n.jsonl" "$work/rec$n-$src.jsonl" 2>&1 | head -n 1)"
            fi
            continue
        fi
        # source qnx: fs_scene's byte for byte apart from the four texts of the source (the tool that
        # scripts/record_scenes_qnx.sh uses on the recordings made on the VM)
        if r=$(python3 -B -I tools/same_but_source.py "$work/scene$n.jsonl" "$work/rec$n-$src.jsonl"); then
            ok "scene $n, source qnx: $r"
        else
            bad "scene $n, source qnx: $r"
        fi
    done
done
# the five scenes in one process: each scene as it is alone (fs_rec's state is reset between scenes)
if [ "$(cat "$work/rec-all.rc" 2>/dev/null)" != 0 ]; then
    bad "the five scenes in one process: fs_rec_host failed: $(tail -n 3 "$work/rec-all.txt" | tr '\n' ' ')"
elif cat "$work"/rec{5,3,2,4,1}-qnx.jsonl 2>/dev/null | cmp -s - "$work/rec-all.jsonl"; then
    ok "the five scenes in one process, in fs_sim's order, give each scene's stream as it is alone, byte for byte"
else
    bad "the five scenes in one process do not give each scene's stream as it is alone"
fi
# scripts/record_scenes_qnx.sh's split of fs_rec's streams by scene (its step 4; --split): the five in one process are
# split into each scene's stream as it is alone, and nothing else; it must refuse (exit 1) streams with a line before
# the first scene line, a scene line with no number, a scene twice, a scene twice and another missing, or four scenes
split_is_alone() {
    local n
    for n in 1 2 3 4 5; do cmp -s "$work/rec$n-qnx.jsonl" "$1/qnx-scene$n.jsonl" || return 1; done
    [ "$(find "$1" -type f | wc -l)" -eq 5 ]
}
split_refuses() { # <case> <why>: the case's streams in $work/split-<case>.jsonl
    local out rc
    out=$(scripts/record_scenes_qnx.sh --split "$work/split-$1.jsonl" "$work/split-$1" 2>&1 </dev/null)
    rc=$?
    if [ "$rc" -eq 1 ]; then
        ok "record_scenes_qnx.sh --split refuses $2 (control): $out"
    else
        bad "record_scenes_qnx.sh --split does not refuse $2: exit $rc, expected 1: $out"
    fi
}
if [ -s "$work/rec-all.jsonl" ]; then
    out=$(scripts/record_scenes_qnx.sh --split "$work/rec-all.jsonl" "$work/split-all" 2>&1 </dev/null)
    rc=$?
    if [ "$rc" -eq 0 ] && split_is_alone "$work/split-all"; then
        ok "record_scenes_qnx.sh --split splits the five in one process into each scene's stream as it is alone"
    else
        bad "record_scenes_qnx.sh --split does not split the five in one process into each scene's stream: exit $rc: $out"
    fi
    { sed -n 2p "$work/rec-all.jsonl"; cat "$work/rec-all.jsonl"; } > "$work/split-lead.jsonl"
    split_refuses lead "a line before the first scene line"
    sed '1s/"scene":\([0-9]*\),/"scene":"\1",/' "$work/rec-all.jsonl" > "$work/split-nonum.jsonl"
    if cmp -s "$work/rec-all.jsonl" "$work/split-nonum.jsonl"; then
        bad "the case of a scene line with no number could not be made: the first line has no scene number"
    else
        split_refuses nonum "a scene line with no number"
    fi
    cat "$work/rec-all.jsonl" "$work/rec1-qnx.jsonl" > "$work/split-twice.jsonl"
    split_refuses twice "a scene twice"
    cat "$work"/rec{5,3,2,1,1}-qnx.jsonl > "$work/split-swap.jsonl"
    split_refuses swap "scene 1 twice and scene 4 missing"
    cat "$work"/rec{5,3,2,4}-qnx.jsonl > "$work/split-four.jsonl"
    split_refuses four "four scenes"
fi
# the tool must refuse what is not a QNX recording of the host build's stream: the host's stream itself (no QNX texts),
# and the QNX stream with one byte of a frame line changed, or with one of the QNX texts written twice
if [ -s "$work/scene1.jsonl" ] && [ -s "$work/rec1-qnx.jsonl" ]; then
    if python3 -B -I tools/same_but_source.py "$work/scene1.jsonl" "$work/scene1.jsonl" >/dev/null; then
        bad "same_but_source.py takes the host's stream for a QNX recording"
    else
        ok "same_but_source.py refuses the host's stream as a QNX recording (control)"
    fi
    sed '5s/"tick":/"tick" :/' "$work/rec1-qnx.jsonl" > "$work/rec1-mut.jsonl"
    if cmp -s "$work/rec1-qnx.jsonl" "$work/rec1-mut.jsonl" ||
       python3 -B -I tools/same_but_source.py "$work/scene1.jsonl" "$work/rec1-mut.jsonl" >/dev/null; then
        bad "same_but_source.py does not see a byte changed in line 5"
    else
        ok "same_but_source.py refuses a QNX stream with a byte changed in line 5 (control)"
    fi
    sed '1s/"source":"recorded on QNX 8.0 under QEMU, in step mode"/&,"source":"recorded on QNX 8.0 under QEMU, in step mode"/' \
        "$work/rec1-qnx.jsonl" > "$work/rec1-mut2.jsonl"
    if cmp -s "$work/rec1-qnx.jsonl" "$work/rec1-mut2.jsonl" ||
       python3 -B -I tools/same_but_source.py "$work/scene1.jsonl" "$work/rec1-mut2.jsonl" >/dev/null; then
        bad "same_but_source.py takes a scene line with its source twice"
    else
        ok "same_but_source.py refuses a scene line with its source twice (control)"
    fi
fi
if [ $fail -eq 0 ]; then
    echo "test_rec_stream: PASS"
    exit 0
fi
echo "test_rec_stream: FAIL"
exit 1
