#!/bin/bash
# Equivalence E2 (PLAN.md 6.2 to 6.4): the C closed loop on the host against the reference's outcomes,
# on the 301 scenarios of the equivalence set, in parallel parts.
#
#   scripts/equiv_host.sh [vehicles] [out]
#
# vehicles: comma-separated reference names (default: all four); out: the per-run lines
# (default build/equiv-host.txt). Prints the summary; exits 1 unless every part ended normally, every run
# expected (each scenario of the set for each vehicle given: 1,204 by default) is there exactly once and no
# other, and every run is the same.
#
# Beside out it writes out's .id (build/equiv-host.id by default; out's lines keep their format, which
# scripts/run_step.sh reads as E4's baseline): the identity of the run, as scripts/e2_identity.sh gives it at its
# start (the commit, whether the tree had changes and their sha256, the sha256 of build/host/fs_equiv and of the
# scenario and reference files), and its result (vehicles, scenarios, runs expected, runs, runs the same, the
# sha256 of out, status pass or FAIL). The .id of an earlier run is removed first, so a run that is stopped leaves
# none. A tree or fs_equiv that changes during the run fails it. Outside a git checkout the identity is
# "identity=none". In a git checkout it refuses (exit 2) unless build/host/fs_equiv is up to date with the tree
# (make -q), so that the identity's tree is the one fs_equiv was built from. scripts/record_scenes.sh records only
# when the .id is the current tree's and build's and says 1,204 of 1,204 (viewer/DESIGN.md 3.2).
#
# PLAN.md 6.4's items that are reported and decide nothing go to a file of their own, out's -info.txt
# (build/equiv-host-info.txt by default; out and the .id are the same with it or without), and are printed after
# the summary (fs_equiv --ticks --mode-ticks --info): for each run the reference recorded tick by tick
# (build/data's H4 and H9 runs, used only when they are the files tests/data/build-data.sha256 names), the first
# tick at which the commands differ by more than 1e-6, the largest difference and, for foresight, whether the
# sequences of modes are identical and the reflexes adopted by each; for each other foresight run, its ticks in
# each mode against the reference's (tests/data/reference-mode-ticks.txt, from feasibility/results/
# v2-final.jsonl.gz): the runs whose counts differ, whose sequences of modes therefore differ, are printed, those
# whose counts are equal counted in one line (whether their sequences are identical is not known); the other
# runs, in one line that says the items are not available for them; and seed 3050010's explanation (decision 19).
# Nothing of it changes the status.
set -u
cd "$(dirname "$0")/.." || exit 2
VEH=${1:-normal,brake-lane,brake-ttc-hand,foresight}
OUT=${2:-build/equiv-host.txt}
N=${FS_EQUIV_JOBS:-$(nproc)}
BIN=build/host/fs_equiv
SCN=tests/data/scenarios-equiv.txt
[ -x "$BIN" ] || { echo "build it first: make $BIN" >&2; exit 2; }
ID="${OUT%.txt}.id"
INFO="${OUT%.txt}-info.txt"
rm -f "$ID" "$ID.tmp" "$INFO" "$INFO.tmp"
# no identity outside a git checkout (the copies of scripts/run_mutation_tests.sh): E2 still runs, and its .id
# says identity=none, which no recording accepts
if ! id0=$(scripts/e2_identity.sh 2>/dev/null); then
    id0="identity=none"
    echo "E2: no identity of the tree and build (scripts/e2_identity.sh; not a git checkout?): $ID says so" >&2
elif ! make -q "$BIN" >/dev/null 2>&1; then
    echo "$BIN is not up to date with the tree: make $BIN first" >&2
    exit 2
fi
tmp=build/equiv-parts
mkdir -p "$tmp"
# the reference's per-tick records (PLAN.md 6.4's reported items), only the recorded files, and its ticks by mode
DATA=build/data
if grep -E '  build/data/h(4|9)_' tests/data/build-data.sha256 | sha256sum --quiet --status -c - 2>/dev/null; then
    ticks=1
else
    ticks=0
fi
MT=tests/data/reference-mode-ticks.txt
if [ -r "$MT" ]; then mt=1; else mt=0; fi
pids=()
for i in $(seq 0 $((N - 1))); do
    rm -f "$tmp/info$i.txt"
    extra=()
    [ "$ticks" -eq 1 ] && extra+=(--ticks "$DATA")
    [ "$mt" -eq 1 ] && extra+=(--mode-ticks "$MT")
    [ "$ticks" -eq 1 ] || [ "$mt" -eq 1 ] && extra+=(--info "$tmp/info$i.txt")
    "$BIN" "$SCN" tests/data/reference-equiv.txt --vehicles "$VEH" --part "$i/$N" ${extra[@]+"${extra[@]}"} \
        > "$tmp/part$i.txt" &
    pids+=($!)
done
# each part's own status: a part that failed or was killed leaves a part of its lines
failed=0
for i in $(seq 0 $((N - 1))); do
    wait "${pids[$i]}" || { echo "part $i/$N: fs_equiv ended with status $?"; failed=1; }
done
for i in $(seq 0 $((N - 1))); do cat "$tmp/part$i.txt"; done | sort -k2,2 -k3,3n -k4,4 > "$OUT"
total=$(grep -c '^run ' "$OUT")
same=$(grep -c ' same ' "$OUT")
# the runs expected: each scenario of the set (its "scenario cls seed" lines) for each vehicle given
n_scn=$(grep -c '^scenario ' "$SCN")
n_veh=$(echo "$VEH" | tr ',' '\n' | grep -v '^$' | sort -u | grep -c .)
n_exp=$((n_scn * n_veh))
echo "E2 (host): $same of $total runs with the reference's outcome (vehicles: $VEH; $n_exp expected)"
awk '$1 == "run" { t[$4]++; if ($5 == "same") s[$4]++ } END { for (v in t) printf "  %-15s %d of %d\n", v, s[v], t[v] }' "$OUT"
# each run expected exactly once, and no other
awk -v veh="$VEH" '
    BEGIN { nv = split(veh, vn, ",") }
    FNR == NR { if ($1 == "scenario") for (j = 1; j <= nv; j++) if (vn[j] != "" && !(($2 " " $3 " " vn[j]) in want)) {
                    want[$2 " " $3 " " vn[j]] = 1; order[++nw] = $2 " " $3 " " vn[j] }
                next }
    $1 == "run" { k = $2 " " $3 " " $4; n[k]++
                  if (!(k in want)) { print "  not expected: " k; bad++ } else if (n[k] == 2) { print "  more than once: " k; bad++ } }
    END { for (j = 1; j <= nw; j++) if (!(order[j] in n)) { if (++miss <= 20) print "  missing: " order[j] }
          if (miss) print "  " miss " runs expected are missing"
          exit (bad + miss > 0) }' "$SCN" "$OUT" || failed=1
if [ "$same" -ne "$total" ]; then
    echo "runs that differ:"
    grep -v ' same ' "$OUT" | head -50
    failed=1
fi
if [ "$total" -ne "$n_exp" ]; then
    echo "E2 FAIL: $total runs, $n_exp expected"
    failed=1
fi
id1=$(scripts/e2_identity.sh 2>/dev/null) || id1="identity=none"
if [ "$id1" != "$id0" ] || { [ "$id0" != "identity=none" ] && ! make -q "$BIN" >/dev/null 2>&1; }; then
    echo "E2 FAIL: the tree or build/host/fs_equiv changed during the run"
    failed=1
fi
# PLAN.md 6.4's reported items, in their own file and printed: nothing here changes $failed
{
    echo "# E2 (scripts/equiv_host.sh): PLAN.md 6.4's items that are reported and decide nothing, one line per run of" \
         "$OUT (fs_equiv --ticks build/data --mode-ticks $MT --info; the format is in src/sim/equiv_main.c)"
    [ "$ticks" -eq 1 ] || echo "# build/data's per-tick records (H4, H9) are missing or not the files" \
                               "tests/data/build-data.sha256 names: no command compared"
    [ "$mt" -eq 1 ] || echo "# $MT is missing: no ticks by mode compared"
    if [ "$ticks" -eq 1 ] || [ "$mt" -eq 1 ]; then
        for i in $(seq 0 $((N - 1))); do [ -f "$tmp/info$i.txt" ] && cat "$tmp/info$i.txt"; done | sort -k2,2 -k3,3n -k4,4
    fi
} > "$INFO.tmp" && mv "$INFO.tmp" "$INFO"
echo "Reported, not deciding (PLAN.md 6.4; $INFO):"
[ "$ticks" -eq 1 ] || echo "  build/data's per-tick records (H4, H9) are missing or not the files tests/data/build-data.sha256" \
                           "names: no command compared"
[ "$mt" -eq 1 ] || echo "  $MT is missing: no ticks by mode compared"
awk -v total="$total" -v mt="$MT" -v any=$((ticks | mt)) -v ticks="$ticks" '
    $1 != "info" { next }
    { n++; line = substr($0, 6) }
    / mode_ticks=/ { hasmt = 1 }
    $2 == "kill" && $3 == "3050010" { k10 = 1 }
    / modes=differ\(counts\)/ { print "  " line
                                 if (!($2 == "kill" && $3 == "3050010"))
                                     print "    (no recorded explanation: these sequences of modes differ, unexplained)"
                                 next }
    / modes=unknown\(equal_counts\)/ { unknown++; next }
    $5 == "record=none" && NF == 5 { none++; next }
    { print "  " line }
    END { if (!any) { print "  not available for any of the " total " runs"; exit }
          if (n && ticks) print "  (ticks C/reference; cmd_first_diff: the first tick at which the commands differ by" \
                                " more than 1e-6, rad or m/s^2; max_diff: the largest difference; modes, reflexes" \
                                " adopted: foresight, C/reference)"
          if (hasmt) print "  (mode_ticks: foresight, its ticks in modes 0 to 5, C/reference, the reference as " mt \
                           " gives them: counts that differ mean sequences of modes that differ)"
          if (unknown) print "  " unknown " foresight run" (unknown == 1 ? "" : "s") " without a per-tick record:" \
                             " their ticks in each mode equal the reference (" mt "), so whether the sequences" \
                             " of modes are identical is not known; the first tick at which the commands differ" \
                             " and the reference reflexes adopted: not available"
          print "  the other " none + 0 " runs: not available (" (ticks ? "the repository holds no per-tick" \
                " commands or modes of the reference for them" : "no per-tick record of the reference used") ")"
          if (k10) print "  seed kill 3050010 (PLAN.md 6.4, decisions 19 and 22): its commands differ from the" \
                         " reference after the kill, because the reference releases the output of a cycle that" \
                         " starts in the kill tick before the kill time, which the build, whose AI is killed, loses;" \
                         " E2 cannot show from which tick (the reference recorded no per-tick commands of this seed)"
          if (n != total) print "  information incomplete: " n + 0 " lines for " total " runs" }' "$INFO"
{
    echo "# E2 (scripts/equiv_host.sh): the identity of this run and its result; $OUT holds its lines"
    echo "$id0"
    echo "vehicles=$VEH"
    echo "scenarios=$n_scn"
    echo "expected=$n_exp"
    echo "runs=$total"
    echo "same=$same"
    echo "lines_sha256=$(sha256sum < "$OUT" | cut -c1-64)"
    if [ "$failed" -eq 0 ]; then echo "status=pass"; else echo "status=FAIL"; fi
} > "$ID.tmp" && mv "$ID.tmp" "$ID"
[ "$failed" -eq 0 ] || exit 1
