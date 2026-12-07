#!/bin/bash
# The guard of scripts/record_scenes.sh (viewer/DESIGN.md 3.2): it records only when E2 on this tree and build
# (build/equiv-host.id, build/equiv-host.txt) gave the same outcome in all 1,204 runs. Runs
# "record_scenes.sh --check-e2" on copies of those two files, each altered in one way, under build/e2-guard/
# (FS_E2_OUT), and requires each altered copy to be refused (exit 1) and the unaltered copy accepted (exit 0),
# with the e2 it would write copied from the .id. Records nothing.
#
#   tests/host/test_e2_guard.sh
#
# Exit 0 when every case passes, 1 on any failure, 2 when it cannot run (no current E2 run: make equiv-host).
set -u
cd "$(dirname "$0")/../.." || exit 2
ID=build/equiv-host.id
EQ=build/equiv-host.txt
[ -f "$ID" ] && [ -f "$EQ" ] || { echo "test_e2_guard: no E2 run ($ID, $EQ): make equiv-host" >&2; exit 2; }
w=build/e2-guard
rm -rf "$w"
mkdir -p "$w"
pass=0
fail=0
# case <name> <expected exit> <sed on the .id or ""> [<sed on the lines>] [rm]
case_() {
    local name=$1 want=$2 sid=$3 seq=${4:-} rmid=${5:-}
    local d="$w/$name"
    mkdir -p "$d"
    cp "$EQ" "$d/e.txt"
    cp "$ID" "$d/e.id"
    [ -n "$seq" ] && sed -i "$seq" "$d/e.txt"
    [ -n "$sid" ] && sed -i "$sid" "$d/e.id"
    [ -n "$rmid" ] && rm -f "$d/e.id"
    out=$(FS_E2_OUT="$d/e.txt" scripts/record_scenes.sh --check-e2 2>&1 </dev/null)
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
    echo "test_e2_guard: the unaltered E2 run is refused: $LAST" >&2
    echo "(run make equiv-host on this tree and build first)" >&2
    exit 2
fi
# the e2 it would write is E2's own record: each field of the .id
json=$(echo "$LAST" | tail -1)
if python3 -B -I -c '
import json, sys
o = json.loads(sys.argv[1]); idf = dict(l.split("=", 1) for l in open(sys.argv[2]).read().splitlines() if "=" in l)
e = o["e2"]
ok = (e["scenarios"] == int(idf["scenarios"]) and e["expected"] == int(idf["expected"]) and
      e["runs"] == int(idf["runs"]) and e["same"] == int(idf["same"]) and e["status"] == idf["status"] and
      e["vehicles"] == idf["vehicles"].split(",") and e["lines_sha256"] == idf["lines_sha256"] and
      e["id"] == o["build"] and o["build"]["fs_equiv_sha256"] == idf["fs_equiv_sha256"] and
      o["build"]["commit"] == idf["commit"] and o["build"]["changes_sha256"] == idf["changes_sha256"])
sys.exit(0 if ok else 1)' "$json" "$ID"; then
    pass=$((pass + 1)); echo "  ok:   control: the e2 it would write is the .id's fields"
else
    fail=$((fail + 1)); echo "  FAIL: control: the e2 it would write is not the .id's fields: $json"
fi
case_ same-1203 1 's/^same=.*/same=1203/'
case_ runs-1203 1 's/^runs=.*/runs=1203/'
case_ expected-1203 1 's/^expected=.*/expected=1203/'
case_ scenarios-300 1 's/^scenarios=.*/scenarios=300/'
case_ status-FAIL 1 's/^status=.*/status=FAIL/'
case_ three-vehicles 1 's/^vehicles=.*/vehicles=normal,brake-lane,foresight/'
case_ other-fs_equiv 1 's/^fs_equiv_sha256=./fs_equiv_sha256=x/'
case_ other-changes 1 's/^changes_sha256=./changes_sha256=x/'
case_ other-commit 1 's/^commit=./commit=x/'
case_ other-scenarios-file 1 's/^scenarios_sha256=./scenarios_sha256=x/'
case_ identity-none 1 '/^commit=/,/^reference_sha256=/c identity=none'
case_ lines-changed 1 "" '0,/ same /s/ same / differ /'
case_ lines-sha-changed 1 's/^lines_sha256=./lines_sha256=x/'
case_ no-id 1 "" "" rm
rm -rf "$w"
echo "test_e2_guard: $pass passed, $fail failed"
[ "$fail" -eq 0 ] && { echo PASS; exit 0; }
echo FAIL
exit 1
