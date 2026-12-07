#!/bin/bash
# Records the five scenes of the demo (PLAN.md 7.2; viewer/DESIGN.md 3.8) from the C build on the host:
# build/host/fs_scene runs each scene's scenario with all four vehicles and writes its stream.
#
#   scripts/record_scenes.sh
#
# Writes
#   reports/scenes/host-<YYYYMMDD>-<commit>[-wip].jsonl.gz   the five scenes in one stream (gzip -n), for the
#                                                             viewer (viewer/serve.py, viewer/newest.py)
#   reports/scenes/host-<YYYYMMDD>-<commit>[-wip].txt        its transcript
#   reports/scenes/scene<N>-<seed>[-wip].jsonl.gz            each scene alone, from the same recording
# and build/scenes/last-stream.txt, the path of the stream (for make scenes).
# A recording is -wip when the tree has changes not committed, or FS_REPORT_TAG ends in wip; its files are all
# -wip, which .gitignore keeps out of the repository.
#
# Before recording, build/host/fs_equiv runs the five scenarios (E2's code, the same build) and fs_scene
# compares each run's digest with it: a run whose digest differs, or whose outcome is not the
# reference's, fails the recording (exit 1) and nothing is written under reports/.
# It also refuses (exit 1) unless E2 has run on this tree and build (viewer/DESIGN.md 3.2): build/equiv-host.id,
# which scripts/equiv_host.sh writes, must hold the identity scripts/e2_identity.sh gives now (the commit, whether
# the tree has changes and their sha256, the sha256 of build/host/fs_equiv and of the scenario and reference
# files), say 1,204 of the 1,204 runs the same, and describe build/equiv-host.txt (its sha256). Each scene line
# then carries that identity ("build") and E2's ("e2"), and the transcript says it, so that p.c5's "the same
# outcome in each of 301 scenarios" is tied to the build recorded. e2's result
# fields are E2's own, copied from build/equiv-host.id, never written here.
# It also refuses (exit 1) unless build/host/fs_scene and build/host/fs_equiv are up to date with the tree
# (make -q): the identity names fs_equiv's sha256 and the tree, and only make ties the two binaries to that tree.
#
#   scripts/record_scenes.sh --check-e2
#
# makes only those checks (exit 0 when they pass, 1 when it would refuse) and records nothing.
# Prints no timing of any kind.
set -u
cd "$(dirname "$0")/.." || exit 2
check_only=0
[ "${1:-}" = "--check-e2" ] && check_only=1
for b in build/host/fs_scene build/host/fs_equiv; do
    [ -x "$b" ] || { echo "build it first: make $b" >&2; exit 2; }
done
if ! make -q build/host/fs_scene build/host/fs_equiv >/dev/null 2>&1; then
    echo "build/host/fs_scene or build/host/fs_equiv is not up to date with the tree: run make" \
         "build/host/fs_scene build/host/fs_equiv, then scripts/equiv_host.sh (make equiv-host)" >&2
    exit 1
fi
SCEN=tests/data/scenarios-equiv.txt
REF=tests/data/reference-equiv.txt
# E2's lines and its .id (scripts/equiv_host.sh writes the .id beside the lines). With --check-e2 only,
# FS_E2_OUT names other lines (and so another .id): tests/host/test_e2_guard.sh runs the checks on altered copies
EQ=build/equiv-host.txt
[ $check_only -eq 1 ] && EQ=${FS_E2_OUT:-$EQ}
EQID="${EQ%.txt}.id"
ID_KEYS='^(commit|changes|changes_sha256|fs_equiv_sha256|scenarios_sha256|reference_sha256)='

# E2 on this tree and build, 1,204 of 1,204 (viewer/DESIGN.md 3.2)
id_now=$(scripts/e2_identity.sh) || exit 2
[ -f "$EQID" ] && [ -f "$EQ" ] ||
    { echo "no E2 result ($EQID, $EQ): run scripts/equiv_host.sh on this build first (make equiv-host)" >&2; exit 1; }
id_e2=$(grep -E "$ID_KEYS" "$EQID")
if [ "$id_e2" != "$id_now" ]; then
    echo "$EQID is not this tree's and build's E2 run (run scripts/equiv_host.sh again); it differs in:" >&2
    diff <(echo "$id_e2") <(echo "$id_now") | sed 's/^/  /' >&2
    exit 1
fi
e2f() { local v; v=$(grep -c "^$1=" "$EQID"); [ "$v" -eq 1 ] && sed -n "s/^$1=//p" "$EQID"; }
n_scn=$(grep -c '^scenario ' "$SCEN")
if ! { [ "$(e2f status)" = pass ] && [ "$(e2f vehicles)" = normal,brake-lane,brake-ttc-hand,foresight ] &&
       [ "$n_scn" -eq 301 ] && [ "$(e2f scenarios)" = 301 ] && [ "$(e2f expected)" = 1204 ] &&
       [ "$(e2f runs)" = 1204 ] && [ "$(e2f same)" = 1204 ] &&
       [ "$(e2f lines_sha256)" = "$(sha256sum < "$EQ" | cut -c1-64)" ] &&
       [ "$(grep -c '^run ' "$EQ")" -eq 1204 ] && [ "$(awk '$1 == "run" && $5 == "same"' "$EQ" | wc -l)" -eq 1204 ] &&
       [ "$(awk '$1 == "run" { print $2, $3, $4 }' "$EQ" | sort -u | wc -l)" -eq 1204 ]; }; then
    echo "E2 on this build did not give the same outcome in all 1,204 runs of the 301 scenarios, or $EQ is not" \
         "the lines $EQID describes:" >&2
    grep -v '^#' "$EQID" | sed 's/^/  /' >&2
    exit 1
fi
# the identity, as the scene line's build and e2.id (JSON)
id_json() {
    local chg=false
    [ "$(sed -n 's/^changes=//p' <<< "$1")" = yes ] && chg=true
    printf '{"commit":"%s","changes":%s,"changes_sha256":"%s","fs_equiv_sha256":"%s","scenarios_sha256":"%s",' \
        "$(sed -n 's/^commit=//p' <<< "$1")" "$chg" "$(sed -n 's/^changes_sha256=//p' <<< "$1")" \
        "$(sed -n 's/^fs_equiv_sha256=//p' <<< "$1")" "$(sed -n 's/^scenarios_sha256=//p' <<< "$1")"
    printf '"reference_sha256":"%s"}' "$(sed -n 's/^reference_sha256=//p' <<< "$1")"
}
# e2's result: E2's own fields from $EQID (the guard above has checked them), never literals
for k in scenarios expected runs same; do
    [[ "$(e2f $k)" =~ ^[0-9]+$ ]] || { echo "$EQID: $k is not a number" >&2; exit 1; }
done
[[ "$(e2f status)" =~ ^[a-zA-Z]+$ && "$(e2f lines_sha256)" =~ ^[0-9a-f]{64}$ &&
   "$(e2f vehicles)" =~ ^[a-z-]+(,[a-z-]+)*$ ]] ||
    { echo "$EQID: status, lines_sha256 or vehicles malformed" >&2; exit 1; }
veh_json=$(sed 's/^/"/; s/,/","/g; s/$/"/' <<< "$(e2f vehicles)")
add_json=$(printf '"build":%s,"e2":{"scenarios":%s,"vehicles":[%s],"expected":%s,"runs":%s,"same":%s,' \
               "$(id_json "$id_now")" "$(e2f scenarios)" "$veh_json" "$(e2f expected)" "$(e2f runs)" "$(e2f same)"
           printf '"status":"%s","lines_sha256":"%s","id":%s}' "$(e2f status)" "$(e2f lines_sha256)" \
               "$(id_json "$id_e2")")
if [ $check_only -eq 1 ]; then
    echo "record_scenes --check-e2: E2 on this tree and build, $(e2f same) of $(e2f runs) runs the same; each scene line would get:"
    echo "{$add_json}"
    exit 0
fi
# the five scenes: scene, class, seed (PLAN.md 7.2; src/sim/scene_text.h)
SCENES="1:child:3000161 2:benign:3060003 3:object:3010008 4:kill:3050013 5:child:3000005"

day=$(date -u +%Y%m%d)
commit=$(git rev-parse --short HEAD 2>/dev/null) || { echo "not a git checkout" >&2; exit 2; }
wip=""
if [ -n "$(git status --porcelain 2>/dev/null)" ] || [[ "${FS_REPORT_TAG:-}" == *wip ]]; then wip="-wip"; fi
stem="host-$day-$commit$wip"
work=build/scenes
mkdir -p "$work" reports/scenes

# the five scenarios, and fs_equiv's lines for them
: > "$work/five.txt"
for s in $SCENES; do
    IFS=: read -r n cls seed <<< "$s"
    awk -v h="scenario $cls $seed" '$0 == h { p = 1 } p { print } p && $1 == "end" { exit }' "$SCEN" >> "$work/five.txt"
done
[ "$(grep -c '^scenario ' "$work/five.txt")" -eq 5 ] || { echo "the five scenarios are not all in $SCEN" >&2; exit 1; }
pids=()
for v in normal brake-lane brake-ttc-hand foresight; do
    build/host/fs_equiv "$work/five.txt" "$REF" --vehicles "$v" > "$work/equiv-$v.txt" &
    pids+=($!)
done
st=0
for p in "${pids[@]}"; do wait "$p" || st=1; done
cat "$work"/equiv-{normal,brake-lane,brake-ttc-hand,foresight}.txt > "$work/equiv-five.txt"
if [ $st -ne 0 ] || [ "$(grep -c ' same ' "$work/equiv-five.txt")" -ne 20 ]; then
    echo "fs_equiv: the five scenarios do not all give the reference's outcome:" >&2
    grep -v ' same ' "$work/equiv-five.txt" >&2
    exit 1
fi

# the scenes, in parallel, each into its own file
pids=()
for s in $SCENES; do
    IFS=: read -r n cls seed <<< "$s"
    build/host/fs_scene "$SCEN" "$REF" "$n" --equiv "$work/equiv-five.txt" \
        > "$work/scene$n-$seed.jsonl" 2> "$work/scene$n-$seed.txt" &
    pids+=($!)
done
st=0
i=0
for s in $SCENES; do
    IFS=: read -r n cls seed <<< "$s"
    if ! wait "${pids[$i]}"; then
        echo "fs_scene $n ($cls $seed) failed:" >&2
        cat "$work/scene$n-$seed.txt" >&2
        st=1
    fi
    i=$((i + 1))
done
[ $st -eq 0 ] || exit 1

# each scene line (the first line of each scene's file) gets the identity: build and e2
for s in $SCENES; do
    IFS=: read -r n cls seed <<< "$s"
    f="$work/scene$n-$seed.jsonl"
    [ "$(grep -c '^{"t":"scene",' "$f")" -eq 1 ] &&
        awk -v add="$add_json" 'NR == 1 { if ($0 !~ /^\{"t":"scene",/ || $0 !~ /\}$/) exit 3
                                          $0 = substr($0, 1, length($0) - 1) "," add "}" }
                                { print }' "$f" > "$f.tmp" && mv "$f.tmp" "$f" ||
        { echo "fs_scene $n: its scene line is not the first line, or not one" >&2; exit 1; }
done
# nothing changed while recording
[ "$(scripts/e2_identity.sh)" = "$id_now" ] && make -q build/host/fs_scene build/host/fs_equiv >/dev/null 2>&1 ||
    { echo "the tree, build/host/fs_scene or build/host/fs_equiv changed while recording" >&2; exit 1; }

{
    echo "Foresight: the five scenes, $stem"
    echo "recorded from the C build on the host (build/host/fs_scene), commit $commit${wip:+, with changes not committed}"
    echo "simulated time only: this recording takes no timing of any kind"
    echo "E2 on this build, 1,204 of 1,204 runs the same ($EQID; in each scene line as build and e2):"
    grep -v '^#' "$EQID" | sed 's/^/  /'
    echo "build/host/fs_scene (up to date with the tree, make -q): sha256 $(sha256sum < build/host/fs_scene | cut -c1-64)"
    echo
    for s in $SCENES; do
        IFS=: read -r n cls seed <<< "$s"
        cat "$work/scene$n-$seed.txt"
        echo
    done
    echo "fs_equiv on the five scenarios (the digests fs_scene compared):"
    sed 's/^/  /' "$work/equiv-five.txt"
} > "$work/$stem.txt"

: > "$work/$stem.jsonl"
for s in $SCENES; do
    IFS=: read -r n cls seed <<< "$s"
    cat "$work/scene$n-$seed.jsonl" >> "$work/$stem.jsonl"
    gzip -n -c "$work/scene$n-$seed.jsonl" > "reports/scenes/scene$n-$seed$wip.jsonl.gz"
done
gzip -n -c "$work/$stem.jsonl" > "reports/scenes/$stem.jsonl.gz"
{
    cat "$work/$stem.txt"
    echo
    echo "stream: reports/scenes/$stem.jsonl.gz, $(wc -l < "$work/$stem.jsonl") lines, sha256 of the uncompressed stream $(sha256sum < "$work/$stem.jsonl" | cut -c1-64)"
} > "reports/scenes/$stem.txt"
echo "reports/scenes/$stem.jsonl.gz" > "$work/last-stream.txt"
echo "recorded: reports/scenes/$stem.jsonl.gz (transcript reports/scenes/$stem.txt)"
