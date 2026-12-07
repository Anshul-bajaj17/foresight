#!/bin/bash
# PLAN.md decision 60 (the independent review's F5): E2 with a test build in which foresight's AI computes its rows
# past 0.4 s in every scenario. Those rows (the drive predicted to 1.2 s, and the street's thresholds there) serve
# the loop once the AI is late, and the thresholds past row 41 are also read by the imagined futures; the build,
# like the reference, computes them only in scenarios with a scripted kill (src/ai/foresee.h, fs_stall_slots). The test build (build/host/allrows/fs_equiv, compiled with -DFS_TEST_ALL_ROWS;
# make equiv-allrows) runs the 1,204 runs of the equivalence set, and every run must have the outcome it has with
# the default build (build/equiv-host.txt, from make equiv-host on this tree): the same end, end time, impact speed,
# longest runs of hard and -3 m/s^2 braking, brake rule's first trigger and final speed, as printed, and the same
# verdict against the reference. Each foresight run's adopted reflexes must all have had 120 rows (the flag took
# effect). How many runs also have the same digest (every tick's command and the final state) is printed.
#
#   scripts/equiv_allrows.sh                  run the test build, then compare (needs build/equiv-host.txt and
#                                             its .id, of this tree and build, status pass)
#   scripts/equiv_allrows.sh --compare A B    compare only: A the default build's lines, B the test build's
#
# Exit 0 if every outcome is identical and every foresight run had 120 rows; 1 if not; 2 if it cannot run.
set -u -o pipefail
cd "$(dirname "$0")/.." || exit 2

compare() {
    local a=$1 b=$2
    [ -r "$a" ] && [ -r "$b" ] || { echo "equiv_allrows: cannot read $a or $b" >&2; return 2; }
    awk '
        function field(line, name,    i, n, f) {
            n = split(line, f, " ")
            for (i = 1; i <= n; i++) if (index(f[i], name "=") == 1) return substr(f[i], length(name) + 2)
            return "(none)"
        }
        function outcome(line,    f) {
            split(line, f, " ")
            return f[5] " end=" field(line, "end") " t_end=" field(line, "t_end") " impact=" field(line, "impact") \
                   " hard=" field(line, "hard") " b3=" field(line, "b3") " trig=" field(line, "trig") \
                   " v_end=" field(line, "v_end")
        }
        $1 != "run" { next }
        { key = $2 " " $3 " " $4 }
        FNR == NR { if (key in A) dupa++; A[key] = outcome($0); D[key] = field($0, "digest"); na++; next }
        {
            nb++
            if (key in B) { dupb++; next }
            B[key] = 1
            if (!(key in A)) { if (++extra <= 20) print "  only in the test build: " key; bad++; next }
            if (outcome($0) == A[key]) same++
            else { if (++diff <= 20) print "  outcome differs: " key ": " A[key] " / " outcome($0); bad++ }
            if (field($0, "digest") == D[key]) dsame++
            if ($4 == "foresight") {
                nf++
                if (field($0, "rows") == "120-120") rows++
                else { if (++rowbad <= 20) print "  rows not 120: " key " rows=" field($0, "rows"); bad++ }
            }
        }
        END {
            for (k in A) if (!(k in B)) { if (++miss <= 20) print "  missing in the test build: " k; bad++ }
            if (dupa || dupb) { print "  runs more than once: " dupa + 0 " in the default build'"'"'s lines, " dupb + 0 \
                                      " in the test build'"'"'s"; bad++ }
            printf "E2 with the rows past 0.4 s in every scenario (FS_TEST_ALL_ROWS): outcome identical to the default" \
                   " build'"'"'s in %d of %d runs (%d in the default build'"'"'s lines); digest identical in %d;" \
                   " foresight runs whose reflexes all had 120 rows: %d of %d\n", same, nb, na, dsame, rows, nf
            if (na == 0 || nb == 0) bad++
            print (bad ? "ALLROWS FAIL" : "ALLROWS PASS")
            exit (bad ? 1 : 0)
        }' "$a" "$b"
}

if [ "${1:-}" = "--compare" ]; then
    [ $# -eq 3 ] || { echo "usage: $0 --compare A B" >&2; exit 2; }
    compare "$2" "$3"
    exit $?
fi

BIN=build/host/allrows/fs_equiv
DEF=build/equiv-host.txt
OUT=build/equiv-allrows.txt
SCN=tests/data/scenarios-equiv.txt
VEH=normal,brake-lane,brake-ttc-hand,foresight
N=${FS_EQUIV_JOBS:-$(nproc)}
[ -x "$BIN" ] || { echo "build it first: make $BIN" >&2; exit 2; }
make -q "$BIN" build/host/fs_equiv >/dev/null 2>&1 || { echo "$BIN or build/host/fs_equiv is not up to date: make equiv-allrows" >&2; exit 2; }
# the default build's lines must be this tree's and this build's, and have passed
id=$(scripts/e2_identity.sh) || exit 2
[ -r "$DEF" ] && [ -r "${DEF%.txt}.id" ] || { echo "$DEF or its .id is missing: make equiv-host first" >&2; exit 2; }
if [ "$(head -n 7 "${DEF%.txt}.id" | tail -n 6)" != "$id" ] || ! grep -qx 'status=pass' "${DEF%.txt}.id"; then
    echo "$DEF is not E2 of this tree and build/host/fs_equiv, or did not pass: make equiv-host first" >&2
    exit 2
fi
tmp=build/equiv-allrows-parts
mkdir -p "$tmp"
pids=()
for i in $(seq 0 $((N - 1))); do
    "$BIN" "$SCN" tests/data/reference-equiv.txt --vehicles "$VEH" --part "$i/$N" > "$tmp/part$i.txt" &
    pids+=($!)
done
failed=0
for i in $(seq 0 $((N - 1))); do
    wait "${pids[$i]}" || { echo "part $i/$N: $BIN ended with status $?"; failed=1; }
done
for i in $(seq 0 $((N - 1))); do cat "$tmp/part$i.txt"; done | sort -k2,2 -k3,3n -k4,4 > "$OUT"
total=$(grep -c '^run ' "$OUT")
same=$(grep -c ' same ' "$OUT")
echo "E2 with $BIN: $same of $total runs with the reference's outcome (vehicles: $VEH)"
echo "lines: $OUT, sha256 $(sha256sum < "$OUT" | cut -c1-64); the default build's: $DEF, sha256 $(sha256sum < "$DEF" | cut -c1-64)"
compare "$DEF" "$OUT"
rc=$?
[ "$same" -eq "$total" ] || { echo "runs without the reference's outcome:"; grep -v ' same ' "$OUT" | head -20; rc=1; }
[ "$failed" -eq 0 ] || rc=1
exit "$rc"
