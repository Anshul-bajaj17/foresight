#!/usr/bin/env python3
"""Decision 35 (question 13) in tools/m4_report.py: the clock's resolution is checked in every samples file
(fs_loop -M's and fs_sim -M's line "# clock resolution (decision 35, private): ..."), and when the check fails in
any of them, or a file has no result, the report gives no time below 10 us: each such statistic is printed as
"below 10 us", and times of 10 us or more are still printed. With the check passed in every file, times below
10 us are printed as they are.

The samples files here are made up (their values are chosen for the test, not measured), and the real-time
lines file is empty: the test is of the report's arithmetic only.

    python3 -B -I tests/host/test_m4_floor.py [M4_REPORT]      (make host-test runs it)

M4_REPORT is tools/m4_report.py unless given (to show the test failing on a changed copy). Each check prints
"  ok:   ..." or "  FAIL: ...: <what was found>", then "test_m4_floor: N passed, M failed"; the status is 1 if any
failed.
"""
import os
import re
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
SCRIPT = sys.argv[1] if len(sys.argv) > 1 else os.path.join(ROOT, "tools", "m4_report.py")

PASSED, FAILED = [0], [0]


def check(ok, what, found=""):
    if ok:
        PASSED[0] += 1
        print("  ok:   " + what)
    else:
        FAILED[0] += 1
        print("  FAIL: %s: %s" % (what, found))


def clock_line(res, step, word):
    return "# clock resolution (decision 35, private): clock_getres %d ns, smallest step seen %d ns; %s\n" % (
        res, step, word)


def raw_file(path, clock, m1, m2):
    """an fs_loop -M samples file: M1 lines "ns adopted", M2 lines "m2 ns kind at-release" """
    with open(path, "w") as f:
        f.write("# fs_loop -M (made up for test_m4_floor)\n")
        if clock is not None:
            f.write(clock)
        f.write("# m1 samples %d (not kept: 0); m2 samples %d (not kept: 0)\n" % (len(m1), len(m2)))
        for ns, adopted in m1:
            f.write("%d %d\n" % (ns, adopted))
        for ns, kind in m2:
            f.write("m2 %d %s 1\n" % (ns, kind))


def sim_file(path, clock, work_us):
    """an fs_sim -M samples file: lines "tick us" """
    with open(path, "w") as f:
        f.write("# fs_sim -M (made up for test_m4_floor)\n")
        if clock is not None:
            f.write(clock)
        f.write("# samples %d (not kept: 0)\n" % len(work_us))
        for k, us in enumerate(work_us):
            f.write("%d %d\n" % (k, us))


GOOD = clock_line(1, 50, "ok")
# the statistics printed (nearest-rank median, 99th, 99.9th, maximum): M1 every tick 5.5, 250.0, 250.0, 250.0 us;
# adoption ticks 3.0, 250.0, 250.0, 250.0 us; M2 reflexes 2.0 us, commands 15.0 us (12.0 us is never one of them)
M1 = [(5520, 0), (3000, 1), (12000, 0), (250000, 1)]
M2 = [(2000, "r"), (15000, "c")]
WORK = [4, 25, 7]          # fs_sim's work: median 7.0 us, 99th, 99.9th and maximum 25.0 us (4 is never printed)


def run(d, name, raw_clocks, sim_clock, m1=M1):
    """the report on an empty lines file, the raw files of raw_clocks (one per vehicle) and fs_sim's file"""
    out = os.path.join(d, name + "-out.txt")
    open(out, "w").close()
    args = [sys.executable, "-B", "-I", SCRIPT, out]
    sim = os.path.join(d, name + "-m4-sim.txt")
    sim_file(sim, sim_clock, WORK)
    args += ["--sim", sim, "--raw"]
    for v, c in enumerate(raw_clocks):
        p = os.path.join(d, "%s-m4-v%d.txt" % (name, v))
        raw_file(p, c, m1, M2)
        args.append(p)
    r = subprocess.run(args, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, universal_newlines=True)
    return r.returncode, r.stdout


def times(text):
    """every time the report printed, in us"""
    return [float(x) for x in re.findall(r"(\d+\.\d) us\b", text)]


def stats_part(text):
    """the report from fs_sim's statistics on (the clock's section above it names no statistic)"""
    i = text.find("== fs_sim's own work per tick")
    return text[i:] if i >= 0 else ""


def expect_floor(d, name, why, raw_clocks, sim_clock):
    st, text = run(d, name, raw_clocks, sim_clock)
    body = stats_part(text)
    check(st == 0 and body != "", "%s: the report runs (status 0, statistics printed)" % why,
          "status %d, output %r" % (st, text[-300:]))
    low = [t for t in times(body) if t < 10.0]
    check(not low, "%s: no time below 10 us is printed" % why, "printed %s" % low)
    check(body.count("below 10 us") >= 4, "%s: those statistics say \"below 10 us\" (M1, M2 and fs_sim's)" % why,
          "%d found" % body.count("below 10 us"))
    for t in (250.0, 15.0, 25.0):
        check(t in times(body), "%s: a time of 10 us or more (%.1f us) is still printed" % (why, t),
              "times printed: %s" % sorted(set(times(body))))
    check("the check failed: no time below 10 us is given below" in text,
          "%s: the report says the check failed" % why, "no such line")


def main():
    print("test_m4_floor: decision 35's floor in %s" % os.path.relpath(SCRIPT, ROOT))
    with tempfile.TemporaryDirectory() as d:
        # the check passed in every file: times below 10 us are printed as they are
        st, text = run(d, "good", [GOOD, GOOD], GOOD)
        body = stats_part(text)
        check(st == 0 and body != "", "passed everywhere: the report runs", "status %d, output %r" % (st, text[-300:]))
        for t in (5.5, 3.0, 2.0, 7.0):
            check(t in times(body), "passed everywhere: %.1f us is printed" % t, "times printed: %s" % sorted(set(times(body))))
        check("below 10 us" not in body, "passed everywhere: nothing is given as \"below 10 us\"", "found")
        check("the check failed" not in text, "passed everywhere: the report does not say the check failed", "it does")

        # the check failed, each way, in one file only: no time below 10 us anywhere in the report
        expect_floor(d, "res", "clock_getres coarser than 100 ns in one loop's file",
                     [GOOD, clock_line(500, 50, "ok")], GOOD)
        expect_floor(d, "step", "smallest step coarser than 100 ns in fs_sim's file",
                     [GOOD, GOOD], clock_line(1, 101, "ok"))
        expect_floor(d, "nostep", "no step seen (0 ns) in one loop's file", [clock_line(1, 0, "ok"), GOOD], GOOD)
        expect_floor(d, "word", "the program said it failed", [GOOD, GOOD], clock_line(1, 50, "failed"))
        expect_floor(d, "none", "a loop's file with no result", [GOOD, None], GOOD)
        expect_floor(d, "nosim", "fs_sim's file with no result", [GOOD, GOOD], None)

        # the bounds: exactly 100 ns passes; with the check failed, 10.0 us is printed and 9.999 us is not
        st, text = run(d, "edge", [clock_line(100, 100, "ok")], clock_line(100, 100, "ok"))
        check("below 10 us" not in stats_part(text), "100 ns (the bound) passes the check", "the floor was applied")
        bad = clock_line(500, 50, "ok")
        st, text = run(d, "ten", [bad], GOOD, m1=[(10000, 1)] * 3)
        line = [l for l in stats_part(text).splitlines() if "M1, every tick" in l]
        check(bool(line) and "median 10.0 us" in line[0], "check failed: an M1 median of exactly 10 us is printed",
              line)
        st, text = run(d, "nine", [bad], GOOD, m1=[(9999, 1)] * 3)
        line = [l for l in stats_part(text).splitlines() if "M1, every tick" in l]
        check(bool(line) and "median below 10 us" in line[0] and "10.0 us" not in line[0],
              "check failed: an M1 median of 9.999 us is \"below 10 us\"", line)

    print("test_m4_floor: %d passed, %d failed" % (PASSED[0], FAILED[0]))
    return 1 if FAILED[0] else 0


if __name__ == "__main__":
    sys.exit(main())
