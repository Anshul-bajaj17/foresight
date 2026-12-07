#!/bin/sh
# fs_slm: this project's own slm (PLAN.md 2.1, 4.3), after Trimaran's demo/lander/slm_proxy.sh (bcfe765, MIT).
# A copy of the image's slm under its own name, fs_slm, asked for an access point of its own (-n /dev/slm-fs), so that
# nothing here ever stops the system's slm, by name or otherwise. Runs on the target, in the directory that holds
# the programs (/tmp/fs).
#
#   sh fs_slm.sh start [VEHICLES] [LOG]   start fs_slm with the AIs and the loops of VEHICLES (default 0123) and
#                                         fs_fault; LOG gets what they print (default fs_slm.log). Returns once
#                                         every one of them has attached its name, or fails
#   sh fs_slm.sh stop                     stop fs_slm and what it started
#   sh fs_slm.sh config [VEHICLES]        print the configuration start would use
# or, sourced by a test script: fs_slm_start, fs_slm_stop, fs_slm_config.
#
# What it starts, from a configuration written at each start (as Trimaran's, whose syntax this copies):
#   ai-<k>    fs_ai -v k, type fs_ai_t, with the repair setting restart (<SLM:repair>restart</SLM:repair>) and a waitfor
#             on its name (<SLM:waitfor>), on which its loop depends: by the time its name is there it has made its shared object.
#   loop-<k>  fs_loop -v k, type fs_loop_t, after ai-<k> (state="stateless", asked so that an AI's restart leaves its loop as
#             it is). Repair setting none (<SLM:repair>none</SLM:repair>): a loop that ends is a failure of the run, not to be hidden. FS_LOOP_OPTS,
#             if set, is added to its arguments (lib.sh rt_run_slm: "-M DIR", the M1 and M2 samples).
#   fault     fs_fault, type fs_fault_t. Repair setting none as well, and its priority, 58 FIFO
#             (<SLM:priority>58f</SLM:priority>); our policy (image/fs.secpol) gives fs_fault_t PRIORITY for 58 as root only; fs_fault
#             never sets a priority itself and gives up PRIORITY with root before anything else, and S9 checks that the running
#             process holds none (PLAN.md 5.1, 5.2, decision 32); it ends if it was not started at 58.
# The configuration asks for the AIs, the loops and fs_fault to be started as root with their types (<SLM:type>, as Trimaran's configuration
# gives it).
# Each process gives up root itself (src/common/privilege.h).
#
# fs_sim is not among them: the test script starts it first, with the batch's arguments, and waits for it
# (lib.sh). It makes every shared object of the run afresh, so it must run before the others; its exit status
# and its standard output are the batch's result; and it must never be started again.
#
# The limit on restarts we ask fs_slm for, -R 1000/min (slm's option, as Trimaran's): a batch kills the four AIs once per kill
# scenario; 300 kill scenarios give 1,200 restarts, spread over the batch. The check of
# a batch counts the restarts itself (each AI's object counts its incarnations, and each AI process prints a
# start line into LOG, fs_ai.c; S6); nothing about slm's own timing is measured or stated.
FS_SLM_BIN=${FS_SLM_BIN:-/proc/boot/slm}
FS_SLM_AP=/dev/slm-fs

fs_slm_config() {
    fc_veh=${1:-0123}
    fc_log=${2:-${FS_DIR:-$PWD}/fs_slm.log}
    fc_dir=${FS_DIR:-$PWD}
    echo "<SLM:system>"
    for fc_v in 0 1 2 3; do
        case "$fc_veh" in *$fc_v*) ;; *) continue ;; esac
        cat <<SLMEOF
  <SLM:component name="ai-$fc_v">
    <SLM:command>$fc_dir/fs_ai</SLM:command>
    <SLM:args>-v $fc_v</SLM:args>
    <SLM:stdout iomode="a">$fc_log</SLM:stdout>
    <SLM:stderr iomode="a">$fc_log</SLM:stderr>
    <SLM:repair>restart</SLM:repair>
    <SLM:type>fs_ai_t</SLM:type>
    <SLM:waitfor wait="pathname">/dev/name/local/fs-ai-$fc_v</SLM:waitfor>
  </SLM:component>
  <SLM:component name="loop-$fc_v">
    <SLM:depend state="stateless">ai-$fc_v</SLM:depend>
    <SLM:command>$fc_dir/fs_loop</SLM:command>
    <SLM:args>-v $fc_v${FS_LOOP_OPTS:+ $FS_LOOP_OPTS}</SLM:args>
    <SLM:stdout iomode="a">$fc_log</SLM:stdout>
    <SLM:stderr iomode="a">$fc_log</SLM:stderr>
    <SLM:repair>none</SLM:repair>
    <SLM:type>fs_loop_t</SLM:type>
  </SLM:component>
SLMEOF
    done
    cat <<SLMEOF
  <SLM:component name="fault">
    <SLM:command>$fc_dir/fs_fault</SLM:command>
    ${FS_FAULT_OPTS:+<SLM:args>$FS_FAULT_OPTS</SLM:args>}
    <SLM:stdout iomode="a">$fc_log</SLM:stdout>
    <SLM:stderr iomode="a">$fc_log</SLM:stderr>
    <SLM:repair>none</SLM:repair>
    <SLM:priority>58f</SLM:priority>
    <SLM:type>fs_fault_t</SLM:type>
  </SLM:component>
</SLM:system>
SLMEOF
}

# the pids of the processes called fs_slm: ours only, never the system's slm
fs_slm_pids() {
    pidin -P fs_slm -F '%a' 2>/dev/null | sed -n '2,$p' | tr -d ' '
}

# fs_slm_stop: SIGTERM to fs_slm, for it to stop its components; SIGKILL if it is still there after 3 s; then
# SIGKILL to whatever of its components is left. Only the name fs_slm is ever signalled by name.
fs_slm_stop() {
    slay -f -Q -s SIGTERM fs_slm >/dev/null 2>&1
    fs_i=0
    while [ "$fs_i" -lt 30 ] && [ -n "$(fs_slm_pids)" ]; do
        sleep 0.1
        fs_i=$((fs_i + 1))
    done
    slay -f -Q -s SIGKILL fs_slm >/dev/null 2>&1
    slay -f -Q -s SIGKILL fs_ai fs_loop fs_fault >/dev/null 2>&1
    return 0
}

# fs_slm_start [VEHICLES] [LOG]: as "start" above. Status 0 once every name is there.
fs_slm_start() {
    fs_veh=${1:-0123}
    fs_log=${2:-fs_slm.log}
    fs_dir=${FS_DIR:-$PWD}
    case "$fs_log" in /*) ;; *) fs_log=$fs_dir/$fs_log ;; esac
    fs_slm_stop
    if ! [ -x "$fs_dir/fs_slm" ]; then
        if ! [ -x "$FS_SLM_BIN" ] && [ -x /usr/sbin/slm ]; then
            FS_SLM_BIN=/usr/sbin/slm
        fi
        cp "$FS_SLM_BIN" "$fs_dir/fs_slm" 2>/dev/null || {
            echo "fs_slm: slm is not on this image ($FS_SLM_BIN); see scripts/vm-create.sh (--slm=yes)"
            return 1
        }
    fi
    : >"$fs_log"
    FS_DIR=$fs_dir fs_slm_config "$fs_veh" "$fs_log" >"$fs_dir/fs-slm.xml"
    "$fs_dir/fs_slm" -n "$FS_SLM_AP" -V -R 1000/min "$fs_dir/fs-slm.xml" >"$fs_dir/fs_slm.out" 2>&1 &
    fs_names=fs-fault
    for fs_v in 0 1 2 3; do
        case "$fs_veh" in *$fs_v*) fs_names="$fs_names fs-ai-$fs_v fs-loop-$fs_v" ;; esac
    done
    for fs_n in $fs_names; do
        fs_i=0
        while [ "$fs_i" -lt 300 ] && ! [ -e "/dev/name/local/$fs_n" ]; do
            sleep 0.1
            fs_i=$((fs_i + 1))
        done
        if ! [ -e "/dev/name/local/$fs_n" ]; then
            echo "fs_slm: $fs_n did not come up; fs_slm said:"
            cat "$fs_dir/fs_slm.out"
            echo "and its components:"
            cat "$fs_log"
            return 1
        fi
    done
    return 0
}

case "${0##*/}" in
fs_slm.sh)
    FS_DIR=${FS_DIR:-$(cd "$(dirname "$0")" && pwd)}
    case "$1" in
    start)
        shift
        fs_slm_start "$@"
        exit $?
        ;;
    stop)
        fs_slm_stop
        exit $?
        ;;
    config)
        shift
        fs_slm_config "$@"
        exit $?
        ;;
    *)
        echo "usage: sh fs_slm.sh start [VEHICLES] [LOG] | stop | config [VEHICLES]" >&2
        exit 2
        ;;
    esac
    ;;
esac
