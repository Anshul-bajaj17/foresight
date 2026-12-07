# Shared helpers for the on-target tests (PLAN.md 9.2), after Trimaran's tests/target/lib.sh (bcfe765,
# MIT). Sourced by the sNN_*.sh scripts, which run on the QNX target in the directory that holds the
# programs. Each script prints "<id> PASS" or "<id> FAIL" as its last line and exits 0 on PASS.
# Evidence is counts and pass/fail; nothing is timed. Every script has a time limit (limit.sh).

. ./limit.sh
# fs_slm, this project's own slm (fs_slm_start, fs_slm_stop)
[ -f ./fs_slm.sh ] && . ./fs_slm.sh

fail=0

ok()  { echo "  ok:   $*"; }
bad() { echo "  FAIL: $*"; fail=1; }

# check <description> <command...>: ok if the command succeeds
check() {
    check_desc=$1
    shift
    if "$@" >/dev/null 2>&1; then
        ok "$check_desc"
    else
        bad "$check_desc"
    fi
}

# running <pid>: true while /proc/<pid> exists (a plain test; no pipeline, no $(...))
running() {
    [ -e "/proc/$1" ]
}

# wait_until <tenths of a second> <command...>: true as soon as the command succeeds
wait_until() {
    wu_limit=$1
    shift
    wu_i=0
    while [ "$wu_i" -lt "$wu_limit" ]; do
        "$@" >/dev/null 2>&1 && return 0
        sleep 0.1
        wu_i=$((wu_i + 1))
    done
    return 1
}

# wait_pid <pid> <tenths of a second>: waits for a background child; kills it if it has not ended by then
# (a failure). Gives the child's exit status, or 124.
wait_pid() {
    wp_i=0
    while running "$1"; do
        if [ "$wp_i" -ge "$2" ]; then
            kill -KILL "$1" 2>/dev/null
            wait "$1" 2>/dev/null
            return 124
        fi
        sleep 0.1
        wp_i=$((wp_i + 1))
    done
    wait "$1"
}

# kill_leftovers: this project's programs of an earlier run (never anything of the system's): fs_slm first, as
# its configuration gives the AIs the repair setting restart, then the programs, then their shared objects. These are removed here, as root,
# whichever user's process made each (PLAN.md 2.2, 5.1).
kill_leftovers() {
    [ -f ./fs_slm.sh ] && fs_slm_stop
    slay -f -Q -s SIGKILL fs_sim fs_loop fs_ai fs_fault fs_rec ho_test probe_abilities sec_try >/dev/null 2>&1
    sleep 0.2
    rm -f /dev/shmem/fs-* 2>/dev/null
}

# The scenario file of step_run, step_run_slm and batch_start: scenarios-equiv.txt unless STEP_SCENARIOS names
# another (set it on a line of its own before the call)
STEP_SCENARIOS=${STEP_SCENARIOS:-scenarios-equiv.txt}

# step_run <out file> <vehicles, e.g. 0123> <cls:seed ...>: fs_sim, the AIs and the loops of those vehicles
# in step mode on scenarios of the scenario file (STEP_SCENARIOS); fs_sim's lines go to the out file. Status:
# fs_sim's.
step_run() {
    sr_out=$1
    sr_veh=$2
    shift 2
    kill_leftovers
    ./fs_sim -s "$STEP_SCENARIOS" -V "$sr_veh" "$@" > "$sr_out" 2> "$sr_out.err" &
    sr_sim=$!
    sleep 1
    for sr_v in 0 1 2 3; do
        case "$sr_veh" in *$sr_v*) ./fs_ai -v "$sr_v" 2>> "$sr_out.err" & ;; esac
    done
    sleep 0.5
    for sr_v in 0 1 2 3; do
        case "$sr_veh" in *$sr_v*) ./fs_loop -v "$sr_v" 2>> "$sr_out.err" & ;; esac
    done
    wait_pid "$sr_sim" "${STEP_LIMIT:-3000}"
    sr_rc=$?
    sleep 0.3
    kill_leftovers
    cat "$sr_out.err"
    return "$sr_rc"
}

# step_run_slm <out file> <vehicles, e.g. 0123> <cls:seed ...>: as step_run, for the kill scenarios (fs_sim -K):
# fs_sim first, which makes every object of the batch; once its name is there, fs_slm with the AIs and the loops of
# those vehicles and fs_fault (fs_slm.sh), whose configuration gives each AI the repair setting restart. fs_slm.log beside the out
# file gets what they print. Status: fs_sim's.
step_run_slm() {
    sr_out=$1
    sr_veh=$2
    shift 2
    kill_leftovers
    ./fs_sim -s "$STEP_SCENARIOS" -V "$sr_veh" -K "$@" > "$sr_out" 2> "$sr_out.err" &
    sr_sim=$!
    if ! wait_until 200 test -e /dev/name/local/fs-sim; then
        echo "fs_sim did not attach its name"
        kill_leftovers
        cat "$sr_out.err"
        return 1
    fi
    if ! fs_slm_start "$sr_veh" "$sr_out.slm.log"; then
        kill_leftovers
        cat "$sr_out.err"
        return 1
    fi
    wait_pid "$sr_sim" "${STEP_LIMIT:-3000}"
    sr_rc=$?
    kill_leftovers
    cat "$sr_out.err" "$sr_out.slm.log"
    return "$sr_rc"
}

# batch_start <out file> <vehicles, e.g. 0123> <cls:seed ...>: a batch that is left running, for the tests that look
# at its processes while it runs (S8, S9): fs_sim -K first, then fs_slm with the AIs and the loops of those
# vehicles and fs_fault, as step_run_slm, but it returns as soon as all of them are up instead of waiting for
# fs_sim. BATCH_SIM is fs_sim's pid. Status 0 once they are all up; otherwise the batch is stopped again (what its
# programs said is printed) and the status is 1. batch_stop stops it.
batch_start() {
    BATCH_OUT=$1
    bs_veh=$2
    shift 2
    kill_leftovers
    ./fs_sim -s "$STEP_SCENARIOS" -V "$bs_veh" -K "$@" > "$BATCH_OUT" 2> "$BATCH_OUT.err" &
    BATCH_SIM=$!
    if ! wait_until 200 test -e /dev/name/local/fs-sim; then
        echo "fs_sim did not attach its name"
        batch_stop
        return 1
    fi
    if ! fs_slm_start "$bs_veh" "$BATCH_OUT.slm.log"; then
        batch_stop
        return 1
    fi
    return 0
}

# batch_stop: stops the batch of batch_start (kill_leftovers) and prints what its programs said
batch_stop() {
    kill_leftovers
    wait "$BATCH_SIM" 2>/dev/null
    cat "$BATCH_OUT.err" "$BATCH_OUT.slm.log" 2>/dev/null
}

# pids_of <program>: the pids of the processes of that name (one a line; pidin -P, as fs_slm.sh's fs_slm_pids)
pids_of() {
    pidin -P "$1" -F '%a' 2>/dev/null | sed -n '2,$p' | tr -d ' '
}

# rt_run_slm <out file> <vehicles, e.g. 0123> <cls:seed ...>: as step_run_slm, in real-time mode (fs_sim -R -K,
# PLAN.md 2.3): fs_sim first, then fs_slm with the AIs, the loops and fs_fault; each process then runs on its own
# timer. RT_LOOP_OPTS, if set, is given to every loop (e.g. "-M /tmp/fs-m4": the M1 and M2 samples), RT_SIM_OPTS to
# fs_sim (e.g. "-M /tmp/fs-m4": its own samples). Status: fs_sim's.
rt_run_slm() {
    sr_out=$1
    sr_veh=$2
    shift 2
    kill_leftovers
    ./fs_sim -s "$STEP_SCENARIOS" -V "$sr_veh" -R -K ${RT_SIM_OPTS:-} "$@" > "$sr_out" 2> "$sr_out.err" &
    sr_sim=$!
    if ! wait_until 200 test -e /dev/name/local/fs-sim; then
        echo "fs_sim did not attach its name"
        kill_leftovers
        cat "$sr_out.err"
        return 1
    fi
    FS_LOOP_OPTS=${RT_LOOP_OPTS:-}
    if ! fs_slm_start "$sr_veh" "$sr_out.slm.log"; then
        FS_LOOP_OPTS=
        kill_leftovers
        cat "$sr_out.err"
        return 1
    fi
    FS_LOOP_OPTS=
    wait_pid "$sr_sim" "${STEP_LIMIT:-3000}"
    sr_rc=$?
    kill_leftovers
    cat "$sr_out.err" "$sr_out.slm.log"
    return "$sr_rc"
}

# finish: the verdict line and the exit status
finish() {
    if [ "$fail" -eq 0 ]; then
        echo "$TEST_ID PASS"
        exit 0
    fi
    echo "$TEST_ID FAIL"
    exit 1
}
