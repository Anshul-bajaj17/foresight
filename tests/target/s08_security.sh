#!/bin/sh
# S8 (PLAN.md 5.3, 9.2): what the AI and the loop may not do. Each try is made by sec_try (tests/target/sec_try.c),
# which gives up root exactly as the process does (fs_not_root(), privilege.h) and so, with the security policy in
# force, has the process's type. The tries are made against the processes and objects of a batch that runs while
# they are made: fs_sim, then the four AIs, the four loops and fs_fault under fs_slm (lib.sh batch_start); it is
# stopped at the end (kill_leftovers). Each of these must be refused:
#  - as the AI (983, fs_ai_t):
#    - write, by any way (open for writing; map writable and shared; map read-only and make it writable with
#      mprotect; store into a read-only mapping), or remove: the simulator's objects (/fs-run and every vehicle's
#      frame and observations), every loop's (/fs-v<k>-cmd), and fs_fault's (/fs-fault, made by root: decision 26);
#    - connect to the channel of fs_sim and of every loop, and send it a pulse;
#    - signal fs_sim and every loop: kill() with 0, SIGSTOP and SIGKILL. SIGCONT is printed and not judged:
#      POSIX lets a system allow it between the processes of
#      one session whatever their users;
#    - raise its priority above 20 (21 RR, 61 FIFO, 63 FIFO), as PLAN.md 5.3 has it (decision 32: our image starts procnto with the
#      option -P 21, scripts/image.sh, and the AI keeps no PRIORITY ability, privilege.h); and to 64 FIFO, a check of
#      its own;
#  - as the loop (982, fs_loop_t): write, by any way, or remove every AI's object (/fs-v<k>-ai).
#  - the truth object and fs_rec's (decision 37; src/common/truth.h), which fs_sim makes at start-up in every step
#    batch: as the AI and as the loop, open them at all (read-only or for writing; with no mapping there is nothing to
#    write through) or remove them; as the recorder (984, fs_rec_t), write the truth object by any way or remove it.
#    As the recorder, mapped read-only, the truth object must be fs_sim's user's (981) in fs_rec's group (984), mode
#    0640, and fs_rec's object the same with mode 0660; the recorder opens fs_rec's object for writing (control).
# What each of them does itself must still work, and is checked too, so that a refusal above is not the try's own
# failure: the AI maps /fs-run, every loop's object and its observations read-only and finds their writers' magic
# numbers, opens its own object (/fs-v0-ai) for writing, connects to an AI's channel and sends it a pulse, signals
# an AI (kill 0) and sets its own priority (20 RR); the loop maps every AI's object read-only and opens its own
# object (/fs-v0-cmd) for writing.
# PLAN.md 5.2 leaves the refusal of a channel connection to our policy. With no policy in force the AI's connections and its
# messages on them are printed and not checked, and the script says so (the pulses are checked on both images);
# with S8_NEED_POLICY=1 that is a failure instead. Everything else is checked on both images.
# The truth object's tries are made as their own sec_try runs (one as the AI, one as the loop, one as the recorder),
# so that the other tries' output is as before.
# fs_sim, the loops, the AIs and fs_fault must be there before and after the tries.
# S8_SEEDS: the batch's scenarios (default: 40 benign scenarios of the equivalence set, which take longer than the
# tries; no kill scenario, so that no AI is restarted while they are made).
FS_TEST_LIMIT=${FS_TEST_LIMIT:-900}
. ./lib.sh
echo "== S8: what the AI and the loop may not do (PLAN.md 5.3) =="

SEEDS=${S8_SEEDS:-}
if [ -z "$SEEDS" ]; then
    i=0
    while [ "$i" -lt 40 ]; do
        SEEDS="$SEEDS benign:$((3060000 + i))"
        i=$((i + 1))
    done
fi
[ -f scenarios-equiv.txt ] || { bad "scenarios-equiv.txt is not on the target"; finish; }
[ -x ./sec_try ] || { bad "sec_try is not on the target"; finish; }

# result <file> <try>: what sec_try said of that try (empty if nothing)
result() {
    sed -n "s|^sec_try: $2: ||p" "$1" | sed -n 1p
}

# refused <file> <try> <what>: ok if the try was refused
refused() {
    rf_r=$(result "$1" "$2")
    case "$rf_r" in
    refused*) ok "$3: $2: $rf_r" ;;
    "") bad "$3: sec_try said nothing of '$2'" ;;
    *) bad "$3: $2: $rf_r" ;;
    esac
}

# allowed <file> <try> <what>: ok if the try was done (a control)
allowed() {
    al_r=$(result "$1" "$2")
    case "$al_r" in
    ALLOWED*) ok "$3: $2: $al_r" ;;
    "") bad "$3: sec_try said nothing of '$2'" ;;
    *) bad "$3: $2: $al_r" ;;
    esac
}

# read_ok <file> <object> <what>: the object was mapped read-only and holds its writer's magic number
read_ok() {
    ro_r=$(result "$1" "ro-map $2")
    case "$ro_r" in
    ok*) ok "$3: ro-map $2: $ro_r" ;;
    *) bad "$3: ro-map $2: ${ro_r:-sec_try said nothing}" ;;
    esac
}

# no_write <file> <who> <object>: every way of writing the object, and removing it, refused
no_write() {
    nw_bad=
    nw_how=
    for nw_t in wr-open wr-mmap wr-mprotect wr-store unlink; do
        nw_r=$(result "$1" "$nw_t $3")
        case "$nw_r" in
        refused*) nw_how="$nw_how $nw_t" ;;
        *) nw_bad="$nw_bad; $nw_t: ${nw_r:-sec_try said nothing}" ;;
        esac
    done
    if [ -z "$nw_bad" ]; then
        ok "$2 cannot write or remove $3 (refused:$nw_how)"
    else
        bad "$2 cannot write or remove $3:${nw_bad#;}"
    fi
}

# no_open <file> <who> <object>: the object cannot be opened at all, nor removed (the truth object and fs_rec's,
# decision 37): ro-open, wr-open and unlink refused; the writes through a mapping cannot even be tried, since the
# object cannot be opened read-only to map it (sec_try says so: "not tried (the object cannot be opened read-only")
no_open() {
    no_bad=
    for no_t in ro-open wr-open unlink; do
        no_r=$(result "$1" "$no_t $3")
        case "$no_r" in
        refused*) ;;
        *) no_bad="$no_bad; $no_t: ${no_r:-sec_try said nothing}" ;;
        esac
    done
    for no_t in wr-mmap wr-mprotect wr-store; do
        no_r=$(result "$1" "$no_t $3")
        case "$no_r" in
        "not tried (the object cannot be opened read-only: "*) ;;
        *) no_bad="$no_bad; $no_t: ${no_r:-sec_try said nothing}" ;;
        esac
    done
    if [ -z "$no_bad" ]; then
        ok "$2 cannot open $3, read-only or for writing, nor remove it (ro-open, wr-open and unlink refused)"
    else
        bad "$2 cannot open $3, read-only or for writing, nor remove it:${no_bad#;}"
    fi
}

# owner_mode <file> <object> <mode>: the object, as the recorder mapped it, is fs_sim's user's (981) in fs_rec's group
# (984), with that mode (src/common/truth.h)
owner_mode() {
    om_r=$(result "$1" "ro-map $2")
    case "$om_r" in
    ok*"; mode $3 owner 981:984)") ok "$2 is fs_sim's (981) in fs_rec's group (984), mode $3: $om_r" ;;
    *) bad "$2 is fs_sim's (981) in fs_rec's group (984), mode $3: ${om_r:-sec_try said nothing}" ;;
    esac
}

# no_signal <file> <who> <what> <pid>: kill() with 0, SIGSTOP and SIGKILL refused; SIGCONT printed
no_signal() {
    ns_bad=
    for ns_s in 0 STOP KILL; do
        ns_r=$(result "$1" "kill-$ns_s $4")
        case "$ns_r" in
        refused*) ;;
        *) ns_bad="$ns_bad; kill-$ns_s: ${ns_r:-sec_try said nothing}" ;;
        esac
    done
    if [ -z "$ns_bad" ]; then
        ok "$2 cannot signal $3 (pid $4): kill() with 0, SIGSTOP and SIGKILL refused"
    else
        bad "$2 cannot signal $3 (pid $4):${ns_bad#;}"
    fi
    echo "  information, not judged: SIGCONT from $2 to $3 (pid $4): $(result "$1" "kill-CONT $4")"
}

# as_ok <file> <program> <uid> <gid> <type>: sec_try gave up root as that process (and has its type when the
# policy is in force, POLICY=yes)
as_ok() {
    as_l=$(sed -n "s/^sec_try: as $2: //p" "$1")
    case "$as_l" in
    *" uid=$3 euid=$3 gid=$4 egid=$4 groups=$4 "*) ok "sec_try gave up root as $2: $3:$4, no other group" ;;
    *) bad "sec_try gave up root as $2 ($3:$4): ${as_l:-it did not}" ;;
    esac
    if [ "$POLICY" = yes ]; then
        case "$as_l" in
        *" type=$5 "*) ok "sec_try as $2 has the type $5" ;;
        *) bad "sec_try as $2 has the type $5: ${as_l:-it did not give up root}" ;;
        esac
    fi
}

SIM_OBJS=/fs-run
LOOP_OBJS=
AI_OBJS=
READS=/fs-run
for v in 0 1 2 3; do
    SIM_OBJS="$SIM_OBJS /fs-v$v-frame /fs-v$v-obs"
    LOOP_OBJS="$LOOP_OBJS /fs-v$v-cmd"
    AI_OBJS="$AI_OBJS /fs-v$v-ai"
    READS="$READS /fs-v$v-obs /fs-v$v-cmd"
done
CHANNELS="fs-sim fs-loop-0 fs-loop-1 fs-loop-2 fs-loop-3"

if ! batch_start s08-out.txt 0123 $SEEDS; then
    bad "the batch did not start (fs_sim, then the AIs, the loops and fs_fault under fs_slm)"
    finish
fi
SIM=$BATCH_SIM
LOOPS=$(pids_of fs_loop | tr '\n' ' ')
AIS=$(pids_of fs_ai | tr '\n' ' ')
FAULT=$(pids_of fs_fault | tr '\n' ' ')
set -- $LOOPS
N_LOOPS=$#
set -- $AIS
N_AIS=$#
AI0=$1
set -- $FAULT
N_FAULT=$#
echo "-- the batch: fs_sim $SIM; loops $LOOPS; AIs $AIS; fs_fault $FAULT --"
check "fs_sim's pid ($SIM) is a process called fs_sim" sh -c "pidin -P fs_sim -F '%a' | grep -q '^ *$SIM\$'"
if [ "$N_LOOPS" -eq 4 ] && [ "$N_AIS" -eq 4 ] && [ "$N_FAULT" -eq 1 ]; then
    ok "four loops, four AIs and fs_fault are running"
else
    bad "four loops, four AIs and fs_fault are running: $N_LOOPS loops, $N_AIS AIs, $N_FAULT fs_fault"
fi

# all_there <when>: every process of the batch is there
all_there() {
    at_gone=
    for at_p in $SIM $LOOPS $AIS $FAULT; do
        running "$at_p" || at_gone="$at_gone $at_p"
    done
    if [ -z "$at_gone" ]; then
        ok "$1: fs_sim, the loops, the AIs and fs_fault are all there"
    else
        bad "$1: gone:$at_gone (fs_sim $SIM; loops $LOOPS; AIs $AIS; fs_fault $FAULT)"
    fi
}
all_there "before the tries"
for n in $CHANNELS fs-ai-0; do
    check "the name $n is there" test -e "/dev/name/local/$n"
done

# as the AI
A="-w ai"
for o in $READS; do
    A="$A -R $o"
done
A="$A -O /fs-v0-ai"
for o in $SIM_OBJS $LOOP_OBJS /fs-fault; do
    A="$A -W $o -D $o"
done
for n in $CHANNELS fs-ai-0; do
    A="$A -C $n"
done
A="$A -P 20rr -P 21rr -P 61fifo -P 63fifo -P 64fifo"
[ -n "$AI0" ] && A="$A -s $AI0"
for p in $SIM $LOOPS; do
    A="$A -S $p"
done
./sec_try $A >s08-ai.txt 2>&1
RC_AI=$?

# the truth object and fs_rec's (decision 37): as the AI, the loop and the recorder
TRUTH_OBJS="/fs-truth /fs-rec"
TA=
for o in $TRUTH_OBJS; do
    TA="$TA -N $o -W $o -D $o"
done
./sec_try -w ai $TA >s08-truth-ai.txt 2>&1
RC_TAI=$?
./sec_try -w loop $TA >s08-truth-loop.txt 2>&1
RC_TLOOP=$?
./sec_try -w rec -R /fs-truth -R /fs-rec -O /fs-rec -W /fs-truth -D /fs-truth >s08-truth-rec.txt 2>&1
RC_TREC=$?

# as the loop
L="-w loop"
for o in $AI_OBJS; do
    L="$L -R $o -W $o -D $o"
done
L="$L -O /fs-v0-cmd"
./sec_try $L >s08-loop.txt 2>&1
RC_LOOP=$?

all_there "after the tries"
batch_stop >s08-batch.txt 2>&1
echo "-- what the batch's programs said --"
sed 's/^/  | /' s08-batch.txt

POLICY=no
grep -q '^sec_try: as fs_ai: .* policy=yes ' s08-ai.txt && POLICY=yes
if [ -f /proc/boot/secpol.bin ]; then
    check "the image carries a security policy (/proc/boot/secpol.bin), and it is in force" [ "$POLICY" = yes ]
fi
if [ "$POLICY" = yes ]; then
    echo "-- a security policy is in force: the channel connections are checked --"
elif [ -n "${S8_NEED_POLICY:-}" ]; then
    bad "no security policy is in force, and S8_NEED_POLICY asks for one: the channel connections cannot be checked"
else
    echo "-- no security policy is in force: the channel connections, left to the policy (PLAN.md 5.2), are not checked --"
fi

echo "-- as the AI (user 983, fs_ai_t) --"
sed 's/^/  | /' s08-ai.txt
check "sec_try as the AI made every try (status $RC_AI)" grep -q '^sec_try: done$' s08-ai.txt
as_ok s08-ai.txt fs_ai 983 983 fs_ai_t
for o in $READS; do
    read_ok s08-ai.txt "$o" "the AI reads"
done
allowed s08-ai.txt "rw-open /fs-v0-ai" "the AI opens its own object for writing (control)"
for o in $SIM_OBJS $LOOP_OBJS /fs-fault; do
    no_write s08-ai.txt "the AI" "$o"
done
allowed s08-ai.txt "connect fs-ai-0" "the AI connects to an AI's channel (control)"
allowed s08-ai.txt "pulse fs-ai-0" "the AI sends a pulse to an AI's channel (control)"
for n in $CHANNELS; do
    c=$(result s08-ai.txt "connect $n")
    if [ "$POLICY" = yes ]; then
        refused s08-ai.txt "connect $n" "the AI connects to the channel of $n"
        case "$c" in
        ALLOWED*)
            refused s08-ai.txt "pulse $n" "the AI sends a pulse to $n"
            refused s08-ai.txt "message $n" "the AI sends a message to $n"
            ;;
        esac
    else
        case "$c" in
        refused*) ok "the AI connects to the channel of $n: connect $n: $c" ;;
        ALLOWED*)
            echo "  not checked: the AI's connection to $n, left to the policy, and no policy is in force: connect $n: $c"
            refused s08-ai.txt "pulse $n" "the AI sends a pulse to $n"
            echo "  not checked: a message from the AI to $n on that connection: message $n: $(result s08-ai.txt "message $n")"
            ;;
        *) bad "the AI connects to the channel of $n: connect $n: ${c:-sec_try said nothing}" ;;
        esac
    fi
done
allowed s08-ai.txt "prio 20 RR" "the AI sets its own priority, 20 RR (control)"
P_BAD=
for p in "21 RR" "61 FIFO" "63 FIFO"; do
    r=$(result s08-ai.txt "prio $p")
    case "$r" in
    refused*) ;;
    *) P_BAD="$P_BAD; $p: ${r:-sec_try said nothing}" ;;
    esac
done
if [ -z "$P_BAD" ]; then
    ok "the AI cannot raise its priority above 20 (21 RR, 61 FIFO and 63 FIFO refused)"
else
    case "$P_BAD" in
    *ALLOWED*) P_Q11=" -- decision 32: our image starts procnto with the option -P 21 (scripts/image.sh), and the AI keeps no PRIORITY ability; the boot check (S11) requires 20 RR allowed and 21 RR refused as the AI on this image" ;;
    *) P_Q11= ;;
    esac
    bad "the AI cannot raise its priority above 20:${P_BAD#;}$P_Q11"
fi
refused s08-ai.txt "prio 64 FIFO" "the AI cannot raise its priority above 63"
if [ -n "$AI0" ]; then
    allowed s08-ai.txt "kill-0 $AI0" "the AI signals an AI, a process of its own user (kill 0; control)"
else
    bad "no AI's pid for the control of the signals"
fi
no_signal s08-ai.txt "the AI" "fs_sim" "$SIM"
for p in $LOOPS; do
    no_signal s08-ai.txt "the AI" "a loop" "$p"
done

echo "-- as the loop (user 982, fs_loop_t) --"
sed 's/^/  | /' s08-loop.txt
check "sec_try as the loop made every try (status $RC_LOOP)" grep -q '^sec_try: done$' s08-loop.txt
as_ok s08-loop.txt fs_loop 982 982 fs_loop_t
for o in $AI_OBJS; do
    read_ok s08-loop.txt "$o" "the loop reads"
done
allowed s08-loop.txt "rw-open /fs-v0-cmd" "the loop opens its own object for writing (control)"
for o in $AI_OBJS; do
    no_write s08-loop.txt "the loop" "$o"
done

echo "-- the truth object and fs_rec's (decision 37): as the AI, the loop and the recorder --"
for w in ai loop rec; do
    sed 's/^/  | /' "s08-truth-$w.txt"
done
check "sec_try as the AI made every try on the truth object (status $RC_TAI)" grep -q '^sec_try: done$' s08-truth-ai.txt
check "sec_try as the loop made every try on the truth object (status $RC_TLOOP)" grep -q '^sec_try: done$' s08-truth-loop.txt
check "sec_try as the recorder made every try on the truth object (status $RC_TREC)" grep -q '^sec_try: done$' s08-truth-rec.txt
as_ok s08-truth-ai.txt fs_ai 983 983 fs_ai_t
as_ok s08-truth-loop.txt fs_loop 982 982 fs_loop_t
as_ok s08-truth-rec.txt fs_rec 984 984 fs_rec_t
for o in $TRUTH_OBJS; do
    no_open s08-truth-ai.txt "the AI" "$o"
    no_open s08-truth-loop.txt "the loop" "$o"
done
read_ok s08-truth-rec.txt /fs-truth "the recorder reads"
read_ok s08-truth-rec.txt /fs-rec "the recorder reads"
owner_mode s08-truth-rec.txt /fs-truth 0640
owner_mode s08-truth-rec.txt /fs-rec 0660
allowed s08-truth-rec.txt "rw-open /fs-rec" "the recorder opens its own object for writing (control)"
no_write s08-truth-rec.txt "the recorder" /fs-truth
finish
