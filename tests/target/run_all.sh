#!/bin/sh
# Runs the on-target tests (PLAN.md 9.2) and prints a summary. From the build host: scripts/run_target_tests.sh
#
# usage: run_all.sh [test ...]     default: s05_handover s06_death s08_security s09_ids (S5, S6, S8, S9)
# S4 (s04_realtime), real-time mode, is experimental and not in the default list (decisions 41, 47 and 56): name it
# to run it (make target-test-realtime).
# s08_security (S8) and s09_ids (S9), PLAN.md 5.3: each starts a batch of its own and looks at it while it runs.
# S8's priority check rests on the image's configuration (decision 32): scripts/image.sh gives our image procnto's
# option -P 21, one above FS_PRIO_UNPRIV_MAX (20), and the AI keeps no PRIORITY.
# Exit status: 0 if every test passed.
cd "$(dirname "$0")" || exit 2

TESTS=${*:-"s05_handover s06_death s08_security s09_ids"}

echo "== system =="
uname -a
PASSED=
FAILED=
# A test passes only if it ends with status 0 and its last line is its PASS verdict (lib.sh's finish): a test
# that ends with status 0 without that line is a FAIL.
for T in $TESTS; do
    sh "./$T.sh" > "$T.log" 2>&1
    rc=$?
    cat "$T.log"
    last=$(tail -n 1 "$T.log")
    case "$rc:$last" in
    0:*" PASS") PASSED="$PASSED $T" ;;
    0:*)
        echo "  FAIL: $T ended with status 0 without its PASS line (last line: $last)"
        FAILED="$FAILED $T"
        ;;
    *) FAILED="$FAILED $T" ;;
    esac
done

echo "== summary =="
for T in $PASSED; do
    echo "  PASS  $T"
done
for T in $FAILED; do
    echo "  FAIL  $T"
done
if [ -z "$FAILED" ]; then
    echo "ALL PASS"
    exit 0
fi
echo "SOME FAILED"
exit 1
