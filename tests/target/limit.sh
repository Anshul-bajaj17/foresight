# A time limit for the test script that reads this file (copied from Trimaran's tests/target/limit.sh,
# bcfe765, MIT, and renamed). A test that waits for something a defect has made impossible would wait for
# ever; with the limit, a stall is a failed check: when the time is up this project's programs are killed,
# a FAIL line and the script's verdict are printed, and the script ends with a status that is not 0.
#
# FS_TEST_LIMIT is the limit in seconds (default 600). A script that needs more sets it before it reads this
# file. The limit is a guard, not a measurement: nothing is timed.
TEST_NAME=$(basename "$0" .sh)
TEST_ID=$(echo "$TEST_NAME" | sed -n 's/^s0*\([0-9][0-9]*\)_.*/S\1/p')
[ -n "$TEST_ID" ] || TEST_ID=$(echo "$TEST_NAME" | sed 's/_.*//' | tr a-z A-Z)
TEST_LIMIT=${FS_TEST_LIMIT:-600}
(
    tl_i=0
    while [ "$tl_i" -lt "$TEST_LIMIT" ]; do
        sleep 1 >/dev/null 2>&1
        kill -0 $$ 2>/dev/null || exit 0 # the script is gone without saying so
        tl_i=$((tl_i + 1))
    done
    echo "  FAIL: time limit: $TEST_NAME had not finished after $TEST_LIMIT s and is stopped here. A test must fail, not wait for ever"
    echo "$TEST_ID FAIL"
    slay -f -Q -s SIGKILL fs_slm >/dev/null 2>&1
    slay -f -Q -s SIGKILL fs_sim fs_loop fs_ai fs_fault fs_rec ho_test probe_abilities sec_try >/dev/null 2>&1
    kill -KILL $$ 2>/dev/null
) &
TEST_WATCHDOG=$!
trap 'kill "$TEST_WATCHDOG" 2>/dev/null' EXIT
