#!/bin/sh
# The boot check of the image that scripts/image.sh builds (PLAN.md S11). Copied from Trimaran's
# image/boot_check.sh (bcfe765, MIT), renamed, and changed for this project's programs and its scenario.
# Run on the QNX target, as our image asks at the end of system startup, from the image's post_start snippet
# (image/post_start.custom), as "boot_check.sh boot". By hand: sh /tmp/fs/boot_check.sh
#
# What it checks: the programs and the scenario's files are there; when the image carries the security policy, the
# policy is in force; a process of this project gives up root and takes its user, and its type when the policy is
# in force (probe_abilities as the recorder, the process with the fewest abilities); the priorities of a process of ours
# without the PRIORITY ability, on our image with procnto's option -P 21 (scripts/image.sh; PLAN.md 5.1, decision 32):
# sec_try, given up root as the AI, asks for 20 RR and for 21 RR, as S8 does, and this check requires the first allowed
# and the second refused; and one short scenario of the
# equivalence set, which scripts/image.sh put into the image (boot-scenario.txt; FS_BOOT_SCENARIO there, by default
# the kill scenario 3050013): fs_sim in step mode with all four vehicles, then the AIs, the loops and fs_fault under
# fs_slm (lib.sh step_run_slm), so that the AIs are killed, under fs_slm with our configuration (tests/target/fs_slm.sh:
# each AI with the repair setting restart). Its four runs must have the
# reference's outcomes, compared as E3 compares them (PLAN.md 6.4; fs_equiv --outcomes against the reference's lines,
# boot-reference.txt from tests/data/reference-equiv.txt), and be bit for bit the host build's (the digest of every
# tick's command and the final state, boot-host.txt: the host build's fs_equiv on the same scenario when the image
# was built).
#
# It prints a few lines and the verdict; everything is in boot_check.log beside this script. It holds the
# VM's lock (scripts/env.sh, /tmp/fs-lock) while it runs, so a run started from the build host in those seconds is
# refused and not disturbed. Called with "boot" it first removes a lock that is there: no run outlives a boot of
# the VM.
FS_TEST_LIMIT=${FS_TEST_LIMIT:-240}
cd "$(dirname "$0")" || exit 2

if [ "$1" = run ]; then
    # The check itself, with the test library and its time limit. Started below, into the log.
    . ./lib.sh
    echo "== boot check: $(cat ./BUILD 2>/dev/null || echo 'no BUILD file') =="
    uname -a
    kill_leftovers
    for P in fs_sim fs_loop fs_ai fs_fault probe_abilities sec_try fs_equiv fs_slm.sh boot-scenario.txt \
        boot-reference.txt boot-host.txt; do
        check "$P is in /tmp/fs" [ -f "./$P" ]
    done
    ./probe_abilities -w rec -s 1 >boot_check.probe.log 2>&1
    cat boot_check.probe.log
    ID=$(grep '^probe: as fs_rec:' boot_check.probe.log)
    case "$ID" in
    *" uid=984 euid=984 gid=984 egid=984 groups=1:984 "*) ok "a process gives up root and takes its user (984)" ;;
    *) bad "a process gives up root and takes its user (984): '$ID'" ;;
    esac
    if [ -f /proc/boot/secpol.bin ]; then
        case "$ID" in
        *" policy=yes type=fs_rec_t "*) ok "the image's security policy is in force, and the process has its type" ;;
        *) bad "the image's security policy is in force, and the process has its type (fs_rec_t): '$ID'" ;;
        esac
    else
        echo "-- no security policy in this image --"
        case "$ID" in
        *" policy=no type=none "*) ok "no policy in force, and the process runs without a type" ;;
        *) bad "no policy in force, and the process runs without a type: '$ID'" ;;
        esac
    fi

    # A process of ours without the PRIORITY ability (as the AI) asks for 20 RR and for 21 RR; this check requires the first
    # allowed and the second refused (our image: procnto's option -P 21, scripts/image.sh)
    ./sec_try -w ai -P 20rr -P 21rr >boot_check.prio.log 2>&1
    cat boot_check.prio.log
    P20=$(sed -n 's/^sec_try: prio 20 RR: //p' boot_check.prio.log)
    P21=$(sed -n 's/^sec_try: prio 21 RR: //p' boot_check.prio.log)
    case "$P20/$P21" in
    ALLOWED/refused*) ok "as the AI, without the PRIORITY ability: 20 RR allowed and 21 RR refused, as this check requires (procnto -P 21)" ;;
    *) bad "as the AI, without the PRIORITY ability: this check requires 20 RR allowed and 21 RR refused; sec_try said 20 RR '${P20:-nothing}', 21 RR '${P21:-nothing}'" ;;
    esac

    # S11: one short scenario in step mode, under fs_slm
    SCN=$(sed -n 's/^scenario \([a-z]*\) \([0-9]*\)$/\1:\2/p' boot-scenario.txt 2>/dev/null)
    N_SCN=$(grep -c '^scenario ' boot-scenario.txt 2>/dev/null)
    if [ "$N_SCN" != 1 ] || [ -z "$SCN" ]; then
        bad "boot-scenario.txt holds one scenario: it holds ${N_SCN:-none}"
        finish
    fi
    echo "-- the scenario ${SCN%%:*} ${SCN#*:} in step mode: fs_sim, then the AIs, the loops and fs_fault under fs_slm --"
    STEP_SCENARIOS=boot-scenario.txt
    # fs_sim's own limit, in tenths of a second: four fifths of the whole check's
    STEP_LIMIT=$((FS_TEST_LIMIT * 8))
    step_run_slm boot-out.txt 0123 "$SCN"
    rc=$?
    cat boot-out.txt
    check "fs_sim ended normally (status $rc)" [ "$rc" -eq 0 ]
    ./fs_equiv boot-scenario.txt boot-reference.txt --outcomes boot-out.txt >boot-cmp.txt 2>&1
    rc=$?
    cat boot-cmp.txt
    check "fs_equiv compared fs_sim's lines with the reference's (status $rc)" [ "$rc" -eq 0 ]
    for VEH in normal brake-lane brake-ttc-hand foresight; do
        GOT=$(grep "^run [^ ]* [^ ]* $VEH " boot-cmp.txt)
        case "$GOT" in
        "run "*" $VEH same "*) ok "$SCN $VEH: the reference's outcome (PLAN.md 6.4)" ;;
        "") bad "$SCN $VEH: no run" ;;
        *) bad "$SCN $VEH: not the reference's outcome: $GOT" ;;
        esac
        D_GOT=$(echo "$GOT" | sed -n 's/.* digest=\([0-9a-f]*\).*/\1/p')
        D_WANT=$(sed -n "s/^run [^ ]* [^ ]* $VEH .* digest=\([0-9a-f]*\).*/\1/p" boot-host.txt)
        if [ -n "$D_WANT" ] && [ "$D_GOT" = "$D_WANT" ]; then
            ok "$SCN $VEH: bit for bit the host build's (digest $D_GOT)"
        else
            bad "$SCN $VEH: digest ${D_GOT:-none}, the host build's ${D_WANT:-missing}"
        fi
    done
    N_RUN=$(grep -c '^run ' boot-cmp.txt)
    check "four runs compared ($N_RUN)" [ "$N_RUN" -eq 4 ]
    finish
fi

LOCK=/tmp/fs-lock
[ "$1" = boot ] && rm -rf "$LOCK"
if ! mkdir "$LOCK" 2>/dev/null; then
    echo "foresight boot check: not run, the VM is in use by: $(cat $LOCK/owner 2>/dev/null)"
    exit 1
fi
echo "$(hostname):$$:$(date +%s) the image's boot check" >$LOCK/owner

FS_TEST_LIMIT=$FS_TEST_LIMIT sh ./boot_check.sh run >boot_check.log 2>&1
RC=$?
rm -rf "$LOCK"

N_OK=$(grep -c '^  ok:' boot_check.log)
N_BAD=$(grep -c '^  FAIL:' boot_check.log)
echo
echo "foresight boot check: $(cat ./BUILD 2>/dev/null)"
grep '^  FAIL:' boot_check.log
SCN=$(sed -n 's/^scenario \([a-z]*\) \([0-9]*\)$/\1 \2/p' boot-scenario.txt 2>/dev/null)
if [ "$RC" -eq 0 ] && [ "$N_BAD" -eq 0 ] && grep -q '^BOOT PASS$' boot_check.log; then
    echo "foresight boot check: PASS ($N_OK checks: programs, user, policy and priority range; the scenario $SCN in step mode with the reference's outcomes, bit for bit the host build's). Log: $PWD/boot_check.log"
else
    echo "foresight boot check: FAIL ($N_BAD of $((N_OK + N_BAD)) checks failed). Log: $PWD/boot_check.log"
    RC=1
fi
echo
exit "$RC"
