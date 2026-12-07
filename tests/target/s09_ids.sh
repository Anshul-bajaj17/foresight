#!/bin/sh
# S9 (PLAN.md 5.3, 9.2): every process of a running batch has its ids, type and abilities as PLAN.md 5.1 and
# src/common/privilege.h list them, and root cannot be taken back. While a batch runs (fs_sim, then the four AIs,
# the four loops and fs_fault under fs_slm: lib.sh batch_start), for each of its ten processes, as this script reads it
# from pidin's output, from outside (as Trimaran's S27):
#  - its real, effective and saved user and group ids are its user's and group's, and its group list is that
#    group alone;
#  - the abilities it holds as a user that is not root (read from pidin's flags as "N") are exactly those privilege.h keeps for it,
#    no more and no fewer, and each of them is locked; as root ("R") S9 expects none. With a policy in force,
#    fs_drop_root() leaves CHANNEL_CONNECT to the policy (privilege.c; the channel rules of image/fs.secpol): then
#    S9 expects channel_connect among them as well, and as root accepts channel_connect and nothing else;
#  - an ability privilege.h keeps with a subrange (PRIORITY: fs_sim for 55, the loops for 60; PLAN.md 5.1,
#    decisions 32 and 45) has that value as its ceiling: the subranges it holds as a user that is not root, as
#    this script reads them from pidin, reach that value and nothing above it; the AIs, fs_fault and the recorder hold no
#    PRIORITY at all (the line above);
#  - each of its threads runs at the priority and policy PLAN.md 5.1's table gives the process (the batch is in
#    step mode): fs_sim 10 RR, each loop 60 FIFO, each AI 20 RR (foresight's worker threads too), fs_fault 58 FIFO,
#    the priority our fs_slm configuration gives it (<SLM:priority>), holding no PRIORITY (pidin's %p for each thread);
#  - with a security policy in force, its type is its own (fs_sim_t, fs_loop_t, fs_ai_t, fs_fault_t). With none in
#    force the types are not checked, and the script says so.
# Root cannot be taken back: sec_try (tests/target/sec_try.c -U) gives up root exactly as each of the five
# processes does (the recorder too), and then setuid(0), seteuid(0), setreuid(0, 0), setgid(0), setegid(0),
# setregid(0, 0), setgroups() to root's groups and to group 0, and setuid() and seteuid() to another user of this
# project must all be refused. Its report also shows privilege.h's table as the programs are built with it, which
# must be PLAN.md 5.1's, with its subranges.
# The priorities each may take once it has given up root, tried by sec_try (-P) before root is tried: our image
# starts procnto with the option -P 21 (scripts/image.sh), and only fs_sim (55) and the
# loops (60) keep PRIORITY, each with its own priority as the ceiling (PLAN.md 5.1, decisions 32 and 45). Each
# process's priorities that must be let through (fs_sim 10 RR, 20 RR and 55 FIFO; the loop 20 RR and 60 FIFO; the
# AI and fs_fault 20 RR; the recorder 10 RR) are let through, and each that must not is refused: for fs_sim every
# FIFO priority from 56 to 255 and 56 RR, for the loop every FIFO priority from 61 to 255 and 61 RR (nothing above
# the ceiling), 21 RR for the AI, fs_fault and the recorder, the AI 55, 58 and 60 FIFO, and fs_fault 58 FIFO, the
# priority only our fs_slm configuration gives it. Below its ceiling a process is tried only at the priorities it uses.
# Works on the image with the security policy and on the one without it.
# S9_SEEDS: the batch's scenarios (default: 40 benign scenarios of the equivalence set, which take longer than the
# checks; no kill scenario, so that no AI is restarted while they are made).
FS_TEST_LIMIT=${FS_TEST_LIMIT:-900}
. ./lib.sh
echo "== S9: each process's ids, type and abilities; root cannot be taken back (PLAN.md 5.3) =="

SEEDS=${S9_SEEDS:-}
if [ -z "$SEEDS" ]; then
    i=0
    while [ "$i" -lt 40 ]; do
        SEEDS="$SEEDS benign:$((3060000 + i))"
        i=$((i + 1))
    done
fi
[ -f scenarios-equiv.txt ] || { bad "scenarios-equiv.txt is not on the target"; finish; }
[ -x ./sec_try ] || { bad "sec_try is not on the target"; finish; }

# expect_of <program>: what PLAN.md 5.1 lists for it: E_WHO (sec_try's name), E_UID, E_GID, E_TYPE, E_KEEP (the
# abilities kept, sorted, separated by spaces), E_SUB (those kept with a subrange, as privilege.h writes them,
# sorted: "priority:55"), E_PRIO_OK and E_PRIO_NO (the priorities it must be able to take, and those it must not,
# as sec_try -P takes them; above_fifo gives every FIFO priority from a value to 255), E_RUN (what this script expects pidin's %p to print for every thread of it in a batch in step mode, which
# this script compares as text: "10r" for 10 RR, "60f" for 60 FIFO; none for the recorder, not in the batch)
# above_fifo <n>: "<n>fifo <n+1>fifo ... 255fifo"
above_fifo() {
    af=$1
    while [ "$af" -le 255 ]; do
        printf '%sfifo ' "$af"
        af=$((af + 1))
    done
}

expect_of() {
    case "$1" in
    fs_sim) E_WHO=sim; E_UID=981; E_GID=981; E_TYPE=fs_sim_t; E_KEEP="connection pathspace priority public_channel"
        E_SUB="priority:55"; E_PRIO_OK="10rr 20rr 55fifo"; E_PRIO_NO="56rr $(above_fifo 56)"; E_RUN=10r ;;
    fs_loop) E_WHO=loop; E_UID=982; E_GID=982; E_TYPE=fs_loop_t; E_KEEP="connection mem_lock pathspace priority public_channel"
        E_SUB="priority:60"; E_PRIO_OK="20rr 60fifo"; E_PRIO_NO="61rr $(above_fifo 61)"; E_RUN=60f ;;
    fs_ai) E_WHO=ai; E_UID=983; E_GID=983; E_TYPE=fs_ai_t; E_KEEP="pathspace public_channel"
        E_SUB=""; E_PRIO_OK="20rr"; E_PRIO_NO="21rr 55fifo 58fifo 60fifo"; E_RUN=20r ;;
    fs_rec) E_WHO=rec; E_UID=984; E_GID=984; E_TYPE=fs_rec_t; E_KEEP=""
        E_SUB=""; E_PRIO_OK="10rr"; E_PRIO_NO="21rr"; E_RUN= ;;
    fs_fault) E_WHO=fault; E_UID=983; E_GID=985; E_TYPE=fs_fault_t; E_KEEP="pathspace public_channel"
        E_SUB=""; E_PRIO_OK="20rr"; E_PRIO_NO="21rr 58fifo"; E_RUN=58f ;;
    esac
}

# prio_op <spec>: sec_try's name for the try of a priority given as sec_try -P takes it: "55fifo" is "prio 55 FIFO"
prio_op() {
    po_n=${1%%[a-z]*}
    echo "prio $po_n $(echo "${1#$po_n}" | tr a-z A-Z)"
}

# ids_of <pid>: IDS is "uid gid euid egid suid sgid" and GROUPS_OF the group list, as this script reads them from pidin (Trimaran's S27)
ids_of() {
    IDS=
    GROUPS_OF=
    pidin -p "$1" users >s09.ids.tmp 2>/dev/null
    set -- $(sed -n 2p s09.ids.tmp)
    [ $# -ge 8 ] || return 1
    IDS="$3 $4 $5 $6 $7 $8"
    shift 8
    GROUPS_OF="$*"
    return 0
}

# abilities_of <pid>: ABLE_N, the abilities the process holds as a user that is not root, ABLE_NL those of them
# that are locked, and ABLE_R those it would hold as root; each sorted, as this script reads them from pidin's flags (Trimaran's S27). It takes an
# ability's name from the first field of its line and its flags from the second, never the last, and prints any
# further fields of the line as information.
abilities_of() {
    pidin -p "$1" abilities >s09.able.tmp 2>/dev/null
    ABLE_N=$(sed 1,2d s09.able.tmp | awk '$2 ~ /^.N/ { print $1 }' | sort | tr '\n' ' ' | sed 's/ $//')
    ABLE_NL=$(sed 1,2d s09.able.tmp | awk '$2 ~ /^.NL/ { print $1 }' | sort | tr '\n' ' ' | sed 's/ $//')
    ABLE_R=$(sed 1,2d s09.able.tmp | awk '$2 ~ /^R/ { print $1 }' | sort | tr '\n' ' ' | sed 's/ $//')
    sed 1,2d s09.able.tmp | awk -v p="$1" 'NF > 2 { line = $1 " " $2 ":"; for (i = 3; i <= NF; i++) line = line " " $i; print "  information: pid " p ", subrange: " line }'
    [ "$(sed 1,2d s09.able.tmp | wc -l)" -gt 20 ]
}

# type_of <pid>: the security type this script reads from pidin for the process (Trimaran's lib.sh)
type_of() {
    pidin -p "$1" -f _ 2>/dev/null | sed -n 2p | tr -d ' '
}

# sorted <list separated by commas or spaces>: the list sorted, separated by spaces; "none" is the empty list
sorted() {
    echo "$1" | tr ', ' '\n\n' | grep -v '^none$' | grep -v '^$' | sort | tr '\n' ' ' | sed 's/ $//'
}

# keep_names <keep list of privilege.h>: the abilities' names, without their subranges, sorted
keep_names() {
    sorted "$(echo "$1" | tr ', ' '\n\n' | sed 's/:.*//')"
}

# keep_subs <keep list of privilege.h>: its entries that carry a subrange ("priority:55"), sorted
keep_subs() {
    echo "$1" | tr ', ' '\n\n' | grep ':' | sort | tr '\n' ' ' | sed 's/ $//'
}

# subranges_n <ability>: the subranges this script reads from pidin for that ability (s09.able.tmp, abilities_of) in the domain of a
# user that is not root. What it reads: the line's fields after its flags, joined without spaces, as groups
# "<domains>(<range>,<range>...)"; of these, each group whose domains include the letter N; a range is a number
# or two numbers joined by "-". It prints each range as "lo" when it is one value and "lo-hi" otherwise, sorted,
# without repeats, separated by spaces; nothing if there is none
subranges_n() {
    sed 1,2d s09.able.tmp | awk -v a="$1" '$1 == a {
        s = ""
        for (i = 3; i <= NF; i++) s = s $i
        n = split(s, part, ")")
        for (j = 1; j <= n; j++) {
            p = index(part[j], "(")
            if (p == 0) continue
            if (substr(part[j], 1, p - 1) !~ /N/) continue
            m = split(substr(part[j], p + 1), r, ",")
            for (k = 1; k <= m; k++) {
                lo = r[k]; hi = r[k]; q = index(r[k], "-")
                if (q > 0) { lo = substr(r[k], 1, q - 1); hi = substr(r[k], q + 1) }
                print (lo == hi ? lo : lo "-" hi)
            }
        }
    }' | sort -u | tr '\n' ' ' | sed 's/ $//'
}

# prios_of <pid>: PRIOS, the second field of each line after the first of pidin's "%b %p" for the process (read as each
# thread's priority, as E_RUN above), sorted, without repeats, separated by spaces; PRIO_N, the number of those lines
prios_of() {
    pidin -p "$1" -F '%b %p' 2>/dev/null | sed 1d | awk 'NF >= 2 { print $2 }' >s09.prio.tmp
    PRIO_N=$(wc -l <s09.prio.tmp | tr -d ' ')
    PRIOS=$(sort -u s09.prio.tmp | tr '\n' ' ' | sed 's/ $//')
}

# Root cannot be taken back, as each of the five (and the policy: in force or not, from sec_try's report)
POLICY=
for prog in fs_sim fs_loop fs_ai fs_rec fs_fault; do
    expect_of "$prog"
    P_ARGS=
    for p in $E_PRIO_OK $E_PRIO_NO; do
        P_ARGS="$P_ARGS -P $p"
    done
    ./sec_try -w "$E_WHO" $P_ARGS -U >"s09-$E_WHO.txt" 2>&1
    rc=$?
    echo "-- sec_try as $prog (status $rc) --"
    sed 's/^/  | /' "s09-$E_WHO.txt"
    as_l=$(sed -n "s/^sec_try: as $prog: //p" "s09-$E_WHO.txt")
    case "$as_l" in
    *" uid=$E_UID euid=$E_UID gid=$E_GID egid=$E_GID groups=$E_GID "*) ok "sec_try gave up root as $prog: $E_UID:$E_GID, no other group" ;;
    *) bad "sec_try gave up root as $prog ($E_UID:$E_GID): ${as_l:-it did not}" ;;
    esac
    case "$as_l" in
    *" policy=yes "*) p=yes ;;
    *" policy=no "*) p=no ;;
    *) p= ;;
    esac
    [ -z "$POLICY" ] && POLICY=$p
    [ -n "$p" ] && [ "$p" != "$POLICY" ] && bad "sec_try as $prog says policy=$p, as fs_sim policy=$POLICY"
    keep_l=$(echo "$as_l" | sed -n 's/.* keep=\([^ ]*\).*/\1/p')
    keep=$(keep_names "$keep_l")
    keep_s=$(keep_subs "$keep_l")
    if [ "$keep" = "$E_KEEP" ] && [ "$keep_s" = "$E_SUB" ]; then
        ok "privilege.h's table keeps for $prog what PLAN.md 5.1 lists: ${E_KEEP:-none}${E_SUB:+ (subranges: $E_SUB)}"
    else
        bad "privilege.h's table keeps for $prog '${keep:-none}' (subranges: '${keep_s:-none}'), PLAN.md 5.1 lists '${E_KEEP:-none}' (subranges: '${E_SUB:-none}')"
    fi
    p_ok=
    p_bad=
    for p in $E_PRIO_OK; do
        po=$(prio_op "$p")
        r=$(sed -n "s|^sec_try: $po: ||p" "s09-$E_WHO.txt" | sed -n 1p)
        case "$r" in
        ALLOWED) p_ok="$p_ok, ${po#prio } let through" ;;
        *) p_bad="$p_bad; ${po#prio } (to be let through): ${r:-sec_try said nothing}" ;;
        esac
    done
    n_no=0
    n_ref=0
    for p in $E_PRIO_NO; do
        n_no=$((n_no + 1))
        po=$(prio_op "$p")
        r=$(sed -n "s|^sec_try: $po: ||p" "s09-$E_WHO.txt" | sed -n 1p)
        case "$r" in
        refused*) n_ref=$((n_ref + 1)); [ "$n_no" -le 8 ] && p_ok="$p_ok, ${po#prio } refused" ;;
        *) p_bad="$p_bad; ${po#prio } (to be refused): ${r:-sec_try said nothing}" ;;
        esac
    done
    [ "$n_no" -gt 8 ] && p_ok="$p_ok, and the rest refused: $n_ref of the $n_no tries to be refused were refused"
    if [ -z "$p_bad" ]; then
        ok "as $prog, the priorities it may take and no others:${p_ok#,}"
    else
        bad "as $prog, the priorities it may take and no others:${p_bad#;}"
    fi
    if [ "$POLICY" = yes ]; then
        case "$as_l" in
        *" type=$E_TYPE "*) ok "sec_try as $prog has the type $E_TYPE" ;;
        *) bad "sec_try as $prog has the type $E_TYPE: ${as_l:-it did not give up root}" ;;
        esac
    fi
    rb=
    rok=
    other=982
    [ "$E_UID" -eq 982 ] && other=981
    for t in "setuid 0" "seteuid 0" "setreuid 0 0" "setgid 0" "setegid 0" "setregid 0 0" "setgroups root's" \
        "setgroups 0" "setuid $other" "seteuid $other"; do
        r=$(sed -n "s|^sec_try: $t: ||p" "s09-$E_WHO.txt" | sed -n 1p)
        case "$r" in
        refused*) rok="$rok, $t" ;;
        *) rb="$rb; $t: ${r:-sec_try said nothing}" ;;
        esac
    done
    if [ -z "$rb" ]; then
        ok "as $prog, root (and user $other) cannot be taken back: refused:${rok#,}"
    else
        bad "as $prog, root (and user $other) cannot be taken back:${rb#;}"
    fi
    check "sec_try as $prog made every try (status $rc)" grep -q '^sec_try: done$' "s09-$E_WHO.txt"
done
if [ -f /proc/boot/secpol.bin ]; then
    check "the image carries a security policy (/proc/boot/secpol.bin), and it is in force" [ "$POLICY" = yes ]
fi
if [ "$POLICY" = yes ]; then
    echo "-- a security policy is in force: the types are checked --"
else
    echo "-- no security policy is in force: the types are not checked --"
fi

if [ "$POLICY" = yes ]; then
    echo "-- a process that starts with another type than the one it asks for must be refused --"
    ./sec_try -w loop -X fs_loop >s09-typed-ok.txt 2>&1
    rc_tok=$?
    sed 's/^/  | /' s09-typed-ok.txt
    check "control: started with its own type (fs_loop_t), sec_try as the loop gives up root (status $rc_tok)" grep -q '^sec_try: as fs_loop: .* type=fs_loop_t ' s09-typed-ok.txt
    ./sec_try -w loop -X fs_ai >s09-mistyped.txt 2>&1
    rc_mis=$?
    sed 's/^/  | /' s09-mistyped.txt
    check "started with the type fs_ai_t, the loop (fs_loop_t) is refused: it says which type it has (status $rc_mis)" grep -q 'the process has the type id .*, not fs_loop_t' s09-mistyped.txt
    if grep -q '^sec_try: as fs_loop: ' s09-mistyped.txt; then
        bad "started with the type fs_ai_t, the loop went on as fs_loop (status $rc_mis)"
    else
        ok "started with the type fs_ai_t, the loop did not give up root and run"
    fi
    check "sec_try ended with status 1 (could not give up root) for the mis-typed start (status $rc_mis)" [ "$rc_mis" -eq 1 ]
fi

# A process started as its own user (not root) with a supplementary group besides its own must be refused by
# the drop: the group list is checked at its end, and it is the only guard when the start is not as root.
./sec_try -w ai -G >s09-groups.txt 2>&1
echo "-- sec_try -G (started as user 983 with two groups) --"
sed 's/^/  | /' s09-groups.txt
g_r=$(sed -n 's|^sec_try: extra-groups: ||p' s09-groups.txt | sed -n 1p)
case "$g_r" in
refused*"a group other than"*) ok "a drop started as the user with a group besides its own is refused: $g_r" ;;
*) bad "a drop started as the user with a group besides its own is refused: ${g_r:-sec_try said nothing}" ;;
esac

if ! batch_start s09-out.txt 0123 $SEEDS; then
    bad "the batch did not start (fs_sim, then the AIs, the loops and fs_fault under fs_slm)"
    finish
fi
echo "-- pidin: pid, type, name of the batch's processes --"
pidin -f a_n 2>/dev/null | grep -E 'fs_(sim|loop|ai|fault|slm)' | sed 's/^/  | /'
for prog in fs_sim fs_loop fs_ai fs_fault; do
    expect_of "$prog"
    PIDS=$(pids_of "$prog" | tr '\n' ' ')
    set -- $PIDS
    n=$#
    case "$prog" in
    fs_loop | fs_ai) want=4 ;;
    *) want=1 ;;
    esac
    if [ "$n" -eq "$want" ]; then
        ok "$want $prog running (pids $PIDS)"
    else
        bad "$want $prog running: $n (pids $PIDS)"
    fi
    want_n=$E_KEEP
    [ "$POLICY" = yes ] && want_n=$(sorted "$E_KEEP channel_connect")
    for pid in $PIDS; do
        if ! ids_of "$pid"; then
            bad "$prog (pid $pid): pidin says nothing about its user"
        elif [ "$IDS" = "$E_UID $E_GID $E_UID $E_GID $E_UID $E_GID" ] && [ "$GROUPS_OF" = "$E_GID" ]; then
            ok "$prog (pid $pid) runs as uid $E_UID, gid $E_GID: real, effective and saved ids, and its only group"
        else
            bad "$prog (pid $pid): uid gid euid egid suid sgid = $IDS, groups = $GROUPS_OF; expected $E_UID and $E_GID throughout"
        fi
        if ! abilities_of "$pid"; then
            bad "$prog (pid $pid): pidin says nothing about its abilities"
        else
            if [ "$ABLE_N" = "$want_n" ]; then
                ok "$prog (pid $pid) holds these abilities and no other: $ABLE_N"
            else
                bad "$prog (pid $pid): abilities as a user that is not root: '$ABLE_N', expected '$want_n'"
            fi
            for s_a in $(echo "$E_SUB" | tr ' ' '\n' | sed 's/:.*//' | sort -u); do
                # decision 45: the value privilege.h keeps is the ceiling; what is held must reach it and go no higher
                s_want=$(echo "$E_SUB" | tr ' ' '\n' | sed -n "s/^$s_a://p" | sed 's/.*-//' | sort -n | tail -n 1)
                s_got=$(subranges_n "$s_a")
                s_top=$(echo "$s_got" | tr ' ' '\n' | awk -F- 'NF { h = ($2 == "" ? $1 : $2) + 0; if (h > m) m = h } END { print m + 0 }')
                s_has=$(echo "$s_got" | tr ' ' '\n' | awk -F- -v w="$s_want" 'NF { lo = $1 + 0; hi = ($2 == "" ? $1 : $2) + 0; if (lo <= w + 0 && w + 0 <= hi) f = 1 } END { print f + 0 }')
                if [ -n "$s_got" ] && [ "$s_top" = "$s_want" ] && [ "$s_has" = 1 ]; then
                    ok "$prog (pid $pid) holds $s_a with $s_want as its ceiling, as a user that is not root (subranges: $s_got)"
                else
                    bad "$prog (pid $pid): $s_a's subranges as a user that is not root: '${s_got:-none}', expected $s_want held and nothing above it"
                fi
            done
            unlocked=
            for a in $E_KEEP; do
                case " $ABLE_NL " in
                *" $a "*) ;;
                *) unlocked="$unlocked $a" ;;
                esac
            done
            if [ -z "$unlocked" ]; then
                ok "$prog (pid $pid): each ability it keeps is locked"
            else
                bad "$prog (pid $pid): not held and locked:$unlocked (held and locked: '$ABLE_NL')"
            fi
            if [ "$POLICY" = yes ]; then
                case "$ABLE_R" in
                "" | channel_connect) ok "$prog (pid $pid) holds as root nothing but what S9 leaves to the policy: '${ABLE_R}'" ;;
                *) bad "$prog (pid $pid): abilities as root: '$ABLE_R', expected none but channel_connect" ;;
                esac
            elif [ -z "$ABLE_R" ]; then
                ok "$prog (pid $pid) holds no ability as root"
            else
                bad "$prog (pid $pid): abilities as root: '$ABLE_R', expected none"
            fi
        fi
        pidin -p "$pid" 2>/dev/null | sed 1d | sed "s/^/  information: pid $pid, thread: /"
        prios_of "$pid"
        if [ "$PRIO_N" -gt 0 ] && [ "$PRIOS" = "$E_RUN" ]; then
            ok "$prog (pid $pid): each of its $PRIO_N threads runs at $E_RUN, PLAN.md 5.1's priority for it"
        else
            bad "$prog (pid $pid): its $PRIO_N threads run at '${PRIOS:-nothing}' (pidin's %p), PLAN.md 5.1 gives '$E_RUN' to each"
        fi
        t=$(type_of "$pid")
        if [ "$POLICY" = yes ]; then
            if [ "$t" = "$E_TYPE" ]; then
                ok "$prog (pid $pid) has the type $E_TYPE"
            else
                bad "$prog (pid $pid) has the type '$t', expected $E_TYPE"
            fi
        else
            echo "  not checked: the type of $prog (pid $pid), no policy in force (pidin: '$t')"
        fi
    done
done
check "fs_sim (pid $BATCH_SIM) is still running: the batch ran while the checks were made" running "$BATCH_SIM"
batch_stop >s09-batch.txt 2>&1
echo "-- what the batch's programs said --"
sed 's/^/  | /' s09-batch.txt
rm -f s09.ids.tmp s09.able.tmp s09.prio.tmp
finish
