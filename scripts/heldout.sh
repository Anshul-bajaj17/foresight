#!/bin/bash
# PLAN.md decision 66 (the owner's F5 decision of 2 December, notes/brief.md): foresight on every held-out seed of
# RESULTS-3, the 4,500 scenarios of its final run (child, object and benign 1000 each, kill 600, ooc 400, slip 300,
# gust 200), in both builds of fs_equiv. Host runs of our C build, not QEMU.
#   - The default build (build/host/fs_equiv): each run against RESULTS-3's recorded outcome for that seed
#     (feasibility/results/v2-final.jsonl.gz), with E2's definition of the same outcome (src/sim/equiv_main.c). This
#     extends equivalence from the 301 seeds of the equivalence set to all of them, for foresight.
#   - The test build of decision 60 (build/host/allrows/fs_equiv, -DFS_TEST_ALL_ROWS) against the default build:
#     whether foresight fails (a collision, a spin or leaving the road: an end other than ok), and whether it brakes
#     at or below -5 and at or below -3 m/s^2 for 20 ms or more, which in class benign is RESULTS-3's phantom braking
#     (feasibility/report3.py). A verdict changed is a failure verdict, in any class, or a phantom-braking verdict, in
#     class benign. Every other printed field and the digest are counted and listed, and decide nothing. In class
#     kill both builds compute every row (src/ai/foresee.h, fs_stall_slots), so its runs must have the same digest.
#
#   scripts/heldout.sh                          check build/heldout's parts, run both builds on them, compare
#   scripts/heldout.sh --check-parts DIR        check the parts only
#   scripts/heldout.sh --compare D A [SCN...]   compare only: D the default build's lines, A the test build's; SCN,
#                                               scenario files each of whose scenarios must have a run in both
#
# The parts come from tools/export_scenarios.py heldout, which needs NumPy 2.5.5, the environment of the final run:
# DIR/scn-K.txt and DIR/ref-K.txt (K = 0 to 19, the scenarios round robin), since fs_equiv holds at most 400
# scenarios. The check of the parts: each of the 4,500 seeds exactly once and no other, at most 400 in a part, each
# part with its reference file, each seed with a reference line for foresight, and the 301 scenarios of
# tests/data/scenarios-equiv.txt and their 1,204 lines of tests/data/reference-equiv.txt byte for byte (so the
# export's environment gives the bits of the committed data).
#
# A full run writes build/heldout/default.txt and allrows.txt (fs_equiv's lines, sorted). Exit 0 when every run was
# made exactly once in each build, all default runs have RESULTS-3's outcome, every kill digest is the same, and
# every foresight run of the test build had 120 rows; 1 if not; 2 if it cannot run. A verdict that changes in the
# test build is the result, and does not change the status.
set -u -o pipefail
cd "$(dirname "$0")/.." || exit 2
EQUIV_SCN=tests/data/scenarios-equiv.txt
EQUIV_REF=tests/data/reference-equiv.txt
MAXP=400

# the held-out set (RESULTS-3.md, "What was run"): 3,000,000 + 10,000 x class index (fs/scenarios.py CLASSES) + i
SET_AWK='
    BEGIN {
        ncl = split("child object benign kill ooc slip gust", cl, " ")
        split("1000 1000 1000 600 400 300 200", sz, " ")
        base["child"] = 3000000; base["object"] = 3010000; base["slip"] = 3020000; base["gust"] = 3030000
        base["ooc"] = 3040000; base["kill"] = 3050000; base["benign"] = 3060000
        for (c = 1; c <= ncl; c++) for (j = 0; j < sz[c]; j++) { want[cl[c] " " base[cl[c]] + j] = cl[c]; nwant++ }
    }'

check_parts() {
    local dir=$1 f k n bad=0 scn=() refs=()
    for f in "$dir"/scn-*.txt; do
        [ -e "$f" ] || continue
        k=${f##*/scn-}
        k=${k%.txt}
        if [ -r "$dir/ref-$k.txt" ]; then refs+=("$dir/ref-$k.txt"); else echo "  part $k: no ref-$k.txt"; bad=1; fi
        n=$(grep -c '^scenario ' "$f")
        if [ "$n" -gt "$MAXP" ]; then echo "  part $k: $n scenarios (fs_equiv holds at most $MAXP)"; bad=1; fi
        scn+=("$f")
    done
    if [ ${#scn[@]} -eq 0 ]; then
        echo "  no parts in $dir (tools/export_scenarios.py heldout --dir $dir)"
        echo "PARTS FAIL"
        return 1
    fi
    awk -v escn="$EQUIV_SCN" -v eref="$EQUIV_REF" -v nparts=${#scn[@]} -v bad=$bad -v maxp=$MAXP "$SET_AWK"'
        FILENAME == escn {
            if ($1 == "scenario") { key = $2 " " $3; blk = ""; inb = 1 }
            if (inb) { blk = blk $0 "\n"; if ($1 == "end") { E[key] = blk; ne++; inb = 0 } }
            next
        }
        FILENAME == eref { if ($0 !~ /^#/ && NF) { R[$1 " " $2 " " $3] = $0; nr++ }; next }
        FILENAME ~ /\/scn-[^\/]*$/ {
            if (FNR == 1) { if (np > maxn) maxn = np; np = 0 }
            if ($1 == "scenario") {
                key = $2 " " $3; total++; np++; inb = 0
                if (++seen[key] == 2) { print "  more than once: " key; bad = 1 }
                if (!(key in want)) { print "  not a held-out seed: " key; bad = 1 }
                else if (seen[key] == 1) ncls[want[key]]++
                if (key in E) { inb = 1; blk = "" }
            }
            if (inb) {
                blk = blk $0 "\n"
                if ($1 == "end") {
                    inb = 0
                    if (blk == E[key]) { if (!(key in eqk)) { eqk[key] = 1; eq++ } }
                    else { print "  not the block of " escn ": " key; bad = 1 }
                }
            }
            next
        }
        {
            if ($0 ~ /^#/ || NF == 0) next
            k3 = $1 " " $2 " " $3
            if ($3 == "foresight") hasf[$1 " " $2] = 1
            if (k3 in R) {
                rseen[k3] = 1
                if ($0 == R[k3]) { if (!(k3 in reqk)) { reqk[k3] = 1; req++ } }
                else { print "  reference line not that of " eref ": " k3; bad = 1 }
            }
        }
        END {
            if (np > maxn) maxn = np
            for (k in want) {
                if (!(k in seen)) { if (++miss <= 50) print "  missing: " k; bad = 1 }
                else if (!(k in hasf)) { if (++nof <= 50) print "  no reference line for foresight: " k; bad = 1 }
            }
            if (miss > 50) print "  ... " miss " seeds missing in all"
            if (nof > 50) print "  ... " nof " seeds without a reference line for foresight in all"
            for (k in R) if (!(k in rseen)) { if (++rmiss <= 50) print "  reference line missing: " k; bad = 1 }
            if (rmiss > 50) print "  ... " rmiss " reference lines of " eref " missing in all"
            for (k in E) if (!(k in seen)) bad = 1
            printf "parts: %d scenarios in %d parts (", total, nparts
            for (c = 1; c <= ncl; c++) printf "%s%s %d", (c > 1 ? ", " : ""), cl[c], ncls[cl[c]]
            printf "), at most %d in a part (fs_equiv holds %d)\n", maxn, maxp
            printf "the %d scenarios of %s: identical in %d of %d; their reference lines: %d of %d\n", ne, escn, eq, ne,
                   req, nr
            if (total != nwant || eq != ne || req != nr) bad = 1
            print (bad ? "PARTS FAIL" : "PARTS PASS")
            exit (bad ? 1 : 0)
        }' "$EQUIV_SCN" "$EQUIV_REF" "${scn[@]}" ${refs[@]+"${refs[@]}"}
}

compare() {   # compare D A [SCN...]
    local D=$1 A=$2
    shift 2
    [ -r "$D" ] && [ -r "$A" ] || { echo "heldout: cannot read $D or $A" >&2; return 2; }
    awk -v Dn="$D" -v An="$A" '
        function field(line, name,    i, n, f) {
            n = split(line, f, " ")
            for (i = 1; i <= n; i++) if (index(f[i], name "=") == 1) return substr(f[i], length(name) + 2)
            return "(none)"
        }
        function c(line, name,    v) { v = field(line, name); sub(/\/.*/, "", v); return v }   # the C run value
        function yn(x) { return x ? "yes" : "no" }
        FILENAME == Dn || FILENAME == An {
            if ($1 != "run") next
            b = (FILENAME == Dn) ? "D" : "A"
            bn = (b == "D") ? "default" : "test"
            key = $2 " " $3 " " $4
            if ($5 != "same" && $5 != "DIFF") { print "  not made in the " bn " build: " $0; prob++; next }
            if ((b, key) in L) { print "  more than once in the " bn " build: " $2 " " $3; prob++; next }
            L[b, key] = $0
            if (b == "D") order[++nd] = key; else aorder[++na] = key
            cls[key] = $2
            next
        }
        $1 == "scenario" { sc[$2 " " $3 " foresight"] = 1; next }
        END {
            ncl = split("child object benign kill ooc slip gust", cl, " ")
            for (i = 1; i <= nd; i++) {
                k = order[i]; x = cls[k]; dl = L["D", k]
                nD[x]++; tD++
                split(k, kk, " ")
                if (dl ~ / same /) { sD[x]++; tsD++ }
                else notsame[++nns] = "  not the same as RESULTS-3: " kk[1] " " kk[2] ": " dl
                if (!(("A", k) in L)) { print "  missing in the test build: " kk[1] " " kk[2]; prob++; continue }
                al = L["A", k]
                n[x]++; tn++
                if (al ~ / same /) tsA++
                fD = c(dl, "end") != "ok"; fA = c(al, "end") != "ok"
                hD = c(dl, "hard") + 0 >= 20; hA = c(al, "hard") + 0 >= 20
                bD = c(dl, "b3") + 0 >= 20; bA = c(al, "b3") + 0 >= 20
                if (fD != fA) {
                    nf[x]++; tf++; vc++
                    vl[++nvl] = sprintf("  verdict changed: %s %s: failure: %s (%s%s) -> %s (%s%s)", kk[1], kk[2], yn(fD),
                                        c(dl, "end"), fD ? ", impact " c(dl, "impact") " m/s" : "", yn(fA), c(al, "end"),
                                        fA ? ", impact " c(al, "impact") " m/s" : "")
                }
                if (hD != hA) {
                    nh[x]++; th++
                    if (x == "benign") { p5++; vc++
                        vl[++nvl] = sprintf("  verdict changed: %s %s: phantom braking at -5 m/s^2: %s (%s ms) -> %s (%s ms)",
                                            kk[1], kk[2], yn(hD), c(dl, "hard"), yn(hA), c(al, "hard")) }
                }
                if (bD != bA) {
                    nb[x]++; tb++
                    if (x == "benign") { p3++; vc++
                        vl[++nvl] = sprintf("  verdict changed: %s %s: phantom braking at -3 m/s^2: %s (%s ms) -> %s (%s ms)",
                                            kk[1], kk[2], yn(bD), c(dl, "b3"), yn(bA), c(al, "b3")) }
                }
                diff = ""
                nfl = split("end t_end impact hard b3 trig v_end", fl, " ")
                for (j = 1; j <= nfl; j++)
                    if (c(dl, fl[j]) != c(al, fl[j])) diff = diff (diff == "" ? "" : ", ") fl[j] "=" c(dl, fl[j]) "->" c(al, fl[j])
                dg = field(dl, "digest") != field(al, "digest")
                if (diff != "") { na_[x]++; ta++ }
                if (dg) { ng[x]++; tg++ }
                if (diff != "" || dg) {
                    if (fD != fA || (x == "benign" && (hD != hA || bD != bA))) sv++
                    cl_[++ncl_] = "  changed: " kk[1] " " kk[2] ": " (diff != "" ? diff (dg ? " (and the digest)" : "") : "digest only")
                }
                if (x == "kill") { nk++; if (!dg) kid++ }
                if (kk[3] == "foresight") {
                    nfo++
                    if (field(al, "rows") == "120-120") rows++
                    else { print "  rows not 120: " kk[1] " " kk[2] " rows=" field(al, "rows"); prob++ }
                }
            }
            for (i = 1; i <= na; i++) {
                k = aorder[i]; x = cls[k]
                nA[x]++
                split(k, kk, " ")
                if (!(("D", k) in L)) { print "  missing in the default build: " kk[1] " " kk[2]; prob++ }
            }
            for (k in sc) if (!(("D", k) in L) || !(("A", k) in L)) { split(k, kk, " "); print "  no run of foresight: " kk[1] " " kk[2]; prob++ }

            print "default build against RESULTS-3'"'"'s recorded outcome (E2'"'"'s definition of the same outcome):"
            for (j = 1; j <= ncl; j++) if (nD[cl[j]]) printf "  %s: %d of %d the same\n", cl[j], sD[cl[j]], nD[cl[j]]
            printf "  all: %d of %d the same\n", tsD, tD
            for (i = 1; i <= nns; i++) print notsame[i]
            print "test build (-DFS_TEST_ALL_ROWS) against the default build: seeds whose verdict, field or digest differs"
            printf "  %-8s %6s %8s %7s %8s %10s %7s\n", "class", "seeds", "failure", "hard-5", "brake-3", "any field", "digest"
            for (j = 1; j <= ncl; j++) { x = cl[j]
                if (n[x] || nA[x]) printf "  %-8s %6d %8d %7d %8d %10d %7d\n", x, n[x], nf[x], nh[x], nb[x], na_[x], ng[x] }
            printf "  %-8s %6d %8d %7d %8d %10d %7d\n", "all", tn, tf, th, tb, ta, tg
            print "  (failure: a collision, a spin or leaving the road, or not; hard-5 and brake-3: braking at or below -5 and" \
                  " at or below -3 m/s^2 for 20 ms or more, or not, which in class benign is RESULTS-3'"'"'s phantom braking;" \
                  " any field: end, end time, impact speed, the longest runs of braking at -5 and -3 m/s^2, a rule'"'"'s" \
                  " first trigger or the final speed; digest: every tick'"'"'s command and the final state)"
            printf "seeds with a verdict changed (failure, any class; phantom braking, class benign): %d\n", sv
            for (i = 1; i <= nvl; i++) print vl[i]
            printf "every seed with a field or the digest changed (%d; the default build'"'"'s value, then the test build'"'"'s):\n", ncl_
            for (i = 1; i <= ncl_; i++) print cl_[i]
            printf "kill: digest identical in %d of %d (both builds compute every row there)\n", kid, nk
            printf "test build: foresight runs whose reflexes all had 120 rows: %d of %d\n", rows, nfo
            printf "test build: %d of %d foresight runs with RESULTS-3'"'"'s recorded outcome (reported, decides nothing)\n", tsA, tn

            dpass = (tD > 0 && tsD == tD)
            printf "HELDOUT DEFAULT %s: %d of %d foresight runs with RESULTS-3'"'"'s recorded outcome\n", dpass ? "PASS" : "FAIL", tsD, tD
            printf "HELDOUT ALLROWS: %d verdict%s changed (failure %d; phantom braking in class benign: at -5 m/s^2 %d," \
                   " at -3 m/s^2 %d)\n", vc, vc == 1 ? "" : "s", tf, p5 + 0, p3 + 0
            why = ""
            if (prob) why = why "; " prob " run" (prob == 1 ? "" : "s") " missing, extra, doubled, not made or with rows not 120"
            if (kid != nk) why = why "; " nk - kid " kill digest" (nk - kid == 1 ? "" : "s") " differ"
            if (tD == 0 || tn == 0) why = why "; no runs"
            print (why == "" ? "HELDOUT CHECK PASS" : "HELDOUT CHECK FAIL" why)
            exit ((dpass && why == "") ? 0 : 1)
        }' "$D" "$A" "$@"
}

case "${1:-}" in
--check-parts)
    [ $# -eq 2 ] || { echo "usage: $0 --check-parts DIR" >&2; exit 2; }
    check_parts "$2"
    exit $?
    ;;
--compare)
    [ $# -ge 3 ] || { echo "usage: $0 --compare D A [SCN...]" >&2; exit 2; }
    shift
    compare "$@"
    exit $?
    ;;
"") ;;
*) echo "usage: $0 [--check-parts DIR | --compare D A [SCN...]]" >&2; exit 2 ;;
esac

DIR=build/heldout
DEF=build/host/fs_equiv
ALL=build/host/allrows/fs_equiv
echo "Foresight on RESULTS-3's 4,500 held-out seeds, in the default build and in the test build -DFS_TEST_ALL_ROWS" \
     "(PLAN.md decision 66): host runs of our C build, not QEMU"
echo "== the parts: $DIR (tools/export_scenarios.py heldout, NumPy 2.5.5)"
check_parts "$DIR" || exit 1
for b in "$DEF" "$ALL"; do [ -x "$b" ] || { echo "build it first: make heldout" >&2; exit 2; }; done
make -q "$DEF" "$ALL" >/dev/null 2>&1 || { echo "$DEF or $ALL is not up to date: make heldout" >&2; exit 2; }
ident() {
    git rev-parse HEAD 2>/dev/null
    git status --porcelain -- . ':!reports' 2>/dev/null | sha256sum | cut -c1-64
    sha256sum "$DEF" "$ALL" "$DIR"/scn-*.txt "$DIR"/ref-*.txt | cut -c1-64
}
id0=$(ident)
parts=()
for f in "$DIR"/scn-*.txt; do k=${f##*/scn-}; parts+=("${k%.txt}"); done
mapfile -t sorted < <(printf '%s\n' "${parts[@]}" | sort -n)
echo "scenarios: sha256 $(for k in "${sorted[@]}"; do cat "$DIR/scn-$k.txt"; done | sha256sum | cut -c1-64)" \
     "(the parts in order); reference: sha256 $(for k in "${sorted[@]}"; do cat "$DIR/ref-$k.txt"; done | sha256sum | cut -c1-64)"
echo "$DEF: sha256 $(sha256sum < "$DEF" | cut -c1-64); $ALL: sha256 $(sha256sum < "$ALL" | cut -c1-64)"
N=${FS_EQUIV_JOBS:-$(nproc)}
tmp=$DIR/runs
rm -rf -- "$tmp"
mkdir -p "$tmp" || exit 2
echo "== both builds, foresight only, ${#sorted[@]} parts each, $N at a time"
for b in default allrows; do for k in "${sorted[@]}"; do echo "$b $k"; done; done |
    xargs -P "$N" -L 1 bash -c '
        bin=build/host/fs_equiv; [ "$1" = allrows ] && bin=build/host/allrows/fs_equiv
        "$bin" "build/heldout/scn-$2.txt" "build/heldout/ref-$2.txt" --vehicles foresight \
            > "build/heldout/runs/$1-$2.txt" 2> "build/heldout/runs/$1-$2.err"
        echo $? > "build/heldout/runs/$1-$2.rc"' _
failed=0
for b in default allrows; do
    for k in "${sorted[@]}"; do
        rc=$(cat "$tmp/$b-$k.rc" 2>/dev/null) || rc=none
        if [ "$rc" != 0 ]; then
            echo "part $k, $b build: fs_equiv ended with status $rc"
            sed 's/^/    /' "$tmp/$b-$k.err" 2>/dev/null
            failed=1
        fi
    done
    for k in "${sorted[@]}"; do cat "$tmp/$b-$k.txt" 2>/dev/null; done | sort -k2,2 -k3,3n -k4,4 > "$DIR/$b.txt"
done
echo "lines: $DIR/default.txt, sha256 $(sha256sum < "$DIR/default.txt" | cut -c1-64); $DIR/allrows.txt, sha256" \
     "$(sha256sum < "$DIR/allrows.txt" | cut -c1-64)"
echo "== the comparison"
scnfiles=()
for k in "${sorted[@]}"; do scnfiles+=("$DIR/scn-$k.txt"); done
compare "$DIR/default.txt" "$DIR/allrows.txt" "${scnfiles[@]}"
rc=$?
if [ "$(ident)" != "$id0" ]; then
    echo "HELDOUT FAIL: the tree, a build or a part changed during the run"
    rc=1
fi
[ "$failed" -eq 0 ] || rc=1
exit "$rc"
