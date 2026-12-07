#!/bin/bash
# The comparison of scripts/equiv_allrows.sh (PLAN.md decision 60) on made-up lines: it must pass when every
# outcome is identical (a digest may differ) and every foresight run had 120 rows, and fail, naming the run, when an
# outcome differs, a run is missing or extra, or a foresight run's reflexes had fewer rows or none are printed.
#
#   tests/host/test_equiv_allrows.sh
set -u
cd "$(dirname "$0")/../.." || exit 2
d=$(mktemp -d build/test-allrows.XXXXXX 2>/dev/null) || { mkdir -p build && d=$(mktemp -d build/test-allrows.XXXXXX); } || exit 2
trap 'rm -rf -- "$d"' EXIT
pass=0
fail=0
check() {   # check <what> <expected status> <regex the output must match> <A> <B>
    local out rc
    out=$(scripts/equiv_allrows.sh --compare "$4" "$5" 2>&1)
    rc=$?
    if [ "$rc" -eq "$2" ] && grep -Eq -- "$3" <<<"$out"; then
        pass=$((pass + 1))
    else
        fail=$((fail + 1))
        echo "FAIL: $1: status $rc (expected $2), output:"
        sed 's/^/    /' <<<"$out"
    fi
}
L1='run child 3000000 normal same end=none/none t_end=12.000000/12.000000 impact=0.0000/0.0000 hard=0/0 b3=0/0 trig=none/none v_end=8.000000/8.000000 digest=00000000000000a1'
L2='run kill 3050000 brake-lane same end=hazard/hazard t_end=3.141000/3.141000 impact=2.5000/2.5000 hard=120/120 b3=300/300 trig=2.100/2.100 v_end=2.500000/2.500000 digest=00000000000000b2'
L3='run object 3010000 foresight same end=none/none t_end=9.000000/9.000000 impact=0.0000/0.0000 hard=40/40 b3=80/80 trig=none/none v_end=0.000000/0.000000 digest=00000000000000c3 modes=1/2/3/4/5 reflexes=80/79'
printf '%s\n' "$L1" "$L2" "$L3" > "$d/a.txt"
# identical outcomes, the foresight run with 120 rows, one digest different: pass
printf '%s\n' "$L1" "${L2/digest=00000000000000b2/digest=00000000000000ff}" "$L3 rows=120-120" > "$d/b.txt"
check "identical outcomes" 0 'outcome identical .* in 3 of 3 runs .*digest identical in 2; .*120 rows: 1 of 1$' "$d/a.txt" "$d/b.txt"
check "the verdict" 0 '^ALLROWS PASS$' "$d/a.txt" "$d/b.txt"
# an end time that differs
printf '%s\n' "$L1" "${L2/t_end=3.141000/t_end=3.142000}" "$L3 rows=120-120" > "$d/c.txt"
check "end time differs" 1 'outcome differs: kill 3050000 brake-lane' "$d/a.txt" "$d/c.txt"
# an impact speed, a final speed, a trigger, the verdict word
printf '%s\n' "$L1" "${L2/impact=2.5000/impact=2.5100}" "$L3 rows=120-120" > "$d/c.txt"
check "impact differs" 1 'outcome differs: kill 3050000 brake-lane' "$d/a.txt" "$d/c.txt"
printf '%s\n' "${L1/v_end=8.000000/v_end=8.000001}" "$L2" "$L3 rows=120-120" > "$d/c.txt"
check "final speed differs" 1 'outcome differs: child 3000000 normal' "$d/a.txt" "$d/c.txt"
printf '%s\n' "$L1" "${L2/trig=2.100/trig=2.101}" "$L3 rows=120-120" > "$d/c.txt"
check "trigger differs" 1 'outcome differs: kill 3050000 brake-lane' "$d/a.txt" "$d/c.txt"
printf '%s\n' "${L1/ same / DIFF }" "$L2" "$L3 rows=120-120" > "$d/c.txt"
check "verdict differs" 1 'outcome differs: child 3000000 normal' "$d/a.txt" "$d/c.txt"
printf '%s\n' "$L1" "$L2" "${L3/hard=40/hard=41} rows=120-120" > "$d/c.txt"
check "braking run differs" 1 'outcome differs: object 3010000 foresight' "$d/a.txt" "$d/c.txt"
# a run missing, a run extra
printf '%s\n' "$L1" "$L3 rows=120-120" > "$d/c.txt"
check "run missing" 1 'missing in the test build: kill 3050000 brake-lane' "$d/a.txt" "$d/c.txt"
printf '%s\n' "$L1" "$L2" "$L3 rows=120-120" "${L1/3000000/3000001}" > "$d/c.txt"
check "run extra" 1 'only in the test build: child 3000001 normal' "$d/a.txt" "$d/c.txt"
# foresight's rows: fewer than 120, or not printed
printf '%s\n' "$L1" "$L2" "$L3 rows=50-120" > "$d/c.txt"
check "rows 50" 1 'rows not 120: object 3010000 foresight rows=50-120' "$d/a.txt" "$d/c.txt"
printf '%s\n' "$L1" "$L2" "$L3" > "$d/c.txt"
check "rows not printed" 1 'rows not 120: object 3010000 foresight rows=\(none\)' "$d/a.txt" "$d/c.txt"
check "the verdict when it fails" 1 '^ALLROWS FAIL$' "$d/a.txt" "$d/c.txt"
# no lines at all
: > "$d/e.txt"
check "empty" 1 '^ALLROWS FAIL$' "$d/e.txt" "$d/b.txt"
echo "equiv_allrows comparison (decision 60): $pass passed, $fail failed"
[ "$fail" -eq 0 ]
