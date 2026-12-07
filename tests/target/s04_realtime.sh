#!/bin/sh
# S4 (PLAN.md 9.2, 2.3, 4.3, 4.4, 6.7, 8 M4, decision 23): real-time mode. fs_sim -R -K with the AIs, the loops and
# fs_fault under this project's own slm (fs_slm, never the system's), as S6 runs them in step mode (lib.sh
# rt_run_slm): every process on its own timer, nobody waiting for anybody inside a run. At least 600 s of
# simulated driving from the equivalence set (the default list: 103 scenarios, 617.4 s, the sum of each
# scenario's longest vehicle run in the host build, which S4 prints), among them the demo's five seeds and kill
# scenarios (fs_fault's own timer, the restart fs_slm is configured for). It checks:
#  - fs_sim ends normally, prints the label of the measurements first and the batch's number, and every
#    scenario asked has its four result lines, a real-time line per vehicle in the expected shape, a line saying
#    how many late records did not fit (which must be none: the object has room for every publication a run can
#    have) and a verdict line: nothing is left silent;
#  - counts of different processes agree: the loop ran at least every tick whose command fs_sim found in time
#    (loop ran >= ticks - missed) and no more ticks than fs_sim wrote frames (ran + skipped <= ticks); every
#    tick the loop skipped is one fs_sim missed (missed >= skipped); the AI published at least what the loop
#    adopted or skipped (commands and reflexes); in each kill scenario fs_fault killed the AIs and each AI is
#    in its next incarnation (one more per kill of the batch, none otherwise: an AI that ended by itself fails);
#  - fs_sim's output is consistent: the late records are as many as the late adoptions, per kind; each reflex
#    expected and adopted neither at release nor late is described ("# unadopted", decision 23); the missed
#    ticks listed (the first 16, and "and N more") add up to the count; fs_sim's late ticks in the run are the
#    largest of its vehicles' (each counts the late ticks while its run went on);
#  - the phases and the placement (PLAN.md 2.1, 2.3, decision 33), from the processes' own records (nothing is
#    asked of the system). Per scenario an arm line: the timers as each process armed them, in ns: each loop's
#    first pulse from T0 and its period (its tick k at T0 + (k + 1) ms: 1000000 and 1000000), the least and the
#    most of each AI's slots from their tick (its work of tick k at T0 + k ms: 0 and 0) and, in a kill scenario,
#    fs_fault's kill from the kill's tick (-100000, and no stall's end); any other value, or no line, fails S4. Per
#    scenario a placement line: fs_sim, each loop and each AI's main thread ran on the run's CPU only and say they
#    were placed there (a loop that ran ticks and an AI that ran cycles must have recorded a CPU; foresight's line
#    must give its fit), and foresight's fit threads were made before its main thread was placed; over the batch
#    foresight's fit ran on some CPU other than the run's (it is not placed there). Any of these not so fails S4.
#    Per vehicle run a phase line, information only (not part of "clean"): the loop's ticks done at an earlier
#    pulse than their own (its tick k at its n-th pulse, n <= k: it found fs_sim's frame k already written then,
#    which can happen only after a skip, so with none skipped it fails S4), and the AI's cycles that found, in their
#    slot, the frame of their tick or the loop's command of the tick before not yet written (each tried again at the
#    next slot); their sums over the batch are printed;
#  - each vehicle run is judged on its own counts (fs_sim's clean condition, re-derived here from the printed
#    numbers): clean when no tick was missed or skipped, fs_sim began no tick after the next tick's time, every
#    publication the build's AI makes by the vehicle's last tick (fs_sim's count from the AI's timing and the
#    kill, fs_sched.h: "expected") was published and adopted, each in its release tick (none late, skipped,
#    rejected, never published or left unadopted), no AI cycle was missed or ran on a stale schedule, a
#    restarted AI was ready by its first cycle's slot (PLAN.md 4.3), and nothing an AI had computed before its
#    death was adopted. fs_sim's verdict per scenario must name exactly the vehicles that are not clean;
#  - every clean vehicle run, whatever the other vehicles of its scenario did, is bit for bit the host build's
#    (equiv-host.txt, from make equiv-host, which gives the reference's outcome in all 1,204 runs: E2): its
#    commands at every tick and its final state (PLAN.md 2.4's last sentence);
#  - the clean runs cover what the real-time code does differently: at least one clean run of each class asked,
#    and of each vehicle at least one clean run of a kill scenario that goes on past its AI's restart. If one is
#    missing, S4 fails and says what was not shown;
#  - the runs that are not clean are listed with every count that is not as it should be, and are not judged
#    against the reference; whether their digest happens to be the host build's anyway is printed as information.
# Nothing here is timed: the counts are what the processes saw; the M1 and M2 samples (S4_MEASURE=1) are written
# for scripts/run_m4.sh and not read here. S4 passes only if it reaches its verdict (it runs itself as a child
# and requires the child's "S4 PASS" line; an EXIT guard; the checks' program must reach its last line).
#
# S4_SEEDS: the scenarios (default: the list below; with another list the 600 s are not required). S4_MEASURE=1:
# the loops record M1 and M2 and fs_sim its own work per tick, each into a directory of its own user only
# (S4_MDIR/loop, S4_MDIR/sim; S4_MDIR default /tmp/fs-m4), made afresh here (S4 runs as root).
# S4 runs itself as a child and passes only if the child ends with status 0 and its last line is "S4 PASS": a
# shell that stops early, whatever its status, can then never make S4
# pass. This outer part does nothing else.
if [ "${S4_INNER:-0}" != 1 ]; then
    S4_INNER=1 sh "$0" "$@" > s04-transcript.txt 2>&1
    s4_rc=$?
    cat s04-transcript.txt
    s4_last=$(tail -n 1 s04-transcript.txt)
    [ "$s4_rc" -eq 0 ] && [ "$s4_last" = "S4 PASS" ] && exit 0
    if [ "$s4_rc" -eq 0 ]; then
        echo "  FAIL: S4 ended with status 0 without its verdict (last line: $s4_last)"
        echo "S4 FAIL"
    fi
    exit 1
fi
FS_TEST_LIMIT=${FS_TEST_LIMIT:-1800}
. ./lib.sh
# S4 passes only through its last line: any other end (a shell error, an early exit with status 0) is a FAIL
s4_verdict=0
s4_guard() {
    s4_st=$?
    if [ "$s4_verdict" != 1 ]; then
        echo "  FAIL: S4 ended before its verdict (status $s4_st)"
        echo "S4 FAIL"
        exit 1
    fi
}
trap s4_guard EXIT
echo "== S4: real-time mode =="
DEFAULT_SEEDS="child:3000000 child:3000001 child:3000002 child:3000003 child:3000004 child:3000005 child:3000006
child:3000007 child:3000008 child:3000009 child:3000010 child:3000011 child:3000012 child:3000013 child:3000161
child:3000014 child:3000015 child:3000016 child:3000017
object:3010000 object:3010001 object:3010002 object:3010003 object:3010004 object:3010005 object:3010006
object:3010007 object:3010008 object:3010009 object:3010010 object:3010011 object:3010012 object:3010013
object:3010014 object:3010015 object:3010016 object:3010017
benign:3060000 benign:3060001 benign:3060002 benign:3060003 benign:3060004 benign:3060005 benign:3060006
benign:3060007 benign:3060008 benign:3060009 benign:3060010 benign:3060011 benign:3060012 benign:3060013
kill:3050000 kill:3050001 kill:3050002 kill:3050003 kill:3050004 kill:3050005 kill:3050006 kill:3050007
kill:3050008 kill:3050009 kill:3050010 kill:3050011 kill:3050012 kill:3050013 kill:3050014 kill:3050015
kill:3050016 kill:3050017 kill:3050018 kill:3050019 kill:3050031
ooc:3040000 ooc:3040001 ooc:3040002 ooc:3040003 ooc:3040004 ooc:3040005 ooc:3040006 ooc:3040007
ooc:3040008 ooc:3040009 ooc:3040010 ooc:3040011 ooc:3040012
slip:3020000 slip:3020001 slip:3020002 slip:3020003 slip:3020004 slip:3020005 slip:3020006 slip:3020007 slip:3020008
gust:3030000 gust:3030001 gust:3030002 gust:3030003 gust:3030004 gust:3030005 gust:3030006 gust:3030007 gust:3030008"
SEEDS=${S4_SEEDS:-$DEFAULT_SEEDS}
LABEL="# Measured on QNX 8.0 under QEMU, on a Windows laptop under WSL 2. Not representative of hardware."
VEHICLES="normal brake-lane brake-ttc-hand foresight"
# the shape of a vehicle's real-time line after "VEH: ", its numbers replaced by N and its semicolons dropped
SHAPE="missed ticks N loop skipped N commands expected N published N adopted N at-release N late N skipped N unadopted N after-end N never-published N cycles N missed N stale N dead N ticks N loop ran N sim late N restart late N"
SHAPE_RX="reflexes published N adopted N at-release N late N rejected N skipped N unadopted N after-end N never-published N"
# the phase line after "VEH: " (numbers as N)
SHAPE_PH="loop ticks done at an earlier pulse than their own N; AI cycles that found their frame not yet written N, the loop's command of the tick before not yet written N"
# the timers as armed (PLAN.md 2.3), in ns: each loop's first pulse from T0 and period, each AI's least and most slot
# from its tick, fs_fault's kill from the kill's tick (and the stall's end from its tick; "none" if not armed)
ARM_LOOP="1000000 1000000"
ARM_AI="0 0"
ARM_KILL="-100000 none"
[ -f equiv-host.txt ] || { bad "equiv-host.txt (the host build's digests) is not on the target"; finish; }

RT_LOOP_OPTS=
RT_SIM_OPTS=
if [ "${S4_MEASURE:-0}" = 1 ]; then
    MDIR=${S4_MDIR:-/tmp/fs-m4}
    # one directory per writer, made afresh: the loops' (fs_loop, uid 982) and fs_sim's (uid 981), each 0755 and
    # writable by its own user only; the files in them are made new by their writer (O_EXCL, no link followed)
    mkdir -p "$MDIR" && chown 0:0 "$MDIR" && chmod 0755 "$MDIR" &&
        rm -rf "$MDIR/loop" "$MDIR/sim" "$MDIR"/m4-v0.txt "$MDIR"/m4-v1.txt "$MDIR"/m4-v2.txt "$MDIR"/m4-v3.txt "$MDIR"/m4-sim.txt &&
        mkdir "$MDIR/loop" "$MDIR/sim" && chown 982:982 "$MDIR/loop" && chown 981:981 "$MDIR/sim" &&
        chmod 0755 "$MDIR/loop" "$MDIR/sim" || { bad "cannot make $MDIR/loop and $MDIR/sim for the samples"; finish; }
    RT_LOOP_OPTS="-M $MDIR/loop"
    RT_SIM_OPTS="-M $MDIR/sim"
    echo "M1 and M2 samples: fs_loop $RT_LOOP_OPTS; fs_sim's own work per tick: fs_sim $RT_SIM_OPTS"
fi
STEP_LIMIT=${STEP_LIMIT:-$(((FS_TEST_LIMIT - 60) * 10))}
rt_run_slm s04-out.txt 0123 $SEEDS
rc=$?
echo "-- fs_sim's label, batch, per-vehicle counts, kills and verdicts (the late records and missed ticks: s04-out.txt)"
grep -E '^# (Measured|realtime|realtime-batch|realtime-kill|realtime-start|realtime-sim|realtime-place|realtime-arm) ' s04-out.txt
echo "--"
[ "$rc" -eq 0 ] && ok "fs_sim ended normally" || bad "fs_sim ended with status $rc"
[ "$(sed -n 1p s04-out.txt)" = "$LABEL" ] && ok "fs_sim's first line is the label" ||
    bad "fs_sim's first line is not the label: $(sed -n 1p s04-out.txt)"
grep -q '^# realtime-batch [0-9][0-9]*$' s04-out.txt || bad "no batch number from fs_sim"
# Every check of the runs is made by one awk program over equiv-host.txt and s04-out.txt: the shell holds no
# copy of the output and runs no loop over the runs.
# The program's last line is S4-CHECKS-DONE; without it, or with any status but 0, S4 fails.
cat > s04-check.awk <<'AWK'
function fail(m) { print "  FAIL: " m; nfail++ }
function okm(m) { print "  ok:   " m }
function rest_of(line) { return substr(line, index(line, ": ") + 2) }
function key3(a, b, c) { return a " " b " " c }
# a number written as 0x... (the CPU masks), without awk's own reading of hexadecimal
function hexn(h,   i, n, d) {
    h = tolower(h); sub(/^0x/, "", h); n = 0
    for (i = 1; i <= length(h); i++) {
        d = index("0123456789abcdef", substr(h, i, 1)) - 1
        if (d < 0) return -1
        n = n * 16 + d
    }
    return n
}
function pow2(c,   p, i) { p = 1; for (i = 0; i < c; i++) p *= 2; return p }
BEGIN {
    nseed = split(seeds, SD, " ")
    nveh = split(vehicles, VN, " ")
}
FILENAME == hostfile {
    if ($1 == "run") {
        hk = key3($2, $3, $4)
        for (i = 5; i <= NF; i++) {
            if (substr($i, 1, 7) == "digest=") want[hk] = substr($i, 8)
            else if (substr($i, 1, 6) == "t_end=") {
                te = substr($i, 7)
                sub(/\/.*/, "", te)
                n = split(te, tp, ".")
                ms = tp[1] * 1000 + (n > 1 ? substr(tp[2] "000", 1, 3) + 0 : 0)
                if (ms > longest[$2 " " $3]) longest[$2 " " $3] = ms
            }
        }
    }
    next
}
{
    if (substr($0, 1, 1) != "#") {
        if (NF >= 3) {
            nres[$1 " " $2]++
            dig[key3($1, $2, $3)] = $NF
        }
        next
    }
    if ($2 == "realtime" && $4 !~ /:$/ && $5 ~ /:$/) {
        rtl[key3($3, $4, substr($5, 1, length($5) - 1))] = rest_of($0)
    } else if ($2 == "realtime" && $4 ~ /:$/) {
        verd[$3 " " substr($4, 1, length($4) - 1)] = rest_of($0)
    } else if ($2 == "realtime-sim") {
        siml[$3 " " substr($4, 1, length($4) - 1)] = rest_of($0)
    } else if ($2 == "realtime-kill") {
        killl[$3 " " substr($4, 1, length($4) - 1)] = rest_of($0)
    } else if ($2 == "realtime-phase") {
        phl[key3($3, $4, substr($5, 1, length($5) - 1))] = rest_of($0)
    } else if ($2 == "realtime-place") {
        plc[$3 " " substr($4, 1, length($4) - 1)] = rest_of($0)
    } else if ($2 == "realtime-arm") {
        arml[$3 " " substr($4, 1, length($4) - 1)] = rest_of($0)
    } else if ($2 == "late-more") {
        morel[key3($3, $4, substr($5, 1, length($5) - 1))] = rest_of($0)
    } else if ($2 == "late") {
        if ($6 == "command:") nlc[key3($3, $4, $5)]++
        else if ($6 == "reflex:") nlr[key3($3, $4, $5)]++
    } else if ($2 == "unadopted") {
        if ($6 == "reflex:") nun[key3($3, $4, $5)]++
    } else if ($2 == "missed") {
        mk = key3($3, $4, substr($5, 1, length($5) - 1))
        nl = NF - 6
        if ($(NF - 2) == "and" && $NF == "more") nl = NF - 9 + $(NF - 1)
        missl[mk] = nl
    }
    if ($2 == "realtime-kill") { nkills++; killno[$3 " " substr($4, 1, length($4) - 1)] = nkills }
}
END {
    total = 0
    ncls = 0
    for (i = 1; i <= nseed; i++) {
        c = SD[i]; sub(/:.*/, "", c)
        sd = SD[i]; sub(/^[^:]*:/, "", sd)
        if (!((c " " sd) in longest)) fail(c " " sd ": not in equiv-host.txt")
        else total += longest[c " " sd]
        if (!(c in seencls)) { seencls[c] = 1; ncls++; CL[ncls] = c }
        if (c == "kill") haskill = 1
    }
    printf "scenarios asked: %d, simulated driving %d.%d s (each scenario's longest vehicle run)\n", nseed,
        int(total / 1000), int((total % 1000) / 100)
    if (deflist == 1) {
        if (total >= 600000) okm("at least 600 s of simulated driving (PLAN.md 9.2)")
        else fail("only " total " ms of simulated driving in the default list, PLAN.md 9.2 asks for 10 minutes")
    }
    n_runs = 0; runs_judged = 0; runs_same = 0; nunclean = 0
    for (i = 1; i <= nseed; i++) {
        c = SD[i]; sub(/:.*/, "", c)
        sd = SD[i]; sub(/^[^:]*:/, "", sd)
        sk = c " " sd
        if (nres[sk] + 0 != 4) fail(c " " sd ": " (nres[sk] + 0) " result lines of 4")
        SLrun = ""
        if ((sk in siml) && siml[sk] ~ /^ticks [0-9]+, begun after their next tick.s time [0-9]+$/) {
            n = split(siml[sk], w, " "); SLrun = w[n]
        } else fail(c " " sd ": no line with fs_sim's own late ticks")
        haskt = 0
        if (c == "kill") {
            kl = killl[sk]
            if (!(sk in killl) || substr(kl, 1, 18) != "killed by fs_fault") fail(c " " sd ": no line saying that fs_fault killed the AIs")
            else if (match(kl, /\(tick -?[0-9]+ -?[0-9]+ -?[0-9]+ -?[0-9]+\)$/)) {
                split(substr(kl, RSTART + 6, RLENGTH - 7), kt, " ")
                haskt = 1
            } else fail(c " " sd ": the kill line does not give the restarted AIs' first ticks: " kl)
            # the batch's AIs start in incarnation 1 and S4 expects each kill to start them once more: the n-th kill line of the
            # output gives n + 1 for each AI (an AI that ended otherwise and was started again under fs_slm, repair setting restart, is one more)
            if ((sk in killl) && match(kl, /incarnations [0-9]+\/[0-9]+\/[0-9]+\/[0-9]+/)) {
                split(substr(kl, RSTART + 13, RLENGTH - 13), inc, "/")
                for (q = 1; q <= 4; q++)
                    if (inc[q] + 0 != killno[sk] + 1)
                        fail(c " " sd ": incarnations " substr(kl, RSTART + 13, RLENGTH - 13) " after the batch's kill " killno[sk] ", " (killno[sk] + 1) " each expected")
            } else if (sk in killl) fail(c " " sd ": the kill line gives no incarnations: " kl)
        }
        # the timers as armed (PLAN.md 2.3), in ns: loops VEH FIRST PERIOD ...; AIs VEH LEAST MOST ...; fs_fault KILL END
        if (!(sk in arml)) fail(c " " sd ": no arm line")
        else {
            okarm = split(arml[sk], ap, "; ") == 3
            if (okarm) {
                nw = split(ap[1], aw, " ")
                okarm = aw[1] == "loops" && nw == 1 + 3 * nveh
                for (v = 1; okarm && v <= nveh; v++) {
                    if (aw[3 * v - 1] != VN[v]) okarm = 0
                    else if (aw[3 * v] " " aw[3 * v + 1] != arm_loop)
                        fail(c " " sd ": the loop of " VN[v] " armed its first pulse for T0 + " aw[3 * v] " ns, period " aw[3 * v + 1] " ns (" arm_loop " expected)")
                }
            }
            if (okarm) {
                nw = split(ap[2], aw, " ")
                okarm = aw[1] == "AIs" && nw == 1 + 3 * nveh
                for (v = 1; okarm && v <= nveh; v++) {
                    if (aw[3 * v - 1] != VN[v]) okarm = 0
                    else if (aw[3 * v] " " aw[3 * v + 1] != arm_ai)
                        fail(c " " sd ": the AI of " VN[v] " armed its slots at " aw[3 * v] " to " aw[3 * v + 1] " ns from their tick (" arm_ai " expected)")
                }
            }
            if (okarm) {
                nw = split(ap[3], aw, " ")
                okarm = aw[1] == "fs_fault" && nw == 3
                wk = (c == "kill") ? arm_kill : "none none"
                if (okarm && aw[2] " " aw[3] != wk)
                    fail(c " " sd ": fs_fault armed its kill at " aw[2] " ns and the stall's end at " aw[3] " ns from their tick (" wk " expected)")
            }
            if (!okarm) fail(c " " sd ": the arm line cannot be read: " arml[sk])
        }
        # the placement (PLAN.md 2.1): cpu C; fs_sim M; loops VEH M placed P ...; AIs' main threads VEH M placed P
        # ...; foresight's fit M, its threads made before the main thread was placed F
        cpu = -1
        split("", lvm); split("", avm)
        if (!(sk in plc)) fail(c " " sd ": no placement line")
        else {
            np = split(plc[sk], pw, " ")
            if (pw[1] != "cpu" || pw[2] !~ /^[0-9]+;$/ || pw[3] != "fs_sim" || pw[5] != "loops")
                fail(c " " sd ": the placement line cannot be read: " plc[sk])
            else {
                cpu = substr(pw[2], 1, length(pw[2]) - 1) + 0
                m = pw[4]; sub(/;$/, "", m)
                if (hexn(m) != pow2(cpu)) fail(c " " sd ": fs_sim ran on CPUs " m ", not on CPU " cpu " only")
                part = ""; nl = 0; na = 0; fitpart = 0
                for (q = 5; q <= np; q++) {
                    if (pw[q] == "loops") { part = "loop"; continue }
                    if (pw[q] == "AIs'") { part = "ai"; q += 2; continue }
                    if (pw[q] == "foresight's" && pw[q + 1] == "fit") {
                        fitpart = 1
                        fm = pw[q + 2]; sub(/,$/, "", fm)
                        fmask = hexn(fm)
                        if (fmask > 0) { fitseen = 1; if (fmask != pow2(cpu)) fitother = 1 }
                        if (pw[np] != "1") fail(c " " sd ": foresight's fit threads were not all made before its main thread was placed (" pw[np] ")")
                        break
                    }
                    if (part != "" && q + 3 <= np && pw[q + 2] == "placed") {
                        vm = hexn(pw[q + 1]); pl = pw[q + 3]; sub(/;$/, "", pl)
                        who = (part == "loop" ? "the loop of " : "the AI's main thread of ") pw[q]
                        if (pl + 0 != cpu || pl !~ /^[0-9]+$/) fail(c " " sd ": " who " placed on " pl ", not on CPU " cpu)
                        if (vm != 0 && vm != pow2(cpu)) fail(c " " sd ": " who " ran on CPUs " pw[q + 1] ", not on CPU " cpu " only")
                        # 0: it recorded no CPU, allowed only where it ran nothing (checked with its counts below)
                        if (part == "loop") { nl++; lvm[pw[q]] = vm } else { na++; avm[pw[q]] = vm }
                        q += 3
                    }
                }
                if (nl != nveh || na != nveh) fail(c " " sd ": the placement line names " nl " loops and " na " AIs of " nveh ": " plc[sk])
                for (v = 1; v <= nveh; v++)
                    if (VN[v] == "foresight" && !fitpart) fail(c " " sd ": foresight runs, but the placement line gives no CPU of its fit: " plc[sk])
            }
        }
        derived = ""
        maxSL = -1
        for (v = 1; v <= nveh; v++) {
            veh = VN[v]
            k = key3(c, sd, veh)
            n_runs++
            if (!(k in rtl)) { fail(k ": no real-time line"); derived = derived " " veh; continue }
            r = rtl[k]
            gsub(/;/, "", r)
            sh = r
            gsub(/[0-9]+/, "N", sh)
            wsh = shape
            if (veh == "foresight") wsh = shape " " shape_rx
            if (sh != wsh) { fail(k ": the real-time line cannot be read: " rtl[k]); derived = derived " " veh; continue }
            split(r, t, " ")
            M = t[3] + 0; S = t[6] + 0; N = t[9] + 0; cP = t[11] + 0; cA = t[13] + 0; cR = t[15] + 0; cL = t[17] + 0
            cK = t[19] + 0; cU = t[21] + 0; cE = t[23] + 0; cQ = t[25] + 0; X = t[29] + 0; Y = t[31] + 0; D = t[33] + 0
            T = t[35] + 0; LR = t[38] + 0; SL = t[41] + 0; RL = t[44] + 0
            if (SL > maxSL) maxSL = SL
            rP = 0; rA = 0; rR = 0; rL = 0; rJ = 0; rK = 0; rU = 0; rE = 0; rQ = 0; rN = 0
            if (veh == "foresight") {
                rP = t[47] + 0; rA = t[49] + 0; rR = t[51] + 0; rL = t[53] + 0; rJ = t[55] + 0; rK = t[57] + 0
                rU = t[59] + 0; rE = t[61] + 0; rQ = t[63] + 0; rN = N
            }
            # a loop that ran ticks and an AI that ran cycles recorded the CPUs they ran on (the placement line)
            if ((veh in lvm) && LR > 0 && lvm[veh] == 0) fail(k ": the loop ran " LR " ticks but recorded no CPU (0x0)")
            if ((veh in avm) && t[27] + 0 > 0 && avm[veh] == 0) fail(k ": the AI ran " (t[27] + 0) " cycles but its main thread recorded no CPU (0x0)")
            # the slot's order (PLAN.md 2.3), as the loop and the AI saw it: information, not part of "clean"
            E = -1; W1 = -1; W2 = -1
            if (!(k in phl)) fail(k ": no phase line")
            else {
                ph = phl[k]; gsub(/[0-9]+/, "N", ph)
                if (ph != shape_ph) fail(k ": the phase line cannot be read: " phl[k])
                else {
                    # its three numbers, in order
                    ph = phl[k]; gsub(/[;,]/, "", ph); npt = split(ph, pt, " "); nn = 0
                    for (q = 1; q <= npt; q++) if (pt[q] ~ /^[0-9]+$/) PN[++nn] = pt[q] + 0
                    E = PN[1]; W1 = PN[2]; W2 = PN[3]
                    sE += E; sW1 += W1; sW2 += W2; nE += (E > 0); nW1 += (W1 > 0); nW2 += (W2 > 0)
                }
            }
            more = (k in morel) ? morel[k] : "no"
            if (more != "0") fail(k ": " more " late records that did not fit (late-more): every late adoption must be described")
            if (E > 0 && S == 0) fail(k ": the loop says it did " E " ticks at an earlier pulse than their own, but it skipped none (impossible)")
            if (LR < T - M) fail(k ": the loop ran " LR " ticks, but " (T - M) " of " T " commands came in time")
            if (LR + S > T) fail(k ": the loop ran " LR " ticks and skipped " S ", of " T " frames")
            if (M < S) fail(k ": the loop skipped " S " ticks, but fs_sim missed only " M " commands")
            if (cP < cA + cK) fail(k ": the AI published " cP " commands, the loop adopted " cA " and skipped " cK)
            if (rP < rA + rJ + rK) fail(k ": the AI published " rP " reflexes, the loop adopted " rA ", rejected " rJ ", skipped " rK)
            if (nlc[k] + 0 != cL) fail(k ": " (nlc[k] + 0) " late command records, for " cL " late commands")
            if (nlr[k] + 0 != rL) fail(k ": " (nlr[k] + 0) " late reflex records, for " rL " late reflexes")
            # every reflex the build's AI makes and the loop adopted neither in its release tick nor late is described
            if (veh == "foresight" && nun[k] + 0 < rN - rR - rL)
                fail(k ": " (nun[k] + 0) " reflexes described as not adopted, for " rN " expected, " rR " adopted in their release tick, " rL " late")
            if (SLrun == "" || SL > SLrun + 0) fail(k ": fs_sim late " SL " in the vehicle's line, " (SLrun == "" ? "none" : SLrun) " in the run's")
            if (M > 0 && !(k in missl)) fail(k ": " M " missed ticks, not listed")
            else if ((k in missl) && missl[k] != M) fail(k ": " missl[k] " missed ticks listed and counted in the missed line, " M " in the real-time line")
            why = ""
            if (M != 0) why = why " missed " M ","
            if (S != 0) why = why " loop skipped " S ","
            if (SL != 0) why = why " fs_sim late " SL ","
            if (cA != N) why = why " commands expected " N " adopted " cA ","
            if (cL != 0) why = why " commands late " cL ","
            if (cK != 0) why = why " commands skipped " cK ","
            if (cU != 0) why = why " commands unadopted " cU ","
            if (cQ != 0) why = why " commands never published " cQ ","
            if (X != 0) why = why " cycles missed " X ","
            if (Y != 0) why = why " stale " Y ","
            if (D != 0) why = why " dead " D ","
            if (RL != 0) why = why " restarted AI late,"
            if (more != "0") why = why " late-more " more ","
            if (rA != rN) why = why " reflexes expected " rN " adopted " rA ","
            if (rL != 0) why = why " reflexes late " rL ","
            if (rJ != 0) why = why " reflexes rejected " rJ ","
            if (rK != 0) why = why " reflexes skipped " rK ","
            if (rU != 0) why = why " reflexes unadopted " rU ","
            if (rQ != 0) why = why " reflexes never published " rQ ","
            d = (k in dig) ? dig[k] : ""
            wd = (k in want) ? want[k] : ""
            if (why == "") {
                runs_judged++
                if (wd != "" && wd == d) {
                    runs_same++
                    cov["class:" c " veh:" veh]++
                    cov["class:" c]++
                    if (haskt && kt[v] + 0 >= 0 && T > kt[v] + 0) cov["restart:" veh]++
                } else fail(k ": nothing missed or late, but digest " (d == "" ? "missing" : d) ", the host build's " (wd == "" ? "missing" : wd))
            } else {
                derived = derived " " veh
                sub(/,$/, "", why)
                nunclean++
                UL[nunclean] = "    " k ":" why "; digest (information only): " ((wd != "" && wd == d) ? "same" : "differs")
            }
        }
        # each late tick of fs_sim is one of the longest vehicle run's: the run's count is its vehicles' largest
        if (SLrun != "" && maxSL >= 0 && maxSL != SLrun + 0)
            fail(c " " sd ": fs_sim late " SLrun " in the run's line, but at most " maxSL " in its vehicles' lines")
        if (derived == "") {
            if (verd[sk] != "clean") fail(c " " sd ": every vehicle clean, but fs_sim's verdict is not 'clean'")
        } else if (verd[sk] != "not clean:" derived)
            fail(c " " sd ": not clean:" derived " by the counts, fs_sim says: " ((sk in verd) ? "# realtime " sk ": " verd[sk] : "nothing"))
    }
    if (nunclean == 0) print "-- vehicle runs with a missed tick or a late publication (counted, listed, not judged against the reference): none"
    else {
        print "-- vehicle runs with a missed tick or a late publication (counted, listed, not judged against the reference):"
        for (i = 1; i <= nunclean; i++) print UL[i]
    }
    print "-- the slot's order as the loop and the AI saw it (information, not part of \"clean\"): loop ticks done at an earlier pulse than their own " (sE + 0) " (in " (nE + 0) " vehicle runs); AI cycles that found their frame not yet written " (sW1 + 0) " (in " (nW1 + 0) "), the loop's command of the tick before not yet written " (sW2 + 0) " (in " (nW2 + 0) ")"
    if (runs_judged > 0 && runs_same == runs_judged)
        okm(runs_same " of " runs_judged " vehicle runs with nothing missed or late bit for bit as the host build's (" n_runs " vehicle runs)")
    else fail(runs_same " of " runs_judged " vehicle runs with nothing missed or late as the host build's (" n_runs " vehicle runs)")
    print "-- clean runs bit for bit as the host build's, per class and vehicle:"
    miss = ""
    for (i = 1; i <= ncls; i++) {
        l = "    " CL[i] ":"
        for (v = 1; v <= nveh; v++) l = l " " VN[v] " " (cov["class:" CL[i] " veh:" VN[v]] + 0)
        print l
        if (cov["class:" CL[i]] + 0 == 0) miss = miss " class " CL[i] ";"
    }
    if (haskill)
        for (v = 1; v <= nveh; v++)
            if (cov["restart:" VN[v]] + 0 == 0) miss = miss " " VN[v] " through an AI's restart;"
    # foresight's fit is not placed on the run's CPU: over the batch it ran on another CPU too
    if (fitseen != 1) fail("foresight's fit ran in no run (no CPU recorded for it)")
    else if (fitother != 1) fail("foresight's fit ran only on the run's CPU in every run: its threads look placed there")
    else okm("foresight's fit ran on a CPU other than the run's (its threads are not placed there)")
    if (miss == "") okm("the clean runs include every class asked and, for each vehicle, a run through an AI's restart")
    else { sub(/;$/, "", miss); fail("not shown in a clean run:" miss) }
    print "S4-CHECKS-DONE"
}
AWK
deflist=0
[ -z "${S4_SEEDS:-}" ] && deflist=1
awk -v seeds="$(echo $SEEDS)" -v vehicles="$VEHICLES" -v shape="$SHAPE" -v shape_rx="$SHAPE_RX" -v shape_ph="$SHAPE_PH" -v deflist=$deflist \
    -v arm_loop="$ARM_LOOP" -v arm_ai="$ARM_AI" -v arm_kill="$ARM_KILL" -v hostfile=equiv-host.txt -f s04-check.awk equiv-host.txt s04-out.txt > s04-check.txt 2>&1
arc=$?
cat s04-check.txt
[ "$arc" -eq 0 ] || bad "the checks of the runs (awk) ended with status $arc"
[ "$(tail -n 1 s04-check.txt)" = "S4-CHECKS-DONE" ] || bad "the checks of the runs did not reach their end"
grep -q '^  FAIL: ' s04-check.txt && fail=1
s4_verdict=1
finish
