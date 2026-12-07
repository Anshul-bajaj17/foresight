#!/bin/bash
# Step mode on the VM (PLAN.md 2.4): fs_sim, the loops and the AIs of the four vehicles (the AI alone,
# brake-lane, brake-ttc-hand, foresight; FS_STEP_VEHICLES=012 for the first three) run scenarios of the
# equivalence set on QNX in lockstep. Their
# outcomes are compared with the reference's (PLAN.md 6.4: E3) and their digests with the host build's
# (build/equiv-host.txt from make equiv-host: E4, every tick's command and the final state bit for bit).
#
#   scripts/run_step.sh [cls:seed ...]    (default: every scenario of tests/data/scenarios-equiv.txt)
#
# Kill scenarios run under this project's own slm with fs_fault (tests/target/e3_step.sh). Writes
# build/step-target.txt (fs_sim's lines) and build/step-target-cmp.txt (the comparison); prints the summary.
# Exits 0 only if all of these hold:
#  - e3_step.sh and fs_sim ended normally;
#  - the lines fetched are this batch's: the target's step-out.txt is removed before the batch, and its last
#    line must be e3_step.sh's with this run's nonce and fs_sim's status 0;
#  - every run expected (each scenario given, for each vehicle of the batch: 1,204 by default) is there
#    exactly once, and no other; each has the reference's outcome (E3) and the host build's digest (E4; the
#    baseline must be there, newer than build/host/fs_equiv, and hold each of these runs once);
#  - one restart per kill (tests/target/fs_slm.sh): the j-th kill scenario of the batch finds each AI in its
#    incarnation j + 1.
# Beside the lines it writes build/step-target.id (decision 37), E3's and E4's record as build/equiv-host.id is E2's:
# the identity of the tree and build they judged (scripts/step_identity.sh: scripts/e2_identity.sh's six fields and
# the sha256 of the QNX programs), taken at the start and again at the end (a tree or build that changed in between
# fails the run), and their result: vehicles, scenarios, runs expected, runs, runs with the reference's outcome (E3),
# runs bit for bit the host build's (E4), the restarts, the sha256 of build/step-target-cmp.txt and of the baseline,
# and status pass or FAIL. The .id of an earlier run is removed first, so a run that is stopped leaves none.
# scripts/record_scenes_qnx.sh records on QNX only when it is the current tree's and build's and says 1,204 of 1,204.
# Nothing is timed.
set -u
ROOT=$(cd "$(dirname "$0")/.." && pwd)
# shellcheck source=env.sh
. "$ROOT/scripts/env.sh" || exit 1
fs_lock_vm "scripts/run_step.sh $*" || exit 1
cd "$ROOT" || exit 1

OUT=build/step-target.txt
CMP=build/step-target-cmp.txt
STEPID=build/step-target.id
rm -f "$STEPID" "$STEPID.tmp"
EXP=build/step-target-expected.txt
BASE=build/equiv-host.txt
for f in build/x86_64/fs_sim build/x86_64/fs_loop build/x86_64/fs_ai build/x86_64/fs_fault build/host/fs_equiv; do
    [ -x "$f" ] || { echo "STEP FAIL: $f missing (make all build/host/fs_equiv)"; exit 1; }
done
# the identity of the tree and build judged (build/step-target.id); identity=none when it cannot be made
id0=$(scripts/step_identity.sh 2>/dev/null) || id0="identity=none"

# the runs expected, one line "cls seed vehicle" each: each scenario given (every one of the scenario file by
# default) for each vehicle of the batch (FS_STEP_VEHICLES, read as fs_sim -V reads it: the digits 0 to 3)
VEH=${FS_STEP_VEHICLES:-0123}
names=""
i=0
for name in normal brake-lane brake-ttc-hand foresight; do   # FS_VEHICLE_NAMES (src/sim/run.c), in their order
    case "$VEH" in *$i*) names="$names $name" ;; esac
    i=$((i + 1))
done
[ -n "$names" ] || { echo "STEP FAIL: no vehicle in FS_STEP_VEHICLES=$VEH"; exit 1; }
awk -v asked="$*" -v names="$names" '
    BEGIN { na = split(asked, a, " "); for (j = 1; j <= na; j++) { split(a[j], p, ":"); want[p[1] " " (p[2] + 0)] = 1 }
            nv = split(names, vn, " ") }
    $1 == "scenario" {
        k = $2 " " ($3 + 0)
        if ((na > 0 && !(k in want)) || (k in seen)) next
        seen[k] = 1
        for (j = 1; j <= nv; j++) print k, vn[j]
    }
    END { for (k in want) if (!(k in seen)) { print "STEP FAIL: " k " is not in tests/data/scenarios-equiv.txt"; bad = 1 }
          exit bad }' tests/data/scenarios-equiv.txt > "$EXP" || { grep '^STEP FAIL' "$EXP"; exit 1; }
n_exp=$(grep -c . "$EXP")
[ "$n_exp" -gt 0 ] || { echo "STEP FAIL: no run expected"; exit 1; }

# E4's baseline, before the VM is used: there, made after the fs_equiv built now, and each run expected in it once
# with a digest
[ -f "$BASE" ] || { echo "STEP FAIL: no $BASE, E4's baseline (make equiv-host first)"; exit 1; }
[ "$BASE" -nt build/host/fs_equiv ] ||
    { echo "STEP FAIL: $BASE is older than build/host/fs_equiv: not the host build's (make equiv-host again)"; exit 1; }
awk 'FNR == NR { want[$1 " " $2 " " $3] = 1; next }
     $1 == "run" && (($2 " " $3 " " $4) in want) { k = $2 " " $3 " " $4; n[k]++; for (i = 6; i <= NF; i++) if ($i ~ /^digest=/) d[k]++ }
     END { for (k in want) if (n[k] != 1 || d[k] != 1) { if (++bad <= 20) print "  " k ": " n[k] + 0 " lines in the baseline, " d[k] + 0 " with a digest" }
           exit (bad > 0) }' "$EXP" "$BASE" ||
    { echo "STEP FAIL: $BASE does not hold each of the $n_exp runs expected once with its digest (make equiv-host again)"; exit 1; }

# every program and target script (deploy.sh), and the scenarios; fs_sim -K first, then fs_slm with the AIs, the
# loops and fs_fault (tests/target/e3_step.sh, lib.sh step_run_slm)
ip=$(./scripts/deploy.sh) || { echo "STEP FAIL: deploy"; exit 1; }
fs_scp "$ip" tests/data/scenarios-equiv.txt /tmp/fs/ < /dev/null || { echo "STEP FAIL: scp"; exit 1; }
# nothing of an earlier batch can be fetched as this one's: its out file is removed now, and e3_step.sh ends this
# batch's with the nonce
nonce=$(date -u +%Y%m%dT%H%M%SZ).$$.$RANDOM
fs_ssh "$ip" "rm -f /tmp/fs/step-out.txt /tmp/fs/step-out.txt.* && test ! -e /tmp/fs/step-out.txt" < /dev/null ||
    { echo "STEP FAIL: the target's step-out.txt of an earlier batch could not be removed"; exit 1; }
status=0
fs_ssh "$ip" "cd /tmp/fs && E3_NONCE=$nonce ${FS_STEP_VEHICLES:+E3_VEHICLES=$FS_STEP_VEHICLES }sh ./e3_step.sh $*" < /dev/null ||
    { echo "STEP FAIL: e3_step.sh ended with an error"; status=1; }
fs_ssh "$ip" "cat /tmp/fs/step-out.txt" > "$OUT" || { echo "STEP FAIL: fetch"; exit 1; }
grep '^#' "$OUT"
last=$(tail -n 1 "$OUT")
case "$last" in
    "# e3_step.sh $nonce: fs_sim exit status 0") ;;
    "# e3_step.sh $nonce: "*) echo "STEP FAIL: this batch's fs_sim did not end normally: $last"; status=1 ;;
    "# e3_step.sh "*) echo "STEP FAIL: the lines fetched are not this batch's (nonce $nonce): $last"; exit 1 ;;
    *) echo "STEP FAIL: the lines fetched stop before e3_step.sh's last line: the batch was cut off"; status=1 ;;
esac
[ "$(grep -c '^# e3_step.sh ' "$OUT")" -le 1 ] || { echo "STEP FAIL: more than one e3_step.sh line in the lines fetched"; exit 1; }

./build/host/fs_equiv tests/data/scenarios-equiv.txt tests/data/reference-equiv.txt --outcomes "$OUT" > "$CMP" ||
    { echo "STEP FAIL: compare"; exit 1; }
total=$(grep -c '^run ' "$CMP")
same=$(grep -c ' same ' "$CMP")
echo "E3 (step mode on QNX): $same of $total runs with the reference's outcome ($n_exp expected)"
[ "$total" -eq "$n_exp" ] && [ "$same" -eq "$total" ] || { grep -v ' same ' "$CMP" | head -20; status=1; }
# PLAN.md 6.4's items that are reported and decide nothing: fs_sim's lines hold each run's outcome and digest, not
# its commands or modes tick by tick, so E3 has none of them (E2 gives them for the host build)
echo "E3, reported, not deciding (PLAN.md 6.4): the first tick at which the commands differ by more than 1e-6 and" \
     "whether foresight's modes are the same sequence are not available for any of the $n_exp runs (fs_sim's lines" \
     "hold no per-tick commands or modes); E2 reports them for the host build (build/equiv-host-info.txt)"
# each run expected exactly once, and no other
awk 'FNR == NR { k = $1 " " $2 " " $3; want[k] = 1; order[++nw] = k; next }
     $1 == "run" { k = $2 " " $3 " " $4; n[k]++
                   if (!(k in want)) { print "  not asked for: " k; bad++ } else if (n[k] == 2) { print "  more than once: " k; bad++ } }
     END { for (j = 1; j <= nw; j++) if (!(order[j] in n)) { if (++miss <= 20) print "  missing: " order[j] }
           if (miss) print "  " miss " runs expected are missing"
           exit (bad + miss > 0) }' "$EXP" "$CMP" || { echo "STEP FAIL: the runs graded are not the $n_exp expected, each once"; status=1; }
# E4: the same digest as the host build's run, for every run of both
bits=$(awk 'FNR == NR { if ($1 == "run") { for (i = 6; i <= NF; i++) if ($i ~ /^digest=/) d[$2" "$3" "$4] = $i }; next }
            $1 == "run" { k = $2" "$3" "$4; n++; g = ""; for (i = 6; i <= NF; i++) if ($i ~ /^digest=/) g = $i
                          if (g != "" && (k in d) && d[k] == g) s++; else print "  differs: "k > "/dev/stderr" }
            END { printf "%d of %d", s, n }' "$BASE" "$CMP")
echo "E4 (QNX against the host build): $bits runs bit for bit the same (commands of every tick, final state)"
case "$bits" in "$n_exp of $n_exp") ;; *) status=1 ;; esac
# one restart per kill: in the j-th kill scenario of the batch each AI is in its incarnation j + 1 (each AI's
# object counts its incarnations from 1, fs_ai.c; fs_slm.sh)
inc=$(awk '$1 == "#" && $2 == "kill" && $5 ~ /:$/ && /publications while dead/ {
               if ($3 " " $4 != cur) { cur = $3 " " $4; j++ }
               v = ""; for (i = 6; i < NF; i++) if ($i == "incarnation") v = $(i + 1)
               sub(/;$/, "", v); n++
               if (v != "" && v + 0 == j + 1) s++; else print "  " $3 " " $4 " " $5 " incarnation " v ", not " j + 1 > "/dev/stderr" }
           END { printf "%d of %d", s, n }' "$OUT")
echo "Restarts: $inc AI lines of the kill scenarios with one restart per kill (incarnation j + 1 in the j-th)"
case "$inc" in "${inc%% *} of ${inc%% *}") ;; *) status=1 ;; esac
# E3's and E4's record (decision 37): the identity again (the tree and the build must not have changed), and the result
id1=$(scripts/step_identity.sh 2>/dev/null) || id1="identity=none"
[ "$id1" = "$id0" ] || { echo "STEP FAIL: the tree or the build changed during the run"; status=1; }
{
    echo "# E3 and E4 (scripts/run_step.sh): the identity of this run and its result; $CMP holds its lines"
    echo "$id0"
    echo "vehicles=$(echo $names | tr ' ' ',')"
    echo "scenarios=$(awk '{ print $1, $2 }' "$EXP" | sort -u | wc -l)"
    echo "expected=$n_exp"
    echo "runs=$total"
    echo "same=$same"
    echo "bits=${bits%% of *}"
    echo "restarts=$inc"
    echo "lines_sha256=$(sha256sum < "$CMP" | cut -c1-64)"
    echo "baseline_sha256=$(sha256sum < "$BASE" | cut -c1-64)"
    if [ "$status" -eq 0 ]; then echo "status=pass"; else echo "status=FAIL"; fi
} > "$STEPID.tmp" && mv "$STEPID.tmp" "$STEPID"
exit "$status"
