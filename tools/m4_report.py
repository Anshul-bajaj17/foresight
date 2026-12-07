#!/usr/bin/env python3
"""M4 (PLAN.md 8, decision 23) from a real-time batch's lines, and M1 and M2 from the loops' raw samples.

    m4_report.py OUT [--cmp CMP] [--host EQUIV_HOST] [--sim m4-sim.txt] [--raw m4-v0.txt ...]

OUT: fs_sim -R's standard output (tests/target/s04_realtime.sh's s04-out.txt). CMP: fs_equiv --outcomes on OUT
(the reference's outcomes, PLAN.md 6.4 and 6.7). EQUIV_HOST: the host build's digests (make equiv-host). The raw
files: fs_loop -M's samples (one per vehicle); --sim: fs_sim -M's (its own work per tick).
Each vehicle run is judged on its own counts, with fs_sim's clean condition. Prints the report's body: every count fs_sim printed, summed; every
late reflex publication with what the loop did until it adopted it; the missed ticks; the late commands of the
other AIs; the timers as each process armed them, the slot's order as the loop and the AI saw it (information, not
part of "clean") and where fs_sim, the loops and the AIs ran, from their own records (PLAN.md 2.1, 2.3, decision
33); the outcomes against the reference, each difference with what explains
it or as unexplained; and, if there are samples, M1 and M2 as nearest-rank median, 99th and 99.9th percentiles and
maximum.

The clock's resolution (decision 35): fs_loop -M and fs_sim -M check it before measuring and write the result into
their samples files only. It is printed here (the M4 transcript, private). The check fails when clock_getres() gives
a resolution coarser than 100 ns, the precision M1 and M2 are reported to (0.1 us), when the smallest step seen
between two reads of the clock is coarser than that or none was seen (every step is taken to be at least the clock's unit; it
also includes the time between the two reads, so a slow read fails too, which only hides times), or when a samples
file has no result; then no time below 10 us is printed: each such statistic is given only as "below 10 us".

It computes nothing about the processes' timing beyond those statistics of the samples, and it states nothing
about the system's own software.
"""
import re
import sys
from collections import defaultdict

VEH = ["normal", "brake-lane", "brake-ttc-hand", "foresight"]
LABEL = "Measured on QNX 8.0 under QEMU, on a Windows laptop under WSL 2. Not representative of hardware."

RT = re.compile(r"^# realtime (\S+) (\d+) (\S+): (.*)$")
LATE = re.compile(r"^# late (\S+) (\d+) (\S+) (reflex|command): release tick (-?\d+) adopted (-?\d+); modes 0/1/2/3/5 "
                  r"(\d+)/(\d+)/(\d+)/(\d+)/(\d+); AI late (\d+); reflex valid (\d+); loop not run (\d+)$")
LATE_MORE = re.compile(r"^# late-more (\S+) (\d+) (\S+): (\d+)$")
UNADOPTED = re.compile(r"^# unadopted (\S+) (\d+) (\S+) reflex: release tick (-?\d+) until (-?\d+) \(([^)]*)\); modes 0/1/2/3/5 "
                       r"(\d+)/(\d+)/(\d+)/(\d+)/(\d+); AI late (\d+); reflex valid (\d+); loop not run (\d+)$")
MISSED = re.compile(r"^# missed (\S+) (\d+) (\S+): ticks (.*)$")
VERDICT = re.compile(r"^# realtime (\S+) (\d+): (clean|not clean)(.*)$")
KILL = re.compile(r"^# realtime-kill (\S+) (\d+): (killed|stopped) by fs_fault at tick (\d+) \(begun after the AIs' slot "
                  r"of that tick: (yes|no)\)")
SIMLATE = re.compile(r"^# realtime-sim (\S+) (\d+): ticks (\d+), begun after their next tick's time (\d+)$")
BATCH = re.compile(r"^# realtime-batch (\d+)$")
START = re.compile(r"^# realtime-start (\S+) (\d+):")
PHASE = re.compile(r"^# realtime-phase (\S+) (\d+) (\S+): loop ticks done at an earlier pulse than their own (\d+); AI cycles "
                   r"that found their frame not yet written (\d+), the loop's command of the tick before not yet written (\d+)$")
ARM = re.compile(r"^# realtime-arm (\S+) (\d+): loops ((?:\S+ -?\d+ -?\d+ ?)+); AIs ((?:\S+ (?:-?\d+|none) (?:-?\d+|none) ?)+); "
                 r"fs_fault (-?\d+|none) (-?\d+|none)$")
# the timers as designed (PLAN.md 2.3), in ns: the loop's first pulse from T0 and its period, the AI's slot from its
# tick (least and most), fs_fault's kill from the kill's tick (and the stall's end from its tick)
ARM_LOOP, ARM_AI, ARM_KILL = ("1000000", "1000000"), ("0", "0"), "-100000"
PLACE = re.compile(r"^# realtime-place (\S+) (\d+): cpu (-?\d+); fs_sim (0x[0-9a-f]+); loops (.*); AIs' main threads (.*?)"
                   r"(?:; foresight's fit (0x[0-9a-f]+), its threads made before the main thread was placed (\d+))?$")
CLOCK = re.compile(r"^# clock resolution \(decision 35, private\): clock_getres (-?\d+) ns, smallest step seen (-?\d+) ns; (.*)$")


def clock_ok(r):
    """decision 35's check on a samples file's line (None: no line): clock_getres() and the smallest step seen between
    two reads both at least as fine as RES_MAX_NS, and a step seen at all (every step is taken to be at least the clock's unit)"""
    return r is not None and 0 <= r[0] <= RES_MAX_NS and 0 < r[1] <= RES_MAX_NS and r[2] == "ok"
RES_MAX_NS = 100           # shm.h FS_CLOCK_RES_MAX_NS: the precision M1 and M2 are reported to
FLOOR_NS = 10000           # with the check failed, no time below 10 us is printed (decision 35)


SHAPE = ("missed ticks N loop skipped N commands expected N published N adopted N at-release N late N skipped N "
         "unadopted N after-end N never-published N cycles N missed N stale N dead N ticks N loop ran N sim late N "
         "restart late N")
SHAPE_RX = " reflexes published N adopted N at-release N late N rejected N skipped N unadopted N after-end N never-published N"


def counts(rest):
    """the numbers of a real-time line, by name (None if the line is not in the expected shape)"""
    t = rest.replace(";", "").split()
    shape = re.sub(r"\d+", "N", " ".join(t))
    if shape not in (SHAPE, SHAPE + SHAPE_RX):
        return None
    g = lambda i: int(t[i])
    c = dict(M=g(2), S=g(5), N=g(8), cP=g(10), cA=g(12), cR=g(14), cL=g(16), cK=g(18), cU=g(20), cE=g(22), cQ=g(24),
             C=g(26), X=g(28), Y=g(30), D=g(32), T=g(34), LR=g(37), SL=g(40), RL=g(43))
    if len(t) > 44:
        c.update(rP=g(46), rA=g(48), rR=g(50), rL=g(52), rJ=g(54), rK=g(56), rU=g(58), rE=g(60), rQ=g(62))
    return c


def deviations(x, v, more):
    """what is not as it should be in a vehicle run, by fs_sim's clean condition ([] if the run is clean)"""
    d = []
    for key, name in (("M", "missed ticks"), ("S", "frames the loop never saw"), ("SL", "fs_sim's late ticks"),
                      ("cL", "late commands"), ("cK", "commands never seen"), ("cU", "commands left unadopted"),
                      ("cQ", "commands never published"), ("X", "cycles missed"), ("Y", "stale schedules"),
                      ("D", "adopted from before a kill"), ("RL", "restarted AI not ready in time")):
        if x[key]:
            d.append("%s %d" % (name, x[key]))
    if x["cA"] != x["N"]:
        d.append("commands expected %d adopted %d" % (x["N"], x["cA"]))
    if more:
        d.append("late records that did not fit %d" % more)
    if v == "foresight":
        for key, name in (("rL", "late reflexes"), ("rJ", "reflexes rejected"), ("rK", "reflexes never seen"),
                          ("rU", "reflexes left unadopted"), ("rQ", "reflexes never published")):
            if x.get(key, 0):
                d.append("%s %d" % (name, x[key]))
        if x.get("rA", 0) != x["N"]:
            d.append("reflexes expected %d adopted %d" % (x["N"], x.get("rA", 0)))
    return d


def rank(sorted_v, p):
    """nearest rank: the smallest value with at least p of the samples at or below it"""
    n = len(sorted_v)
    r = int(p * n)
    if r < p * n:
        r += 1
    return sorted_v[min(max(r, 1), n) - 1]


RES_OK = [True]            # the clock's resolution check passed in every samples file read (decision 35)


def stats(v):
    if not v:
        return "no samples"
    s = sorted(v)
    us = lambda x: ("%.1f us" % (x / 1000.0)) if RES_OK[0] or x >= FLOOR_NS else "below 10 us"
    return "%d samples; median %s, 99th %s, 99.9th %s, max %s" % (len(s), us(rank(s, 0.5)), us(rank(s, 0.99)),
                                                                   us(rank(s, 0.999)), us(s[-1]))


def read_raw(path):
    """fs_loop -M's file: M1 (ns, adopted) and M2 (ns, kind, at release)"""
    m1, m1a, m2 = [], [], defaultdict(list)
    m2rel = defaultdict(int)
    kept = None
    for line in open(path):
        p = line.split()
        if not p:
            continue
        if p[0] == "#":
            if CLOCK.match(line.rstrip("\n")):
                continue
            m = re.match(r"# m1 samples (\d+) \(not kept: (\d+)\); m2 samples (\d+) \(not kept: (\d+)\)", line)
            if m:
                kept = tuple(int(x) for x in m.groups())
            continue
        if p[0] in ("r", "t"):
            continue
        if p[0] == "m2":
            m2[p[2]].append(int(p[1]))
            m2rel[p[2]] += int(p[3])
            continue
        ns = int(p[0])
        m1.append(ns)
        if len(p) > 1 and p[1] != "0":
            m1a.append(ns)
    return m1, m1a, m2, m2rel, kept


def main(argv):
    out = argv[1]
    cmp_path = host_path = sim_path = None
    raws = []
    i = 2
    while i < len(argv):
        if argv[i] == "--cmp":
            cmp_path = argv[i + 1]
            i += 2
        elif argv[i] == "--sim":
            sim_path = argv[i + 1]
            i += 2
        elif argv[i] == "--host":
            host_path = argv[i + 1]
            i += 2
        elif argv[i] == "--raw":
            i += 1
            while i < len(argv) and not argv[i].startswith("--"):
                raws.append(argv[i])
                i += 1
        else:
            sys.exit("unknown argument " + argv[i])

    rt, lates, more, missed, verdict, kills, digests, late_start = {}, [], {}, {}, {}, {}, {}, set()
    simlate, batch, unread, unadopted = {}, None, [], []
    phase, place, arms = {}, {}, {}
    for line in open(out):
        line = line.rstrip("\n")
        m = PHASE.match(line)
        if m:
            phase[(m.group(1), m.group(2), m.group(3))] = tuple(int(x) for x in m.groups()[3:6])
            continue
        if line.startswith("# realtime-arm "):
            arms[(line.split()[2], line.split()[3].rstrip(":"))] = ARM.match(line)
            continue
        if line.startswith("# realtime-place "):
            place[(line.split()[2], line.split()[3].rstrip(":"))] = PLACE.match(line)
            continue
        m = UNADOPTED.match(line)
        if m:
            g = m.groups()
            unadopted.append(dict(cls=g[0], seed=g[1], r=int(g[3]), a=int(g[4]), until=g[5],
                                  modes=[int(x) for x in g[6:11]], ai_late=int(g[11]), valid=int(g[12]), not_run=int(g[13])))
            continue
        m = SIMLATE.match(line)
        if m:
            simlate[(m.group(1), m.group(2))] = (int(m.group(3)), int(m.group(4)))
            continue
        m = BATCH.match(line)
        if m:
            batch = m.group(1)
            continue
        m = VERDICT.match(line)
        if m:
            verdict[(m.group(1), m.group(2))] = m.group(3)
            continue
        m = RT.match(line)
        if m and m.group(3) in VEH:
            x = counts(m.group(4))
            if x is None:
                unread.append(line)
            else:
                rt[(m.group(1), m.group(2), m.group(3))] = x
            continue
        m = LATE.match(line)
        if m:
            g = m.groups()
            lates.append(dict(cls=g[0], seed=g[1], veh=g[2], kind=g[3], r=int(g[4]), a=int(g[5]),
                              modes=[int(x) for x in g[6:11]], ai_late=int(g[11]), valid=int(g[12]), not_run=int(g[13])))
            continue
        m = LATE_MORE.match(line)
        if m:
            more[(m.group(1), m.group(2), m.group(3))] = int(m.group(4))
            continue
        m = MISSED.match(line)
        if m:
            missed[(m.group(1), m.group(2), m.group(3))] = m.group(4)
            continue
        m = KILL.match(line)
        if m:
            kills[(m.group(1), m.group(2))] = (int(m.group(4)), m.group(5), m.group(3))
            continue
        if START.match(line):
            late_start.add(START.match(line).groups())
            continue
        p = line.split()
        if len(p) == 11 and not line.startswith("#") and p[2] in VEH:
            digests[(p[0], p[1], p[2])] = p[10]

    # the clock's resolution (decision 35): every samples file's own check, read before anything is printed
    clocks = []
    for path in raws + ([sim_path] if sim_path else []):
        r = None
        for line in open(path):
            m = CLOCK.match(line.rstrip("\n"))
            if m:
                r = (int(m.group(1)), int(m.group(2)), m.group(3))
                break
        clocks.append((path, r))
        if not clock_ok(r):
            RES_OK[0] = False

    print(LABEL)
    scen = sorted(verdict)
    clean = [k for k in scen if verdict[k] == "clean"]
    dev = {k: deviations(x, k[2], more.get(k, 0)) for k, x in rt.items()}
    vclean = [k for k in rt if not dev[k]]
    print("The batch%s: %d scenarios of the equivalence set, %d vehicle runs, in real-time mode (fs_sim -R -K under "
          "fs_slm); simulated %.1f s (fs_sim's ticks)." % (" " + batch if batch else "", len(scen), len(rt),
                                                          sum(t for t, l in simlate.values()) / 1000.0))
    print("Vehicle runs with nothing missed or late (\"clean\", each on its own counts): %d of %d; scenarios with "
          "every vehicle clean: %d of %d." % (len(vclean), len(rt), len(clean), len(scen)))
    print("fs_sim's own ticks begun after the next tick's time: %d, in %d of %d scenarios." % (
        sum(l for t, l in simlate.values()), sum(1 for t, l in simlate.values() if l), len(simlate)))
    if unread:
        print("Real-time lines that could not be read (not counted below): %d" % len(unread))
        for line in unread:
            print("  " + line)
    if late_start:
        print("Scenarios whose processes were ready only after T0: %d." % len(late_start))
    print()

    # --- late reflex publications (foresight) ---
    tot = defaultdict(int)
    for (c, s, v), x in rt.items():
        if v == "foresight":
            for k in ("rP", "rA", "rR", "rL", "rJ", "rK", "rU", "rE", "rQ", "N"):
                tot[k] += x.get(k, 0)
    print("== M4: late reflex publications (foresight) ==")
    print("A reflex publication is late when foresight's loop adopts it after its release tick (PLAN.md 3.2: it is")
    print("adopted in its release tick when it is on time); one the build's AI makes by the vehicle's last tick that")
    print("is never published by then (or is lost at the kill) is late too.")
    rate = (100.0 * (tot["rL"] + tot["rQ"]) / tot["N"]) if tot["N"] else 0.0
    print("expected %d (the build's AI makes them by the vehicles' last ticks); published %d; adopted %d, of them in their "
          "release tick %d; late %d adopted after their release tick and %d never published: %.2f%% of those expected"
          % (tot["N"], tot["rP"], tot["rA"], tot["rR"], tot["rL"], tot["rQ"], rate))
    print("not adopted: rejected %d, never seen (the next one came first) %d, left unadopted in the run %d; published "
          "after the vehicle's last tick %d" % (tot["rJ"], tot["rK"], tot["rU"], tot["rE"]))
    nr = tot["N"] - tot["rR"]
    print("not adopted in their release tick, of those expected (late, never published, rejected, never seen, left "
          "unadopted; only those published after the vehicle's last tick are left out): %d, %.2f%%"
          % (nr, (100.0 * nr / tot["N"]) if tot["N"] else 0.0))
    if unadopted:
        print("Each one never adopted (never published by the vehicle's last tick, lost at the kill, never seen, "
              "rejected or left unadopted): what foresight's loop did from its release tick to the next reflex adopted, "
              "the vehicle's end or the kill (same columns as below):")
        for x in unadopted:
            print("  %-8s %-8s %8d %8d  %-24s %-24s %8d %6d %8d" % (x["cls"], x["seed"], x["r"], x["a"], x["until"],
                                                                   "/".join(str(q) for q in x["modes"]), x["ai_late"],
                                                                   x["valid"], x["not_run"]))
        print("  over all %d: %d ticks" % (len(unadopted), sum(x["a"] - x["r"] for x in unadopted)))
    rl = [x for x in lates if x["veh"] == "foresight" and x["kind"] == "reflex"]
    nmore = sum(n for (c, s, v), n in more.items())
    if rl:
        print("Each late one: what foresight's loop did from its release tick to the tick before the adoption, with the "
              "reflex it had (modes, reflex_tick.h: 0 the AI's command, 1 the reflex, 2 full braking for a hazard in "
              "the path, 3 the AI's command for a hazard it does not brake for, 5 the controlled stop; 'AI late': ticks "
              "150 ms or more after the AI's last command, in which the loop makes the controlled stop and uses the "
              "last reflex's thresholds only; 'valid': ticks with a reflex in use that had not expired; 'not run': "
              "ticks whose frame the loop never saw):")
        print("  %-8s %-8s %8s %8s %6s  %-24s %8s %6s %8s" % ("class", "seed", "release", "adopted", "late",
                                                              "modes 0/1/2/3/5", "AI late", "valid", "not run"))
        for x in rl:
            print("  %-8s %-8s %8d %8d %6d  %-24s %8d %6d %8d" % (x["cls"], x["seed"], x["r"], x["a"], x["a"] - x["r"],
                                                                 "/".join(str(m) for m in x["modes"]), x["ai_late"],
                                                                 x["valid"], x["not_run"]))
        gap = sum(x["a"] - x["r"] for x in rl)
        sm = [sum(x["modes"][i] for x in rl) for i in range(5)]
        print("  over all %d: %d ticks between release and adoption; modes 0/1/2/3/5 %s; AI late %d; with a valid reflex "
              "%d; not run %d" % (len(rl), gap, "/".join(str(m) for m in sm), sum(x["ai_late"] for x in rl),
                                  sum(x["valid"] for x in rl), sum(x["not_run"] for x in rl)))
    print("  late records that did not fit in the loops' objects (all vehicles, commands and reflexes; there is room for "
          "every publication a run can have, so this must be 0): %d" % nmore)
    print()

    # --- missed ticks ---
    print("== M4: missed ticks (a loop's command not there when fs_sim needed it; the one before applied again) ==")
    for v in VEH:
        xs = [(k, x) for k, x in rt.items() if k[2] == v]
        m = sum(x["M"] for k, x in xs)
        s = sum(x["S"] for k, x in xs)
        runs = sum(1 for k, x in xs if x["M"])
        print("  %-15s missed %d in %d of %d runs; frames the loop never saw %d" % (v, m, runs, len(xs), s))
    for k in sorted(missed):
        print("  %s %s %s: ticks %s" % (k[0], k[1], k[2], missed[k]))
    print()

    # --- late commands ---
    print("== M4: late command publications (each AI's command adopted after its release tick) ==")
    for v in VEH:
        xs = [x for k, x in rt.items() if k[2] == v]
        N = sum(x["N"] for x in xs)
        L = sum(x["cL"] for x in xs)
        Q = sum(x["cQ"] for x in xs)
        R = sum(x["cR"] for x in xs)
        print("  %-15s expected %d published %d adopted %d late %d, never published %d (%.2f%% of those expected); "
              "never seen %d; left unadopted %d; not adopted in their release tick %d (%.2f%% of those expected)"
              % (v, N, sum(x["cP"] for x in xs), sum(x["cA"] for x in xs), L, Q, (100.0 * (L + Q) / N) if N else 0.0,
                 sum(x["cK"] for x in xs), sum(x["cU"] for x in xs), N - R, (100.0 * (N - R) / N) if N else 0.0))
    cl = [x for x in lates if x["kind"] == "command"]
    for x in cl:
        print("  %s %s %s: release tick %d adopted %d; modes 0/1/2/3/5 %s; AI late %d; not run %d" % (
            x["cls"], x["seed"], x["veh"], x["r"], x["a"], "/".join(str(m) for m in x["modes"]), x["ai_late"],
            x["not_run"]))
    print("  (modes of the other loops: 0 the held AI command, 2 a brake rule braking, 5 the controlled stop after the "
          "watchdog; 'AI late' there: the watchdog's 250 ms)")
    print()

    # --- the AIs and the kills ---
    print("== the AIs' cycles, the kills ==")
    for v in VEH:
        xs = [x for k, x in rt.items() if k[2] == v]
        print("  %-15s cycles run %d; missed (observation gone) %d; with a stale held command %d; adopted from before "
              "a kill %d" % (v, sum(x["C"] for x in xs), sum(x["X"] for x in xs), sum(x["Y"] for x in xs),
                             sum(x["D"] for x in xs)))
    if kills:
        print("  kill scenarios %d; kills begun after the AIs' slot of the kill's tick: %d; restarted AIs not ready by "
              "their first cycle's slot (PLAN.md 4.3): %d" % (len(kills), sum(1 for t, l, w in kills.values() if l == "yes"),
                                                              sum(x["RL"] for x in rt.values())))
    print()

    # --- the slot's order and the placement (PLAN.md 2.1, 2.3, decision 33) ---
    print("== the phases, the slot's order and where our processes ran (their own records) ==")
    print("Slot j is T0 + j ms. The loop's tick j - 1, fs_sim's tick j and the AI's work of tick j are armed for it, with")
    print("priorities loop 60 > fs_sim 55 > AI 20 on one CPU, so that the loop is meant to write command j - 1 before")
    print("fs_sim's tick j and the AI to come last. What each saw is counted here (information, not part of \"clean\").")
    nbad_arm, nread_arm, off_arm = [], 0, set()
    for key in sorted(set((k[0], k[1]) for k in rt)):
        m = arms.get(key)
        if m is None:
            nbad_arm.append("%s %s: %s" % (key[0], key[1], "no line" if key not in arms else "the line cannot be read"))
            continue
        nread_arm += 1
        t = m.group(3).split()
        for i in range(0, len(t) - 2, 3):
            if (t[i + 1], t[i + 2]) != ARM_LOOP:
                off_arm.add(key)
                nbad_arm.append("%s %s: the loop of %s at T0 + %s ns, period %s ns" % (key[0], key[1], t[i], t[i + 1],
                                                                                      t[i + 2]))
        t = m.group(4).split()
        for i in range(0, len(t) - 2, 3):
            if (t[i + 1], t[i + 2]) != ARM_AI:
                off_arm.add(key)
                nbad_arm.append("%s %s: the AI of %s, slots %s to %s ns from their tick" % (key[0], key[1], t[i],
                                                                                          t[i + 1], t[i + 2]))
        wk = (ARM_KILL, "none") if key[0] == "kill" else ("none", "none")
        if (m.group(5), m.group(6)) != wk:
            off_arm.add(key)
            nbad_arm.append("%s %s: fs_fault's kill %s ns, the stall's end %s ns from their tick" % (key[0], key[1],
                                                                                                 m.group(5), m.group(6)))
    print("  the timers as armed (loops' first pulse T0 + %s ns, period %s ns; AIs' slots %s ns from their tick; "
          "fs_fault's kill %s ns from its tick): scenarios as designed %d of %d"
          % (ARM_LOOP[0], ARM_LOOP[1], ARM_AI[0], ARM_KILL, nread_arm - len(off_arm), len(set((k[0], k[1]) for k in rt))))
    for b in nbad_arm:
        print("    NOT AS DESIGNED: " + b)
    for v in VEH:
        xs = [(k, phase.get(k)) for k in rt if k[2] == v]
        nophase = sum(1 for k, p in xs if p is None)
        sm = [sum(p[i] for k, p in xs if p) for i in range(3)]
        rs = [sum(1 for k, p in xs if p and p[i]) for i in range(3)]
        print("  %-15s loop ticks done at an earlier pulse than their own %d (in %d runs); AI cycles that found their "
              "frame not yet written %d (in %d runs), the loop's command of the tick before %d (in %d runs)%s"
              % (v, sm[0], rs[0], sm[1], rs[1], sm[2], rs[2], "; runs without a phase line %d" % nophase if nophase else ""))
    if place:
        bad, fit_cpus, fit_free = [], 0, set()
        for key, m in sorted(place.items()):
            if m is None:
                bad.append("%s %s: the line cannot be read" % key)
                continue
            cpu = int(m.group(3))
            want = 1 << cpu if cpu >= 0 else -1
            if int(m.group(4), 16) != want:
                bad.append("%s %s: fs_sim on %s" % (key[0], key[1], m.group(4)))
            for part, who, ran in ((m.group(5), "loop", "LR"), (m.group(6), "AI's main thread", "C")):
                t = part.split()
                for i in range(0, len(t) - 3, 4):
                    mask, pl = int(t[i + 1], 16), int(t[i + 3])
                    # 0x0: no CPU recorded, which only one that ran nothing (no tick, no cycle) may show
                    x = rt.get((key[0], key[1], t[i]))
                    if pl != cpu or (mask and mask != want) or (not mask and (x is None or x[ran] > 0)):
                        bad.append("%s %s: the %s of %s on %s, placed %d" % (key[0], key[1], who, t[i], t[i + 1], pl))
            if m.group(7):
                fit_cpus |= int(m.group(7), 16)
                fit_free.add(m.group(8))
            elif (key[0], key[1], "foresight") in rt:
                bad.append("%s %s: no CPU given for foresight's fit" % key)
        cpus = sorted(set(int(m.group(3)) for m in place.values() if m))
        print("  the run's CPU: %s; scenarios with fs_sim, every loop and every AI's main thread on it only: %d of %d"
              % (", ".join(str(c) for c in cpus), len(place) - len(set(b.split(":")[0] for b in bad)), len(place)))
        for b in bad:
            print("    NOT ON THE RUN'S CPU: " + b)
        print("  foresight's fit thread ran on the CPUs %s over the batch (read before and after each fit); its threads "
              "made before the main thread was placed: %s" % (", ".join(str(c) for c in range(32) if fit_cpus >> c & 1)
                                                              or "none", "/".join(sorted(fit_free)) or "no line"))
    else:
        print("  no placement lines")
    print()

    # --- against the host build and the reference ---
    print("== the runs against the host build and the reference (PLAN.md 2.4, 6.7) ==")
    if host_path:
        want = {}
        for line in open(host_path):
            p = line.split()
            if p and p[0] == "run":
                m = re.search(r"digest=([0-9a-f]+)", line)
                if m:
                    want[(p[1], p[2], p[3])] = m.group(1)
        judged = [k for k in digests if k in rt and not dev[k]]
        same = sum(1 for k in judged if want.get(k) == digests[k])
        print("  clean vehicle runs: %d of %d bit for bit the host build's" % (same, len(judged)))
        for k in judged:
            if want.get(k) != digests[k]:
                print("    DIFFERS: %s %s %s (nothing missed or late)" % k)
        other = [k for k in digests if k not in judged]
        so = sum(1 for k in other if want.get(k) == digests[k])
        print("  the other vehicle runs (not judged): %d of %d bit for bit the host build's anyway" % (so, len(other)))
    if cmp_path:
        res = {}
        for line in open(cmp_path):
            p = line.split()
            if p and p[0] == "run":
                res[(p[1], p[2], p[3])] = (p[4], line.strip())
        n_same = sum(1 for r in res.values() if r[0] == "same")
        print("  the reference's outcome (PLAN.md 6.4): %d of %d vehicle runs" % (n_same, len(res)))
        for k, (st, line) in sorted(res.items()):
            if st == "same":
                continue
            x = rt.get(k)
            if x is None:
                why = "UNEXPLAINED: no real-time line that could be read for this vehicle run"
            elif not dev[k]:
                why = "UNEXPLAINED: nothing was missed or late in this vehicle run"
            else:
                why = "with: " + ", ".join(dev[k])
            print("    %s" % line)
            print("      %s" % why)
    print()

    # --- the clock's resolution (decision 35; this transcript and the samples files only) ---
    if clocks:
        print("== the clock's resolution before measuring (decision 35; private) ==")
        for path, r in clocks:
            name = path.split("/")[-1]
            if r is None:
                print("  %s: no result: failed" % name)
            else:
                print("  %s: clock_getres %d ns, smallest step seen %d ns (the program said: %s): %s" % (
                    name, r[0], r[1], r[2], "ok" if clock_ok(r) else "failed (no step seen, or coarser than %d ns)"
                    % RES_MAX_NS))
        if not RES_OK[0]:
            print("  the check failed: no time below 10 us is given below (decision 35)")
        print()

    # --- fs_sim's ticks ---
    if sim_path:
        work, kept = [], None
        for line in open(sim_path):
            p = line.split()
            if not p:
                continue
            if p[0] == "#":
                m = re.match(r"# samples (\d+) \(not kept: (\d+)\)", line)
                if m:
                    kept = (int(m.group(1)), int(m.group(2)))
                continue
            work.append(int(p[1]) * 1000)
        print("== fs_sim's own work per tick (fs_sim -M), from its timer pulse's receipt to the frames written ==")
        print("  work: %s" % stats(work))
        if kept and kept[1]:
            print("  not kept for lack of room: %d" % kept[1])
        print()

    # --- M1, M2 ---
    if raws:
        print("== M1: the loop's own time per tick, from its timer pulse's receipt to its command written ==")
        print("== M2: the handover delay, from the AI's publication to the end of the loop's adoption ==")
        print("(raw samples of fs_loop -M; the two clock reads per tick, and one per adoption, are the measurement's own)")
        for path in raws:
            m = re.search(r"m4-v(\d)", path)
            v = VEH[int(m.group(1))] if m else path
            m1, m1a, m2, m2rel, kept = read_raw(path)
            print("  %s:" % v)
            print("    M1, every tick: %s" % stats(m1))
            print("    M1, adoption ticks: %s" % stats(m1a))
            for kind, name in (("c", "commands"), ("r", "reflexes")):
                if m2.get(kind):
                    print("    M2, %s: %s; adopted in their release tick %d of %d" % (name, stats(m2[kind]), m2rel[kind],
                                                                                   len(m2[kind])))
            if kept and (kept[1] or kept[3]):
                print("    not kept for lack of room: M1 %d, M2 %d" % (kept[1], kept[3]))
        print()
    print(LABEL)


if __name__ == "__main__":
    main(sys.argv)
