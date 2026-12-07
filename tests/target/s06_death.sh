#!/bin/sh
# S6 (PLAN.md 9.2, 4.2, 4.3, decisions 19 and 22): the AI's death and restart, on kill scenarios of the
# equivalence set in step mode, with the AIs, the loops and fs_fault under this project's own slm (fs_slm,
# never the system's). For every run:
#  - no AI publishes anything from the kill until it is back (fs_fault's SIGKILL, between two ticks);
#  - each AI is started again (fs_slm.sh gives each AI the repair setting restart), and the restarted AI's first publication is of the cycle at the grid's first
#    point at or after the scenario's restart time (it waits for the restart time and resumes on the grid);
#  - in every tick each AI published exactly the commands its timing releases in that tick (fs_sim's
#    "# timing" lines): nothing while dead, no backlog published at once after the restart; and no AI ended
#    while it worked on a tick (fs_sim stops the batch with status 1 if one does);
#  - each AI is started again once per kill and never otherwise: in the j-th kill scenario of the batch each AI
#    is in its incarnation j + 1 (its object counts them from 1; fs_slm.sh); and each AI's processes are
#    counted too, so that one that ends before it reaches its object, which the object never counts, is seen:
#    every fs_ai process prints a start line before anything else it does ("fs_ai K: started",
#    fs_ai.c), and one that ends at fs_sim's exit pulse says so ("fs_ai K: ends: the batch is over"); in the
#    batch's log (what fs_slm's components print, fs_slm.sh) each AI has 1 + the batch's kill scenarios start
#    lines before its end line, and one end line. Starts after the end line (fs_slm, still running, with each AI's
#    repair setting restart) are printed as information;
#  - every vehicle's commands at every tick and final state are bit for bit those of the host build
#    (equiv-host.txt, from make equiv-host), which gives the reference's outcome in all 1,204 runs (E2): so
#    the AI alone's watchdog, the brake rules, foresight's controlled stop 150 ms after the AI's last
#    command, its full braking for a hazard in the path while the last reflex's thresholds are valid, and
#    the reflex's expiry all happen exactly as there;
#  - foresight's loop modes from the kill to its first reflex after the restart are printed.
# S6_SEEDS: the scenarios (default: eight kill scenarios, among them the demo's 3050013 and 3050010 of
# decision 19).
FS_TEST_LIMIT=${FS_TEST_LIMIT:-1800}
. ./lib.sh
echo "== S6: the AI's death and restart =="
SEEDS=${S6_SEEDS:-"kill:3050000 kill:3050001 kill:3050002 kill:3050003 kill:3050010 kill:3050013 kill:3050020 kill:3050031"}
[ -f equiv-host.txt ] || { bad "equiv-host.txt (the host build's digests) is not on the target"; finish; }

STEP_LIMIT=${STEP_LIMIT:-15000}
step_run_slm s06-out.txt 0123 $SEEDS
rc=$?
grep '^#' s06-out.txt
[ "$rc" -eq 0 ] && ok "fs_sim ended normally" || bad "fs_sim ended with status $rc"

# every run bit for bit as the host build's
runs=0
same=0
while read -r c sd veh rest; do
    case "$c" in "#"*|"") continue ;; esac
    runs=$((runs + 1))
    set -- $rest
    eval "d=\${$#}"
    want=$(sed -n "s/^run $c $sd $veh .*digest=\([0-9a-f]*\).*/\1/p" equiv-host.txt)
    if [ -n "$want" ] && [ "$want" = "$d" ]; then
        same=$((same + 1))
    else
        bad "$c $sd $veh: digest $d, the host build's ${want:-missing}"
    fi
done < s06-out.txt
n_want=0
for s in $SEEDS; do n_want=$((n_want + 4)); done
[ "$runs" -eq "$n_want" ] && [ "$same" -eq "$runs" ] && ok "$same of $n_want runs bit for bit as the host build's" ||
    bad "$same of $runs runs as the host build's ($n_want expected)"

# no publication while dead; the first after the restart on the grid; one restart per kill
nk=0
kj=0
kprev=""
while read -r hash kw c sd veh rest; do
    [ "$hash" = "#" ] && [ "$kw" = "kill" ] || continue
    case "$veh" in *:) ;; *) continue ;; esac
    case "$rest" in *"publications while dead"*) ;; *) continue ;; esac   # not foresight's modes line
    nk=$((nk + 1))
    veh=${veh%:}
    if [ "$c $sd" != "$kprev" ]; then
        kprev="$c $sd"
        kj=$((kj + 1))
    fi
    inc=$(echo "$rest" | sed -n 's/.*; incarnation \([0-9]*\);.*/\1/p')
    if [ -n "$inc" ] && [ "$inc" -eq $((kj + 1)) ]; then
        ok "$sd $veh: incarnation $inc in the batch's kill scenario $kj (one restart per kill)"
    else
        bad "$sd $veh: incarnation ${inc:-missing} in the batch's kill scenario $kj, not $((kj + 1)) (one restart per kill)"
    fi
    dead=$(echo "$rest" | sed -n 's/.*publications while dead \([0-9-]*\);.*/\1/p')
    ft=$(echo "$rest" | sed -n 's/.*after the restart at tick \([0-9-]*\),.*/\1/p')
    tobs=$(echo "$rest" | sed -n 's/.*, t_obs \([^ ]*\) (.*/\1/p')
    grid=$(echo "$rest" | sed -n 's/.*restart time: \([^)]*\)).*/\1/p')
    [ "$dead" = "0" ] && ok "$sd $veh: nothing published while dead" || bad "$sd $veh: $dead publications while dead"
    if [ "$ft" = "-1" ]; then
        ok "$sd $veh: its run ended before the AI's first cycle after the restart"
    elif [ "$tobs" = "$grid" ]; then
        ok "$sd $veh: first publication after the restart from the cycle at $grid (the grid's first point at or after the restart time)"
    else
        bad "$sd $veh: first publication after the restart from t_obs $tobs, not the grid's $grid"
    fi
done < s06-out.txt
[ "$nk" -eq "$n_want" ] && ok "$nk kill lines" || bad "$nk kill lines of $n_want"

# one restart per kill, counting every process the AI had: its start lines before its end line
nkill=0
for s in $SEEDS; do
    case "$s" in kill:*) nkill=$((nkill + 1)) ;; esac
done
for v in 0 1 2 3; do
    # each of these lines is one write (fs_ai.c), which this check expects to find whole, but it may follow part of a line another process
    # was writing in pieces at the same moment (without the policy every process says so on starting): they are
    # looked for anywhere in a line, in the order written
    set -- $(awk -v v="$v" '{
            line = $0
            while ((i = index(line, "fs_ai " v ": ")) > 0) {
                line = substr(line, i + length("fs_ai " v ": "))
                if (index(line, "started (pid ") == 1) { if (ends) after++; else n++ }
                else if (index(line, "ends: the batch is over") == 1) ends++
            }
        } END { print n + 0, ends + 0, after + 0 }' s06-out.txt.slm.log 2>/dev/null)
    ns=${1:-0}
    ne=${2:-0}
    na=${3:-0}
    if [ "$ns" -eq $((nkill + 1)) ]; then
        ok "vehicle $v's AI: $ns processes started before the batch was over (its start lines in the batch's log) for $nkill kill scenarios: one restart per kill, counting any process that ended before it reached its object"
    else
        bad "vehicle $v's AI: $ns processes started before the batch was over (its start lines in the batch's log), not $((nkill + 1)) for $nkill kill scenarios (one restart per kill)"
    fi
    [ "$ne" -eq 1 ] && ok "vehicle $v's AI ended once at the batch's end (its end line)" ||
        bad "vehicle $v's AI: $ne end lines at the batch's end, not 1"
    echo "  information: vehicle $v's AI: starts after the batch was over (fs_slm, with each AI's repair setting restart, was still running): $na"
done

# in every tick, the publications the timing releases
nt=0
while read -r hash kw c sd veh rest; do
    [ "$hash" = "#" ] && [ "$kw" = "timing" ] || continue
    nt=$((nt + 1))
    # rest: ticks whose publications are not the timing's N
    off=${rest##* }
    if [ "$off" = "0" ]; then
        ok "$sd ${veh%:}: in every tick the AI published the commands its timing releases"
    else
        bad "$sd ${veh%:}: $off ticks whose publications are not the timing's"
    fi
done < s06-out.txt
[ "$nt" -eq "$n_want" ] && ok "$nt timing lines" || bad "$nt timing lines of $n_want"
finish
