#!/bin/bash
# The guard of scripts/record_scenes_qnx.sh (decision 37; viewer/DESIGN.md 3.2, 3.9): it records on QNX only when E3
# and E4 on this tree and build (build/step-target.id beside build/step-target-cmp.txt, scripts/run_step.sh) gave
# 1,204 of 1,204 runs with the reference's outcome and the host build's bits. As tests/host/test_e2_guard.sh does for
# E2, it runs "record_scenes_qnx.sh --check" on records under build/step-guard/ (FS_STEP_CMP), each altered in one way,
# and requires each altered one to be refused (exit 1) and the unaltered one accepted (exit 0), with the e3 it would
# write copied from the .id. There is no E3 run on the host, so the unaltered record is made here, as run_step.sh
# writes one, from this tree's identity (scripts/step_identity.sh) and comparison lines made from E2's
# (build/equiv-host.txt): it stands for a run that passed, only for these checks, and is removed at the end. And the
# recording's time limit on the target (tests/target/limit.sh) must stop every program tests/target/lib.sh's
# kill_leftovers stops, fs_rec among them. Records nothing and touches no VM.
#
#   tests/host/test_step_guard.sh
#
# Exit 0 when every case passes, 1 on any failure, 2 when it cannot run (no current E2 run, make equiv-host; or the
# QNX programs not built, make all).
set -u
cd "$(dirname "$0")/../.." || exit 2
EQ=build/equiv-host.txt
[ -f "$EQ" ] && [ -f build/equiv-host.id ] || { echo "test_step_guard: no E2 run: make equiv-host" >&2; exit 2; }
id_now=$(scripts/step_identity.sh) || { echo "test_step_guard: no identity of the QNX build: make all" >&2; exit 2; }
w=build/step-guard
rm -rf "$w"
mkdir -p "$w"
# comparison lines as run_step.sh's (fs_equiv --outcomes: "run cls seed vehicle same ..."), from E2's
grep '^run ' "$EQ" > "$w/base-cmp.txt"
{
    echo "# E3 and E4 (made by tests/host/test_step_guard.sh for its checks only: not a run)"
    echo "$id_now"
    echo "vehicles=normal,brake-lane,brake-ttc-hand,foresight"
    echo "scenarios=301"
    echo "expected=1204"
    echo "runs=1204"
    echo "same=1204"
    echo "bits=1204"
    echo "restarts=200 of 200"
    echo "lines_sha256=$(sha256sum < "$w/base-cmp.txt" | cut -c1-64)"
    echo "baseline_sha256=$(sha256sum < "$EQ" | cut -c1-64)"
    echo "status=pass"
} > "$w/base.id"
pass=0
fail=0
# case <name> <expected exit> <sed on the .id or ""> [<sed on the lines>] [rm]
case_() {
    local name=$1 want=$2 sid=$3 seq=${4:-} rmid=${5:-}
    local d="$w/$name"
    mkdir -p "$d"
    cp "$w/base-cmp.txt" "$d/s-cmp.txt"
    cp "$w/base.id" "$d/s.id"
    [ -n "$seq" ] && sed -i "$seq" "$d/s-cmp.txt"
    [ -n "$sid" ] && sed -i "$sid" "$d/s.id"
    [ -n "$rmid" ] && rm -f "$d/s.id"
    out=$(FS_STEP_CMP="$d/s-cmp.txt" scripts/record_scenes_qnx.sh --check 2>&1 </dev/null)
    got=$?
    if [ "$got" -eq "$want" ]; then
        pass=$((pass + 1)); echo "  ok:   $name: exit $got"
    else
        fail=$((fail + 1)); echo "  FAIL: $name: exit $got, expected $want: $(echo "$out" | head -3 | tr '\n' ' ')"
    fi
    LAST=$out
}
case_ control 0 ""
if [ "$got" -ne 0 ]; then
    echo "test_step_guard: the unaltered record is refused: $LAST" >&2
    echo "(run make all and make equiv-host on this tree first)" >&2
    rm -rf "$w"
    exit 2
fi
# the e3 it would write is the .id's own record, and the build and e2 record_scenes.sh --check-e2's
json=$(echo "$LAST" | tail -1)
if python3 -B -I -c '
import json, sys
o = json.loads(sys.argv[1]); idf = dict(l.split("=", 1) for l in open(sys.argv[2]).read().splitlines() if "=" in l)
e = o["e3"]
ok = (e["scenarios"] == int(idf["scenarios"]) and e["expected"] == int(idf["expected"]) and
      e["runs"] == int(idf["runs"]) and e["same"] == int(idf["same"]) and e["bits"] == int(idf["bits"]) and
      e["status"] == idf["status"] and e["vehicles"] == idf["vehicles"].split(",") and
      e["lines_sha256"] == idf["lines_sha256"] and e["baseline_sha256"] == idf["baseline_sha256"] and
      e["target_sha256"] == idf["target_sha256"] == o["target_sha256"] and e["id"] == o["build"] and
      o["build"]["commit"] == idf["commit"] and o["build"]["changes_sha256"] == idf["changes_sha256"] and
      e["baseline_sha256"] == o["e2"]["lines_sha256"])
sys.exit(0 if ok else 1)' "$json" "$w/base.id"; then
    pass=$((pass + 1)); echo "  ok:   control: the e3 it would write is the .id's fields; build and e2 are E2's"
else
    fail=$((fail + 1)); echo "  FAIL: control: the e3 it would write is not the .id's fields: $json"
fi
case_ same-1203 1 's/^same=.*/same=1203/'
case_ bits-1203 1 's/^bits=.*/bits=1203/'
case_ runs-1203 1 's/^runs=.*/runs=1203/'
case_ expected-1203 1 's/^expected=.*/expected=1203/'
case_ scenarios-300 1 's/^scenarios=.*/scenarios=300/'
case_ status-FAIL 1 's/^status=.*/status=FAIL/'
case_ three-vehicles 1 's/^vehicles=.*/vehicles=normal,brake-lane,foresight/'
case_ other-target 1 's/^target_sha256=./target_sha256=x/'
case_ other-fs_equiv 1 's/^fs_equiv_sha256=./fs_equiv_sha256=x/'
case_ other-changes 1 's/^changes_sha256=./changes_sha256=x/'
case_ other-commit 1 's/^commit=./commit=x/'
case_ other-scenarios-file 1 's/^scenarios_sha256=./scenarios_sha256=x/'
case_ identity-none 1 '/^commit=/,/^target_sha256=/c identity=none'
case_ lines-changed 1 "" '0,/ same /s/ same / differ /'
case_ lines-sha-changed 1 's/^lines_sha256=./lines_sha256=x/'
case_ baseline-sha-changed 1 's/^baseline_sha256=./baseline_sha256=x/'
case_ no-id 1 "" "" rm
# the recording's time limit on the target (tests/target/limit.sh, which rec_scenes.sh reads through lib.sh) stops every
# program that lib.sh's kill_leftovers stops, fs_rec among them, so that a recording stopped by it leaves none running
slay_list() { sed -n 's/.*slay -f -Q -s SIGKILL \(fs_sim .*\) >\/dev\/null.*/\1/p' | tr ' ' '\n' | sort -u; }
kl=$(sed -n '/^kill_leftovers()/,/^}/p' tests/target/lib.sh | slay_list)
tl=$(slay_list < tests/target/limit.sh)
missing=$(comm -23 <(echo "$kl") <(echo "$tl") | tr '\n' ' ')
if grep -qx fs_rec <<< "$kl" && [ -n "$tl" ] && [ -z "$missing" ]; then
    pass=$((pass + 1)); echo "  ok:   limit.sh's time limit stops every program kill_leftovers stops, fs_rec among them"
else
    fail=$((fail + 1))
    echo "  FAIL: limit.sh's time limit does not stop every program kill_leftovers stops (fs_rec among them): missing ${missing:-?}"
fi
rm -rf "$w"
echo "test_step_guard: $pass passed, $fail failed"
[ "$fail" -eq 0 ] && { echo PASS; exit 0; }
echo FAIL
exit 1
