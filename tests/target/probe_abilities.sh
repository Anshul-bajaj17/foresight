#!/bin/sh
# Runs probe_abilities (tests/target/probe_abilities.c) for each process of this project, with the abilities
# src/common/privilege.h gives it and with the variations the abilities' list must be decided on (PLAN.md 5.1),
# and the channel connections of PLAN.md 5.2 between two probes. Prints everything, with the ids, abilities and
# type of each probe from pidin's output while it pauses. It judges nothing. Its transcript describes how the target
# behaved and stays private (decision 14).
#
# Run as root on the target, in the directory of the programs, under the VM's lock (scripts/env.sh):
#   sh probe_abilities.sh             everything below
#   sh probe_abilities.sh channels    only the channel connections
cd "$(dirname "$0")" || exit 2
slay -f -Q -s SIGKILL probe_abilities >/dev/null 2>&1

# probe <title> <probe_abilities arguments...>: one probe, with pidin's view of it while it pauses at its end
probe() {
    echo "== $1"
    shift
    ./probe_abilities "$@" -p 3 >probe.out 2>&1 &
    pp=$!
    i=0
    while [ "$i" -lt 150 ] && ! grep -q -E '^probe: (info: pid [0-9]+ pausing|give up root)' probe.out; do
        sleep 0.1
        i=$((i + 1))
    done
    if grep -q '^probe: info: pid [0-9]* pausing' probe.out; then
        echo "-- pidin -p $pp users, abilities, type"
        pidin -p "$pp" users
        pidin -p "$pp" abilities
        pidin -p "$pp" -f _
    fi
    wait "$pp"
    cat probe.out
}

# connect <title> <server's who> <its name> <client's who>: a probe serves the name; another connects to it and
# sends one pulse
connect() {
    echo "== $1"
    ./probe_abilities -w "$2" -n "$3" -s 4 >serve.out 2>&1 &
    sp=$!
    i=0
    while [ "$i" -lt 50 ] && ! grep -q -E '^probe: (info: serving|name_attach|give up root)' serve.out; do
        sleep 0.1
        i=$((i + 1))
    done
    ./probe_abilities -w "$4" -c "$3" 2>&1 | grep -E '^probe: (as |name_open\("'"$3"'"|a pulse to|give up root)'
    wait "$sp"
    echo "-- the server:"
    cat serve.out
}

if [ "$1" != channels ]; then
    probe "fs_sim (981, fs_sim_t, privilege.h's list)" -w sim
    probe "fs_loop (982, fs_loop_t, privilege.h's list)" -w loop
    probe "fs_loop without mem_lock" -w loop -k pathspace,public_channel
    probe "fs_loop without mem_lock, its memory locked while still root" -w loop -k pathspace,public_channel -L
    probe "fs_ai (983, fs_ai_t, privilege.h's list)" -w ai
    probe "fs_rec (984, fs_rec_t, no ability)" -w rec
    probe "fs_fault (983:985, fs_fault_t, privilege.h's list)" -w fault
    probe "fs_fault as user 985, without SIGNAL (PLAN.md 2.1 as written)" -w fault -u 985:985
    probe "fs_fault as user 985 with SIGNAL (the alternative)" -w fault -u 985:985 \
        -k pathspace,public_channel,signal
    (FS_TEST_WITHOUT=pathspace && export FS_TEST_WITHOUT && probe "fs_ai without pathspace (FS_TEST_WITHOUT)" -w ai)
    (FS_TEST_WITHOUT=public_channel && export FS_TEST_WITHOUT &&
        probe "fs_ai without public_channel (FS_TEST_WITHOUT)" -w ai)
fi
connect "fs_sim to a loop's channel (allowed)" loop fs-loop-0 sim
connect "fs_sim to an AI's channel (allowed)" ai fs-ai-0 sim
connect "fs_sim to fs_fault's channel (allowed)" fault fs-fault sim
connect "a loop to fs_sim's channel (allowed)" sim fs-sim loop
connect "an AI to a loop's channel (S8: refused with the policy)" loop fs-loop-0 ai
connect "an AI to fs_sim's channel (S8: refused with the policy)" sim fs-sim ai
connect "the recorder to a loop's channel (to be refused with the policy)" loop fs-loop-0 rec
rm -f probe.out serve.out
