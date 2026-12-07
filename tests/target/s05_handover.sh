#!/bin/sh
# S5 (PLAN.md 9.2, 3.2, 3.3): the reflex handover on the target.
#  1. ho_test, a writer process and a reader process over POSIX shared memory: under stress every adopted
#     copy is exactly its publication, no copy fails the checksum or a check the writer's data never fail,
#     and copies caught in the middle of a write were rejected (odd or torn) at least once, with a spinner
#     process on the reader's processor meant to make them so (as H11); a writer killed, or stopped, in the
#     middle of a write leaves the header naming the previous publication and nothing half-written is
#     adopted or even rejected; a restarted writer goes on from the shared object.
#  2. Foresight in step mode (fs_sim, fs_ai -v 3, fs_loop -v 3) on scenarios of the equivalence set: every
#     reflex the AI published was adopted by the loop, each in its release tick, and none was rejected; the
#     AI named each reflex in the header in its release tick, never before it nor after it, and the header
#     never named no slot (fs_sim's "# header" line: it reads the header between ticks; the loop alone cannot
#     see a reflex named early, since it adopts none before its release tick, D6); and in every tick the AI
#     published exactly the commands its timing releases (fs_sim's "# timing" line).
# S5_N: the stress test's publications (default 300000).
FS_TEST_LIMIT=${FS_TEST_LIMIT:-900}
. ./lib.sh
echo "== S5: the reflex handover on the target =="

for m in "stress ${S5_N:-300000}" kill delay; do
    echo "-- ho_test $m"
    if ./ho_test $m; then ok "ho_test $m"; else bad "ho_test $m"; fi
done

echo "-- foresight in step mode"
SC="child:3000161 object:3010008 benign:3060003 ooc:3040000 child:3000005"
step_run s05-step.txt 3 $SC
rc=$?
cat s05-step.txt
[ "$rc" -eq 0 ] && ok "fs_sim ended normally" || bad "fs_sim ended with status $rc"
n=0
while read -r hash who cls seed rest; do
    [ "$hash" = "#" ] && [ "$who" = "foresight" ] || continue
    n=$((n + 1))
    set -- $rest
    # rest: reflexes published P adopted A at-release R rejected J; modes ...
    pub=$3; ado=$5; rel=$7; rej=${9%;}
    if [ "$pub" -gt 0 ] && [ "$ado" -eq "$pub" ] && [ "$rel" -eq "$ado" ] && [ "$rej" -eq 0 ]; then
        ok "$cls $seed: $pub reflexes published, all adopted in their release tick, none rejected"
    else
        bad "$cls $seed: published $pub, adopted $ado, in their release tick $rel, rejected $rej"
    fi
done < s05-step.txt
[ "$n" -eq 5 ] && ok "five foresight runs" || bad "$n foresight runs of 5"
# the header as fs_sim read it between ticks: each reflex named in its release tick
nh=0
while read -r hash kw cls seed who rest; do
    [ "$hash" = "#" ] && [ "$kw" = "header" ] || continue
    nh=$((nh + 1))
    # rest: reflexes named in the header before their release tick E, after it N; headers naming no slot S
    named=$(echo "$rest" | sed -n 's/^reflexes named in the header before their release tick \([0-9]*\), after it \([0-9]*\); headers naming no slot \([0-9]*\)$/\1 \2 \3/p')
    if [ -z "$named" ]; then
        bad "$cls $seed: fs_sim's header line does not have its three counts"
        continue
    fi
    set -- $named
    if [ "$1" -eq 0 ] && [ "$2" -eq 0 ] && [ "$3" -eq 0 ]; then
        ok "$cls $seed: each reflex named in the header in its release tick"
    else
        bad "$cls $seed: $1 reflexes named in the header before their release tick, $2 after it, $3 headers naming no slot"
    fi
done < s05-step.txt
[ "$nh" -eq 5 ] && ok "five header lines" || bad "$nh header lines of 5"
# in every tick, the publications the timing releases
nt=0
while read -r hash kw cls seed veh rest; do
    [ "$hash" = "#" ] && [ "$kw" = "timing" ] || continue
    nt=$((nt + 1))
    # rest: ticks whose publications are not the timing's N
    off=${rest##* }
    if [ "$off" = "0" ]; then
        ok "$cls $seed ${veh%:}: in every tick the AI published the commands its timing releases"
    else
        bad "$cls $seed ${veh%:}: $off ticks whose publications are not the timing's"
    fi
done < s05-step.txt
[ "$nt" -eq 5 ] && ok "five timing lines" || bad "$nt timing lines of 5"
finish
