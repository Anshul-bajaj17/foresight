#!/bin/bash
# scripts/heldout.sh (PLAN.md decision 66) on made-up parts and lines.
#
# --check-parts DIR must pass when DIR's parts hold each of the 4,500 held-out seeds of RESULTS-3 exactly once
# (child, object and benign 1000 each, kill 600, ooc 400, slip 300, gust 200: 3,000,000 + 10,000 x class index + i),
# no part holds more than 400 (fs_equiv's bound), every part has its reference file, every seed has a reference line
# for foresight, and the 301 scenarios of tests/data/scenarios-equiv.txt and their 1,204 reference lines are the
# committed ones byte for byte; and fail, naming the seed or the part, when any of that is not so.
#
# --compare D A [SCN...] must count, class by class, the default build's runs with RESULTS-3's outcome and the seeds
# whose failure verdict, braking verdicts at -5 and -3 m/s^2 (20 ms or more; phantom braking in class benign), any
# printed field or the digest differ in the test build; list every changed seed; count as a verdict changed only a
# failure verdict (any class) or a phantom-braking verdict (class benign); and fail (status 1) when a default run is
# not the same as RESULTS-3's, a run is missing, extra, doubled or not made, a kill run's digest differs, or a
# foresight run of the test build did not have 120 rows; a verdict that changes is a result, not a failure.
#
#   tests/host/test_heldout.sh
set -u
cd "$(dirname "$0")/../.." || exit 2
d=$(mktemp -d build/test-heldout.XXXXXX 2>/dev/null) || { mkdir -p build && d=$(mktemp -d build/test-heldout.XXXXXX); } || exit 2
trap 'rm -rf -- "$d"' EXIT
pass=0
fail=0
check() {   # check <what> <expected status> <regex the output must match> <args to scripts/heldout.sh>...
    local what=$1 want=$2 re=$3 out rc
    shift 3
    out=$(scripts/heldout.sh "$@" 2>&1)
    rc=$?
    if [ "$rc" -eq "$want" ] && grep -Eq -- "$re" <<<"$out"; then
        pass=$((pass + 1))
    else
        fail=$((fail + 1))
        echo "FAIL: $what: status $rc (expected $want; output must match: $re), output:"
        sed 's/^/    /' <<<"$out" | head -40
    fi
}

# ------------------------------------------------------------------ --check-parts
# made-up parts: the 4,500 seeds round robin over 20 parts; the 301 of the equivalence set with their committed
# blocks and reference lines, the others with a short block and made-up reference lines
mkparts() {   # mkparts <dir> <parts>
    mkdir -p "$1"
    awk -v dir="$1" -v np="$2" '
        FNR == 1 { fi++ }
        fi == 1 && $1 == "scenario" { key = $2 " " $3; blk = ""; inb = 1 }
        fi == 1 && inb { blk = blk $0 "\n"; if ($1 == "end") { E[key] = blk; inb = 0 }; next }
        fi == 2 && $1 !~ /^#/ { R[$1 " " $2] = R[$1 " " $2] $0 "\n"; next }
        END {
            split("child object benign kill ooc slip gust", cl, " ")
            split("1000 1000 1000 600 400 300 200", sz, " ")
            base["child"] = 3000000; base["object"] = 3010000; base["slip"] = 3020000; base["gust"] = 3030000
            base["ooc"] = 3040000; base["kill"] = 3050000; base["benign"] = 3060000
            nv = split("normal brake-lane brake-ttc-hand foresight", vn, " ")
            i = 0
            for (c = 1; c <= 7; c++)
                for (j = 0; j < sz[c]; j++) {
                    key = cl[c] " " base[cl[c]] + j
                    k = i++ % np
                    f = dir "/scn-" k ".txt"; g = dir "/ref-" k ".txt"
                    if (key in E) printf "%s", E[key] > f
                    else printf "scenario %s\nT 0x1p+3\nend\n", key > f
                    if (key in R) printf "%s", R[key] > g
                    else for (v = 1; v <= nv; v++) printf "%s %s ok 0x1p+3 0x0p+0 0 0 none 0x1p+3\n", key, vn[v] > g
                }
        }' tests/data/scenarios-equiv.txt tests/data/reference-equiv.txt
}
mkparts "$d/p" 20
check "parts as exported" 0 '^PARTS PASS$' --check-parts "$d/p"
check "the count" 0 '4500 scenarios in 20 parts \(child 1000, object 1000, benign 1000, kill 600, ooc 400, slip 300, gust 200\), at most 225 in a part' --check-parts "$d/p"
check "the equivalence set" 0 'the 301 scenarios of tests/data/scenarios-equiv.txt: identical in 301 of 301; their reference lines: 1204 of 1204' --check-parts "$d/p"
# a seed missing, doubled, outside the set
cp -r "$d/p" "$d/q"
awk '$0 == "scenario object 3010999" { skip = 1 } !skip { print } skip && $1 == "end" { skip = 0 }' "$d/p/scn-19.txt" > "$d/q/scn-19.txt"
check "a seed missing" 1 'missing: object 3010999' --check-parts "$d/q"
check "a seed missing fails" 1 '^PARTS FAIL$' --check-parts "$d/q"
rm -rf "$d/q"; cp -r "$d/p" "$d/q"
printf 'scenario kill 3050007\nT 0x1p+3\nend\n' >> "$d/q/scn-3.txt"
check "a seed twice" 1 'more than once: kill 3050007' --check-parts "$d/q"
rm -rf "$d/q"; cp -r "$d/p" "$d/q"
printf 'scenario kill 3050600\nT 0x1p+3\nend\n' >> "$d/q/scn-3.txt"
check "a seed outside the set" 1 'not a held-out seed: kill 3050600' --check-parts "$d/q"
# one of the 301 not the committed block: one digit of one number
rm -rf "$d/q"; cp -r "$d/p" "$d/q"
f=$(grep -l '^scenario gust 3030014$' "$d"/q/scn-*.txt)
awk '$0 == "scenario gust 3030014" { inb = 1 } inb && $1 == "mu" { sub(/p/, "1p") ; inb = 0 } { print }' "$f" > "$d/t" && mv "$d/t" "$f"
check "an equivalence block changed" 1 'not the block of tests/data/scenarios-equiv.txt: gust 3030014' --check-parts "$d/q"
# a reference line of the 301 changed, a foresight reference line missing
rm -rf "$d/q"; cp -r "$d/p" "$d/q"
f=$(grep -l '^benign 3060005 foresight ' "$d"/q/ref-*.txt)
sed -i 's/^\(benign 3060005 foresight [a-z]*\) /\1x /' "$f"
check "an equivalence reference line changed" 1 'reference line not that of tests/data/reference-equiv.txt: benign 3060005 foresight' --check-parts "$d/q"
rm -rf "$d/q"; cp -r "$d/p" "$d/q"
f=$(grep -l '^slip 3020200 foresight ' "$d"/q/ref-*.txt)
sed -i '/^slip 3020200 foresight /d' "$f"
check "a foresight reference line missing" 1 'no reference line for foresight: slip 3020200' --check-parts "$d/q"
# a part without its reference file; a part with more than 400 scenarios
rm -rf "$d/q"; cp -r "$d/p" "$d/q"
rm "$d/q/ref-7.txt"
check "a reference file missing" 1 'part 7: no ref-7.txt' --check-parts "$d/q"
rm -rf "$d/q"; mkparts "$d/q" 11
check "a part too large" 1 'part 0: 410 scenarios \(fs_equiv holds at most 400\)' --check-parts "$d/q"
rm -rf "$d/q"; mkdir "$d/q"
check "no parts" 1 '^PARTS FAIL$' --check-parts "$d/q"
rm -rf "$d/q"

# ------------------------------------------------------------------ --compare
F='run child 3000001 foresight same end=ok/ok t_end=9.000000/9.000000 impact=0.0000/0.0000 hard=10/10 b3=30/30 trig=none/none v_end=1.000000/1.000000 digest=00000000000000c1 modes=1/2/3/4/5 reflexes=80/80'
B='run benign 3060002 foresight same end=ok/ok t_end=7.000000/7.000000 impact=0.0000/0.0000 hard=10/10 b3=10/10 trig=none/none v_end=11.000000/11.000000 digest=00000000000000b2 modes=1/2/3/4/5 reflexes=70/70'
K='run kill 3050003 foresight same end=object/object t_end=3.141000/3.141000 impact=2.5000/2.5000 hard=120/120 b3=300/300 trig=none/none v_end=2.500000/2.500000 digest=00000000000000a3 modes=1/2/3/4/5 reflexes=30/30'
printf '%s\n' "$F" "$B" "$K" > "$d/def.txt"
printf '%s\n' "$F rows=120-120" "$B rows=120-120" "$K rows=120-120" > "$d/all.txt"
printf 'scenario child 3000001\nend\nscenario benign 3060002\nend\nscenario kill 3050003\nend\n' > "$d/scn.txt"
check "all identical" 0 '^HELDOUT DEFAULT PASS: 3 of 3 foresight runs with RESULTS-3.s recorded outcome$' --compare "$d/def.txt" "$d/all.txt" "$d/scn.txt"
check "all identical: no verdict" 0 '^HELDOUT ALLROWS: 0 verdicts changed \(failure 0; phantom braking in class benign: at -5 m/s\^2 0, at -3 m/s\^2 0\)$' --compare "$d/def.txt" "$d/all.txt" "$d/scn.txt"
check "all identical: the check" 0 '^HELDOUT CHECK PASS$' --compare "$d/def.txt" "$d/all.txt" "$d/scn.txt"
check "kill identical" 0 'kill: digest identical in 1 of 1' --compare "$d/def.txt" "$d/all.txt"
check "rows" 0 'whose reflexes all had 120 rows: 3 of 3' --compare "$d/def.txt" "$d/all.txt"
# a failure that changes: a result, listed, not a failure of the check
printf '%s\n' "${F/end=ok\/ok/end=object/ok} rows=120-120" "$B rows=120-120" "$K rows=120-120" | sed '1s/impact=0.0000\/0.0000/impact=5.1234\/0.0000/' > "$d/a1.txt"
check "failure changed: counted" 0 '^HELDOUT ALLROWS: 1 verdict changed \(failure 1; phantom braking in class benign: at -5 m/s\^2 0, at -3 m/s\^2 0\)$' --compare "$d/def.txt" "$d/a1.txt"
check "failure changed: listed" 0 'verdict changed: child 3000001: failure: no \(ok\) -> yes \(object, impact 5.1234 m/s\)' --compare "$d/def.txt" "$d/a1.txt"
check "failure changed: class row" 0 '^  child +1 +1 +0 +0 +1 +0$' --compare "$d/def.txt" "$d/a1.txt"
# braking at -5 for 20 ms in benign (phantom braking) and in child (not phantom braking)
printf '%s\n' "$F rows=120-120" "${B/hard=10\/10/hard=25/10} rows=120-120" "$K rows=120-120" > "$d/a2.txt"
check "phantom -5 in benign" 0 '^HELDOUT ALLROWS: 1 verdict changed \(failure 0; phantom braking in class benign: at -5 m/s\^2 1, at -3 m/s\^2 0\)$' --compare "$d/def.txt" "$d/a2.txt"
check "phantom -5 listed" 0 'verdict changed: benign 3060002: phantom braking at -5 m/s\^2: no \(10 ms\) -> yes \(25 ms\)' --compare "$d/def.txt" "$d/a2.txt"
printf '%s\n' "${F/hard=10\/10/hard=25/10} rows=120-120" "$B rows=120-120" "$K rows=120-120" > "$d/a3.txt"
check "braking -5 in child: not a verdict" 0 '^HELDOUT ALLROWS: 0 verdicts changed' --compare "$d/def.txt" "$d/a3.txt"
check "braking -5 in child: counted in its column" 0 '^  child +1 +0 +1 +0 +1 +0$' --compare "$d/def.txt" "$d/a3.txt"
check "braking -5 in child: listed" 0 'changed: child 3000001: hard=10->25' --compare "$d/def.txt" "$d/a3.txt"
printf '%s\n' "$F rows=120-120" "${B/b3=10\/10/b3=20/10} rows=120-120" "$K rows=120-120" > "$d/a4.txt"
check "phantom -3 in benign" 0 '^HELDOUT ALLROWS: 1 verdict changed \(failure 0; phantom braking in class benign: at -5 m/s\^2 0, at -3 m/s\^2 1\)$' --compare "$d/def.txt" "$d/a4.txt"
# 19 ms is not 20: no verdict, but a field
printf '%s\n' "$F rows=120-120" "${B/b3=10\/10/b3=19/10} rows=120-120" "$K rows=120-120" > "$d/a5.txt"
check "19 ms: no verdict" 0 '^HELDOUT ALLROWS: 0 verdicts changed' --compare "$d/def.txt" "$d/a5.txt"
check "19 ms: a field" 0 '^  benign +1 +0 +0 +0 +1 +0$' --compare "$d/def.txt" "$d/a5.txt"
# a final speed, a digest
printf '%s\n' "${F/v_end=1.000000/v_end=1.000001} rows=120-120" "$B rows=120-120" "$K rows=120-120" > "$d/a6.txt"
check "final speed" 0 'changed: child 3000001: v_end=1.000000->1.000001' --compare "$d/def.txt" "$d/a6.txt"
printf '%s\n' "${F/digest=00000000000000c1/digest=00000000000000ff} rows=120-120" "$B rows=120-120" "$K rows=120-120" > "$d/a7.txt"
check "digest only" 0 '^  child +1 +0 +0 +0 +0 +1$' --compare "$d/def.txt" "$d/a7.txt"
check "digest only: listed" 0 'changed: child 3000001: digest only' --compare "$d/def.txt" "$d/a7.txt"
check "totals" 0 '^  all +3 +0 +0 +0 +0 +1$' --compare "$d/def.txt" "$d/a7.txt"
# a kill run whose digest differs: the check fails
printf '%s\n' "$F rows=120-120" "$B rows=120-120" "${K/digest=00000000000000a3/digest=00000000000000ff} rows=120-120" > "$d/a8.txt"
check "kill digest differs" 1 'kill: digest identical in 0 of 1' --compare "$d/def.txt" "$d/a8.txt"
check "kill digest differs: the check" 1 '^HELDOUT CHECK FAIL' --compare "$d/def.txt" "$d/a8.txt"
# a default run not the same as RESULTS-3's
printf '%s\n' "${F/ same / DIFF }" "$B" "$K" > "$d/d1.txt"
check "default DIFF" 1 '^HELDOUT DEFAULT FAIL: 2 of 3 foresight runs with RESULTS-3.s recorded outcome$' --compare "$d/d1.txt" "$d/all.txt"
check "default DIFF listed" 1 'not the same as RESULTS-3: child 3000001' --compare "$d/d1.txt" "$d/all.txt"
check "default by class" 1 '^  child: 0 of 1 the same$' --compare "$d/d1.txt" "$d/all.txt"
# rows fewer than 120, or none printed
printf '%s\n' "$F rows=50-120" "$B rows=120-120" "$K rows=120-120" > "$d/a9.txt"
check "rows 50" 1 'rows not 120: child 3000001 rows=50-120' --compare "$d/def.txt" "$d/a9.txt"
printf '%s\n' "$F" "$B rows=120-120" "$K rows=120-120" > "$d/a9.txt"
check "rows none" 1 'rows not 120: child 3000001 rows=\(none\)' --compare "$d/def.txt" "$d/a9.txt"
# missing, extra, twice, not made
printf '%s\n' "$F rows=120-120" "$K rows=120-120" > "$d/a10.txt"
check "missing in the test build" 1 'missing in the test build: benign 3060002' --compare "$d/def.txt" "$d/a10.txt"
printf '%s\n' "$F" "$K" > "$d/d2.txt"
check "missing in the default build" 1 'missing in the default build: benign 3060002' --compare "$d/d2.txt" "$d/all.txt"
printf '%s\n' "$F rows=120-120" "$B rows=120-120" "$K rows=120-120" "$B rows=120-120" > "$d/a11.txt"
check "twice" 1 'more than once in the test build: benign 3060002' --compare "$d/def.txt" "$d/a11.txt"
printf '%s\n' "$F" "$B" "$K" 'run kill 3050004 foresight NOREF' > "$d/d3.txt"
check "not made" 1 'not made in the default build: run kill 3050004 foresight NOREF' --compare "$d/d3.txt" "$d/all.txt"
printf '%s\n' "$F rows=120-120" "$B rows=120-120" "$K rows=120-120" 'run kill 3050004 foresight ERROR (memory, or a bound of this build exceeded)' > "$d/a12.txt"
check "not made (error)" 1 'not made in the test build: run kill 3050004 foresight ERROR' --compare "$d/def.txt" "$d/a12.txt"
# a scenario of the parts with no run
printf 'scenario child 3000001\nend\nscenario benign 3060002\nend\nscenario kill 3050003\nend\nscenario ooc 3040009\nend\n' > "$d/scn2.txt"
check "a scenario without a run" 1 'no run of foresight: ooc 3040009' --compare "$d/def.txt" "$d/all.txt" "$d/scn2.txt"
check "a scenario without a run: the check" 1 '^HELDOUT CHECK FAIL' --compare "$d/def.txt" "$d/all.txt" "$d/scn2.txt"
# no lines at all
: > "$d/e.txt"
check "empty" 1 '^HELDOUT CHECK FAIL' --compare "$d/e.txt" "$d/e.txt"

echo "test_heldout: $pass passed, $fail failed"
[ "$fail" -eq 0 ]
