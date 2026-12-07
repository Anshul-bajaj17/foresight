#!/bin/bash
# Records the five scenes of the demo on QNX (decision 37; viewer/DESIGN.md 3.8, 3.9), so that the viewer replays runs
# made on QNX, and checks each recording bit for bit against the host build's.
#
#   scripts/record_scenes_qnx.sh            record (the VM must be running; it takes the VM's lock)
#   scripts/record_scenes_qnx.sh --check    make only the checks below, which need no VM; record nothing (exit 0 when
#                                           it would go on; the last line is the fields each scene line would get).
#                                           With --check only, FS_STEP_CMP names other comparison lines than
#                                           build/step-target-cmp.txt, and so another .id (<name>-cmp.txt: <name>.id):
#                                           tests/host/test_step_guard.sh runs the checks on altered copies
#   scripts/record_scenes_qnx.sh --split STREAMS DIR
#                                           only step 4's split of fs_rec's streams (STREAMS, paths from the tree's
#                                           root) into DIR/qnx-scene<N>.jsonl, with its checks, which need no VM: exit
#                                           0 when it would go on, 1 when it refuses (tests/host/test_rec_stream.sh)
#
# It refuses (exit 1), before it touches the VM, unless
#  - the QNX programs (build/x86_64/fs_sim, fs_loop, fs_ai, fs_fault, fs_rec) and build/host/fs_scene and fs_equiv
#    are up to date with the tree (make -q);
#  - E2 passed on this tree and build (scripts/record_scenes.sh --check-e2: build/equiv-host.id, 1,204 of 1,204);
#  - E3 and E4 passed on this tree and build: build/step-target.id (scripts/run_step.sh on the whole set, make
#    equiv-step) holds the identity scripts/step_identity.sh gives now (the tree, build/host/fs_equiv, the scenario and
#    reference files, and the sha256 of the QNX programs), and says: 301 scenarios, the four vehicles, 1,204 runs
#    expected, 1,204 runs, 1,204 with the reference's outcome (E3), 1,204 bit for bit the host build's (E4), status
#    pass; and its lines_sha256 and baseline_sha256 are those of build/step-target-cmp.txt and build/equiv-host.txt.
# Then:
#  1. the host build's stream of each scene: build/host/fs_scene on this tree, with fs_equiv's digests (as
#     scripts/record_scenes.sh makes it), into build/scenes-qnx/host-scene<N>.jsonl;
#  2. on the VM (scripts/deploy.sh, then tests/target/rec_scenes.sh): fs_sim -K -T in step mode on the five scenes'
#     scenarios, fs_rec, then the AIs, the loops and fs_fault under fs_slm; fetched: fs_sim's lines (which must end
#     with this recording's nonce and both programs' status 0), fs_rec's streams and its transcript;
#  3. fs_sim's lines: each of the 20 runs with the reference's outcome (E3's comparison, build/host/fs_equiv
#     --outcomes) and the host build's digest (build/equiv-host.txt: E4's);
#  4. fs_rec's streams, split by scene: each scene once, and each the host build's byte for byte apart from the four
#     texts that say where it was recorded (tools/same_but_source.py); fs_rec's transcript says each was recorded;
#  5. each scene line gets the identity, as scripts/record_scenes.sh adds build and e2 (DESIGN.md 3.2): build and e2
#     (scripts/record_scenes.sh --check-e2's), e3 (copied from build/step-target.id) and target_sha256 (the QNX
#     programs recorded with); the five scenes go, in order, to reports/scenes/qnx-<YYYYMMDD>-<commit>[-wip].jsonl.gz,
#     with the transcript reports/scenes/qnx-<YYYYMMDD>-<commit>[-wip].txt; build/scenes-qnx/last-stream.txt names
#     the stream (make scenes-qnx then runs the stream test on it).
# Nothing of it is a measurement: it prints no timing of any kind.
set -u
ROOT=$(cd "$(dirname "$0")/.." && pwd)
cd "$ROOT" || exit 2
check_only=0
[ "${1:-}" = "--check" ] && check_only=1
SCEN=tests/data/scenarios-equiv.txt
REF=tests/data/reference-equiv.txt
CMPF=build/step-target-cmp.txt
[ $check_only -eq 1 ] && CMPF=${FS_STEP_CMP:-$CMPF}
STEPID="${CMPF%-cmp.txt}.id"
BASE=build/equiv-host.txt
W=build/scenes-qnx
QPROGS="build/x86_64/fs_sim build/x86_64/fs_loop build/x86_64/fs_ai build/x86_64/fs_fault build/x86_64/fs_rec"
# the five scenes: scene, class, seed (PLAN.md 7.2; src/sim/scene_text.h), as scripts/record_scenes.sh has them
SCENES="1:child:3000161 2:benign:3060003 3:object:3010008 4:kill:3050013 5:child:3000005"

# split_streams STREAMS DIR: fs_rec's streams (one scene after another) split by scene into DIR/qnx-scene<N>.jsonl;
# refused (1) unless they hold five scene lines, each of the five scenes once, and no line before the first scene
# line or under a scene line with no number (those go to DIR/qnx-scenex.jsonl)
split_streams() {
    local in=$1 dir=$2 s n cls seed
    rm -f "$dir"/qnx-scene*.jsonl
    awk -v dir="$dir" 'BEGIN { n = "x" }
                       /^\{"t":"scene",/ { if (match($0, /"scene":[0-9]+,/)) n = substr($0, RSTART + 8, RLENGTH - 9); else n = "x" }
                       { print > (dir "/qnx-scene" n ".jsonl") }' "$in" || { echo "fs_rec's streams: $in cannot be split" >&2; return 1; }
    [ "$(grep -c '^{"t":"scene",' "$in")" -eq 5 ] ||
        { echo "fs_rec's streams do not hold five scene lines" >&2; return 1; }
    [ ! -e "$dir/qnx-scenex.jsonl" ] ||
        { echo "fs_rec's streams have lines before a scene line, or a scene line with no number" >&2; return 1; }
    for s in $SCENES; do
        IFS=: read -r n cls seed <<< "$s"
        [ "$(grep -c '^{"t":"scene",' "$dir/qnx-scene$n.jsonl" 2>/dev/null)" = 1 ] ||
            { echo "fs_rec's streams do not hold scene $n once" >&2; return 1; }
    done
}
if [ "${1:-}" = "--split" ]; then
    [ $# -eq 3 ] || { echo "usage: scripts/record_scenes_qnx.sh --split STREAMS DIR" >&2; exit 2; }
    mkdir -p "$3" || exit 2
    split_streams "$2" "$3"
    exit $?
fi

for b in $QPROGS build/host/fs_scene build/host/fs_equiv; do
    [ -x "$b" ] || { echo "build it first: make all build/host/fs_scene build/host/fs_equiv ($b)" >&2; exit 2; }
done
# shellcheck disable=SC2086
if ! make -q $QPROGS build/host/fs_scene build/host/fs_equiv >/dev/null 2>&1; then
    echo "the QNX programs, build/host/fs_scene or build/host/fs_equiv are not up to date with the tree: run make all" \
         "build/host/fs_scene build/host/fs_equiv, then make equiv-host and make equiv-step" >&2
    exit 1
fi
# E2 on this tree and build (the host build the recordings are compared with, and E4's baseline)
add_e2=$(scripts/record_scenes.sh --check-e2 2>&1) || {
    echo "E2 has not passed on this tree and build (scripts/record_scenes.sh --check-e2):" >&2
    echo "$add_e2" | sed 's/^/  /' >&2
    exit 1
}
add_e2=$(tail -n 1 <<< "$add_e2")
[[ "$add_e2" =~ ^\{\"build\":\{.*\},\"e2\":\{.*\}\}$ ]] ||
    { echo "scripts/record_scenes.sh --check-e2 did not end with the build and e2 fields: $add_e2" >&2; exit 1; }

# E3 and E4 on this tree and build, 1,204 of 1,204
id_now=$(scripts/step_identity.sh) || exit 2
ID_KEYS='^(commit|changes|changes_sha256|fs_equiv_sha256|scenarios_sha256|reference_sha256|target_sha256)='
[ -f "$STEPID" ] && [ -f "$CMPF" ] && [ -f "$BASE" ] ||
    { echo "no E3 and E4 result ($STEPID, $CMPF): run make equiv-step (scripts/run_step.sh) on this build first" >&2
      exit 1; }
id_e3=$(grep -E "$ID_KEYS" "$STEPID")
if [ "$id_e3" != "$id_now" ]; then
    echo "$STEPID is not this tree's and build's E3 and E4 run (run make equiv-step again); it differs in:" >&2
    diff <(echo "$id_e3") <(echo "$id_now") | sed 's/^/  /' >&2
    exit 1
fi
e3f() { local v; v=$(grep -c "^$1=" "$STEPID"); [ "$v" -eq 1 ] && sed -n "s/^$1=//p" "$STEPID"; }
if ! { [ "$(e3f status)" = pass ] && [ "$(e3f vehicles)" = normal,brake-lane,brake-ttc-hand,foresight ] &&
       [ "$(grep -c '^scenario ' "$SCEN")" -eq 301 ] && [ "$(e3f scenarios)" = 301 ] && [ "$(e3f expected)" = 1204 ] &&
       [ "$(e3f runs)" = 1204 ] && [ "$(e3f same)" = 1204 ] && [ "$(e3f bits)" = 1204 ] &&
       [ "$(e3f lines_sha256)" = "$(sha256sum < "$CMPF" | cut -c1-64)" ] &&
       [ "$(e3f baseline_sha256)" = "$(sha256sum < "$BASE" | cut -c1-64)" ] &&
       [ "$(grep -c '^run ' "$CMPF")" -eq 1204 ] && [ "$(awk '$1 == "run" && $5 == "same"' "$CMPF" | wc -l)" -eq 1204 ]; }
then
    echo "E3 and E4 on this build did not give 1,204 of 1,204 runs with the reference's outcome and the host build's" \
         "bits, or $CMPF and $BASE are not the files $STEPID describes:" >&2
    grep -v '^#' "$STEPID" | sed 's/^/  /' >&2
    exit 1
fi
for k in scenarios expected runs same bits; do
    [[ "$(e3f $k)" =~ ^[0-9]+$ ]] || { echo "$STEPID: $k is not a number" >&2; exit 1; }
done
[[ "$(e3f status)" =~ ^[a-zA-Z]+$ && "$(e3f lines_sha256)" =~ ^[0-9a-f]{64}$ && "$(e3f baseline_sha256)" =~ ^[0-9a-f]{64}$ &&
   "$(e3f target_sha256)" =~ ^[0-9a-f]{64}$ && "$(e3f vehicles)" =~ ^[a-z-]+(,[a-z-]+)*$ ]] ||
    { echo "$STEPID: status, a sha256 or vehicles malformed" >&2; exit 1; }
# e3, as the scene line carries it: E3's and E4's own fields from $STEPID (checked above), never literals
id_json() {
    local chg=false
    [ "$(sed -n 's/^changes=//p' <<< "$1")" = yes ] && chg=true
    printf '{"commit":"%s","changes":%s,"changes_sha256":"%s","fs_equiv_sha256":"%s","scenarios_sha256":"%s",' \
        "$(sed -n 's/^commit=//p' <<< "$1")" "$chg" "$(sed -n 's/^changes_sha256=//p' <<< "$1")" \
        "$(sed -n 's/^fs_equiv_sha256=//p' <<< "$1")" "$(sed -n 's/^scenarios_sha256=//p' <<< "$1")"
    printf '"reference_sha256":"%s"}' "$(sed -n 's/^reference_sha256=//p' <<< "$1")"
}
veh_json=$(sed 's/^/"/; s/,/","/g; s/$/"/' <<< "$(e3f vehicles)")
target_now=$(sed -n 's/^target_sha256=//p' <<< "$id_now")
add_e3=$(printf '"e3":{"scenarios":%s,"vehicles":[%s],"expected":%s,"runs":%s,"same":%s,"bits":%s,"status":"%s",' \
             "$(e3f scenarios)" "$veh_json" "$(e3f expected)" "$(e3f runs)" "$(e3f same)" "$(e3f bits)" "$(e3f status)"
         printf '"lines_sha256":"%s","baseline_sha256":"%s","target_sha256":"%s","id":%s},"target_sha256":"%s"' \
             "$(e3f lines_sha256)" "$(e3f baseline_sha256)" "$(e3f target_sha256)" "$(id_json "$id_e3")" "$target_now")
add_json="${add_e2:1:${#add_e2}-2},$add_e3"
if [ $check_only -eq 1 ]; then
    echo "record_scenes_qnx --check: E2, E3 and E4 on this tree and build; each scene line would get:"
    echo "{$add_json}"
    exit 0
fi

# 1. the host build's stream of each scene, from this tree (fs_equiv's digests for the five, as record_scenes.sh)
mkdir -p "$W" reports/scenes
rm -f "$W"/host-scene*.jsonl "$W"/qnx-scene*.jsonl "$W"/rec-*
: > "$W/five.txt"
for s in $SCENES; do
    IFS=: read -r n cls seed <<< "$s"
    awk -v h="scenario $cls $seed" '$0 == h { p = 1 } p { print } p && $1 == "end" { exit }' "$SCEN" >> "$W/five.txt"
done
[ "$(grep -c '^scenario ' "$W/five.txt")" -eq 5 ] || { echo "the five scenarios are not all in $SCEN" >&2; exit 1; }
build/host/fs_equiv "$W/five.txt" "$REF" > "$W/equiv-five.txt" ||
    { echo "fs_equiv: the five scenarios do not all give the reference's outcome" >&2; exit 1; }
[ "$(grep -c ' same ' "$W/equiv-five.txt")" -eq 20 ] ||
    { echo "fs_equiv: the five scenarios do not all give the reference's outcome" >&2; exit 1; }
for s in $SCENES; do
    IFS=: read -r n cls seed <<< "$s"
    build/host/fs_scene "$SCEN" "$REF" "$n" --equiv "$W/equiv-five.txt" > "$W/host-scene$n.jsonl" 2> "$W/host-scene$n.txt" ||
        { echo "fs_scene $n ($cls $seed) failed:" >&2; cat "$W/host-scene$n.txt" >&2; exit 1; }
done
# 2. on the VM
# shellcheck source=env.sh
. "$ROOT/scripts/env.sh" || exit 1
fs_lock_vm "scripts/record_scenes_qnx.sh" || exit 1
ip=$(./scripts/deploy.sh) || { echo "deploy failed" >&2; exit 1; }
fs_scp "$ip" "$SCEN" "$REF" /tmp/fs/ < /dev/null || { echo "scp failed" >&2; exit 1; }
nonce=$(date -u +%Y%m%dT%H%M%SZ).$$.$RANDOM
args=""
for s in $SCENES; do
    IFS=: read -r n cls seed <<< "$s"
    args="$args $cls:$seed"
done
fs_ssh "$ip" "cd /tmp/fs && REC_NONCE=$nonce sh ./rec_scenes.sh$args" < /dev/null > "$W/rec-target.txt" 2>&1 ||
    echo "rec_scenes.sh on the target ended with an error (its output: $W/rec-target.txt)" >&2
fs_ssh "$ip" "cat /tmp/fs/rec-out.txt" < /dev/null > "$W/rec-out.txt" || { echo "fetch rec-out.txt failed" >&2; exit 1; }
fs_ssh "$ip" "cat /tmp/fs/rec-streams.jsonl" < /dev/null > "$W/rec-streams.jsonl" ||
    { echo "fetch rec-streams.jsonl failed" >&2; exit 1; }
fs_ssh "$ip" "cat /tmp/fs/rec-streams.txt" < /dev/null > "$W/rec-streams.txt" || { echo "fetch rec-streams.txt failed" >&2; exit 1; }
last=$(tail -n 1 "$W/rec-out.txt")
[ "$last" = "# rec_scenes.sh $nonce: fs_sim exit status 0, fs_rec exit status 0" ] ||
    { echo "the recording on the target did not end normally, or is not this one's (nonce $nonce): $last" >&2
      sed 's/^/  | /' "$W/rec-target.txt" "$W/rec-streams.txt" >&2; exit 1; }

# 3. fs_sim's lines: E3's comparison and E4's digests, for the 20 runs
build/host/fs_equiv "$SCEN" "$REF" --outcomes "$W/rec-out.txt" > "$W/rec-cmp.txt" || { echo "compare failed" >&2; exit 1; }
total=$(grep -c '^run ' "$W/rec-cmp.txt")
same=$(grep -c ' same ' "$W/rec-cmp.txt")
bits=$(awk 'FNR == NR { if ($1 == "run") { for (i = 6; i <= NF; i++) if ($i ~ /^digest=/) d[$2" "$3" "$4] = $i }; next }
            $1 == "run" { k = $2" "$3" "$4; g = ""; for (i = 6; i <= NF; i++) if ($i ~ /^digest=/) g = $i
                          if (g != "" && (k in d) && d[k] == g) s++ }
            END { print s + 0 }' "$BASE" "$W/rec-cmp.txt")
echo "the recording's runs on QNX: $same of $total with the reference's outcome, $bits of $total bit for bit the host build's"
[ "$total" -eq 20 ] && [ "$same" -eq 20 ] && [ "$bits" -eq 20 ] ||
    { echo "the recording's runs are not the 20 of the five scenes, each with the reference's outcome and the host build's bits" >&2
      grep -v ' same ' "$W/rec-cmp.txt" >&2; exit 1; }

# 4. fs_rec's streams, by scene, against the host build's
split_streams "$W/rec-streams.jsonl" "$W" || exit 1
[ "$(grep -c '^  recorded$' "$W/rec-streams.txt")" -eq 5 ] && ! grep -q 'FAILED' "$W/rec-streams.txt" ||
    { echo "fs_rec's transcript does not say that each of the five scenes was recorded:" >&2; cat "$W/rec-streams.txt" >&2; exit 1; }
for s in $SCENES; do
    IFS=: read -r n cls seed <<< "$s"
    python3 -B -I tools/same_but_source.py "$W/host-scene$n.jsonl" "$W/qnx-scene$n.jsonl" >> "$W/rec-same.txt" ||
        { echo "scene $n ($cls $seed) recorded on QNX is not the host build's stream:" >&2; tail -n 1 "$W/rec-same.txt" >&2
          exit 1; }
done

# 5. the identity in each scene line; the stream and its transcript
for s in $SCENES; do
    IFS=: read -r n cls seed <<< "$s"
    f="$W/qnx-scene$n.jsonl"
    awk -v add="$add_json" 'NR == 1 { if ($0 !~ /^\{"t":"scene",/ || $0 !~ /\}$/) exit 3
                                      $0 = substr($0, 1, length($0) - 1) "," add "}" }
                            { print }' "$f" > "$f.tmp" && mv "$f.tmp" "$f" ||
        { echo "scene $n: its scene line is not the first line" >&2; exit 1; }
done
# nothing changed while recording
[ "$(scripts/step_identity.sh)" = "$id_now" ] && make -q $QPROGS build/host/fs_scene build/host/fs_equiv >/dev/null 2>&1 ||
    { echo "the tree or the build changed while recording" >&2; exit 1; }
day=$(date -u +%Y%m%d)
commit=$(git rev-parse --short HEAD 2>/dev/null) || { echo "not a git checkout" >&2; exit 2; }
wip=""
if [ -n "$(git status --porcelain 2>/dev/null)" ] || [[ "${FS_REPORT_TAG:-}" == *wip ]]; then wip="-wip"; fi
stem="qnx-$day-$commit$wip"
: > "$W/$stem.jsonl"
for s in $SCENES; do
    IFS=: read -r n cls seed <<< "$s"
    cat "$W/qnx-scene$n.jsonl" >> "$W/$stem.jsonl"
done
gzip -n -c "$W/$stem.jsonl" > "reports/scenes/$stem.jsonl.gz"
{
    echo "Foresight: the five scenes, $stem"
    echo "# Measured on QNX 8.0 under QEMU, on a Windows laptop under WSL 2. Not representative of hardware."
    echo "recorded on QNX 8.0 under QEMU in step mode (fs_sim -T, fs_rec), commit $commit${wip:+, with changes not committed}"
    echo "simulated time only: this recording takes no timing of any kind"
    echo "E3 and E4 on this build, 1,204 of 1,204 runs ($STEPID; in each scene line as e3):"
    grep -v '^#' "$STEPID" | sed 's/^/  /'
    echo "E2 on this build (build/equiv-host.id; in each scene line as build and e2), and the identity now:"
    sed 's/^/  /' <<< "$id_now"
    echo
    echo "fs_sim's lines on QNX (the 20 runs: $same with the reference's outcome, $bits bit for bit the host build's):"
    sed 's/^/  /' "$W/rec-out.txt"
    echo
    echo "fs_rec's transcript:"
    sed 's/^/  /' "$W/rec-streams.txt"
    echo
    echo "each scene against the host build's stream (build/host/fs_scene on this tree):"
    sed 's/^/  /' "$W/rec-same.txt"
    echo
    echo "stream: reports/scenes/$stem.jsonl.gz, $(wc -l < "$W/$stem.jsonl") lines, sha256 of the uncompressed stream $(sha256sum < "$W/$stem.jsonl" | cut -c1-64)"
} > "reports/scenes/$stem.txt"
echo "reports/scenes/$stem.jsonl.gz" > "$W/last-stream.txt"
echo "recorded: reports/scenes/$stem.jsonl.gz (transcript reports/scenes/$stem.txt)"
