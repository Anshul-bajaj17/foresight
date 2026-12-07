#!/usr/bin/env python3
"""The stream test (viewer/DESIGN.md 6.1, checks S1 to S13): a recorded stream of the five scenes against
truths that are never the stream itself:

  - viewer/DESIGN.md's tables (the texts, the five scenes, the expected end of each run), encoded here;
  - tests/data/reference-equiv.txt (the Python reference's outcomes, as hexadecimal floats);
  - feasibility/results/v2-final.jsonl.gz (the reference's records: reaction times, t_hz, min_clear) and
    feasibility/RESULTS-3.md (the rates, at the lines cited);
  - PLAN.md 4.2 (the sentence on the AI's death, verbatim), PLAN.md 13 (risk 10) and decision 22, where PLAN.md
    is (the working repository): the public copy of this repository does not carry the working plan, and there
    the test says in an "info" line that these three checks are not made, rather than stopping;
  - tests/data/scenarios-equiv.txt (the window, the parked cars, the kill's times);
  - build/host/fs_equiv, run here on the five scenarios (the closed loop's digests, E2), and
    build/equiv-host.txt when it exists (S11);
  - for p.c5's "the same outcome in each of 301 scenarios": the identity of the build recorded and
    of its E2 run, which the scene lines carry (build, e2; DESIGN.md 3.2) and scripts/record_scenes.sh wrote
    only when they matched, checked against the scenario and reference files (never against an E2 file on
    disk, which at a later commit is another build's); PLAN.md decision 22 for p.c5's clause on kill 3050010;
  - the scenario's phase, n_ticks and kill, for the AI's command ticks (src/common/fs_sched.h's rule).

    python3 -B -I tests/host/test_scene_stream.py [STREAM]

STREAM is a .jsonl or .jsonl.gz file; by default the newest reports/scenes/host-*.jsonl[.gz] or qnx-*
(by the date in its name, then the file's time). Each check prints "  ok:   ..." or
"  FAIL: ...: <what was found>", then "test_scene_stream: N passed, M failed" and PASS or FAIL. Exit 0 on
a pass, 1 on any failure, 2 when it cannot run (no stream, a data file or fs_equiv missing). No check is
loosened or skipped to make a run pass (DESIGN.md 6); where PLAN.md is absent its three checks are not
made, and an info line says so. S5 decides each run's outcome by PLAN.md 6.4's
definition (the same end, the same tick, the impact within 0.01 m/s; the user's decision 34 on Q-B1) and
prints, as "  info: ..." lines that count neither way, how far each impact and final speed is from the
reference's in units in the last place.

S13 (DESIGN.md 6.1) checks the numbers that place things in the picture, in every frame: the vehicle's
initial state and the hazard's and the oncoming car's places and motion against the scenario (the
hazard moved by Obj.update from its trigger), and each vehicle's front, lateral place, heading and speed
from frame to frame against its own speed and what a car can do.
"""
import glob
import gzip
import hashlib
import json
import math
import os
import re
import subprocess
import sys
from fractions import Fraction

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
DT = 0.001
VEH = ['normal', 'brake-lane', 'brake-ttc-hand', 'foresight']
HAZARD_CLS = ('child', 'object', 'kill')

# ------------------------------------------------------------------ DESIGN.md's tables, encoded here

# 4.1: scene, seed, class, hazard word, title, how common, the slow window of 4.2; and what the how-common line
# claims besides the four outcome words (decision 38): the runs it counts among, and any other condition
# the sheet shows (scene 5: foresight the fastest, as the details show the impacts, in whole km/h)
SCENES = [
    dict(scene=1, seed=3000161, cls='child', hazard='child', title='A child steps out between parked cars',
         common='21 of 1000 child runs end like this', slow=[1317, 1917], among=None, also=None),
    dict(scene=2, seed=3060003, cls='benign', hazard='pedestrian', title='A pedestrian waits in the gap',
         common='262 of 382 standing-pedestrian runs end like this', slow=[2428, 3028], among='standing',
         also=None),
    dict(scene=3, seed=3010008, cls='object', hazard='object', title='An object appears in the lane',
         common='21 of 1000 object runs end like this', slow=[3597, 4197], among=None, also=None),
    dict(scene=4, seed=3050013, cls='kill', hazard='child', title='The AI is killed and restarts; then a child steps out',
         common='10 of 359 kill runs with a child end like this', slow=[952, 2209], among='child',
         also=None),
    dict(scene=5, seed=3000005, cls='child', hazard='child', title='An honest failure: foresight hits the child',
         common='22 of 1000 child runs end like this', slow=[3729, 4329], among=None, also='fastest'),
]

# 2.4 to 2.7 and 4.3: the sheet's fixed labels
FIXED_LABELS = {
    'head.sim': ['held-out test, a simulation', 'muted'],
    'top.run': ['this run', 'muted'], 'top.rates': ['held-out test in Python, % of 1000 runs', 'muted'],
    # PLAN.md 13, risk 10's disclosure as a label of six words or fewer (the user's decision 36, F-Q3)
    'top.note': ['configured AI latency: 100 ms', 'muted'],
    'col.child': ['child', 'muted'], 'col.object': ['object', 'muted'], 'col.phantom': ['phantom', 'muted'],
    'speed.1': ['normal speed', 'muted'], 'speed.4': ['1/4 speed', 'muted'], 'speed.20': ['1/20 speed', 'muted'],
    'tick.brake': ['brake', 'magenta'], 'tick.phantom': ['brake', 'amber'], 'tick.stop': ['stop', 'magenta'],
    'v0.name': ['AI alone', 'ink'], 'v0.note': ["holds the AI's last command", 'muted'],
    'v1.name': ['Quiet brake rule', 'ink'], 'v1.note': ['adds a lane brake rule', 'muted'],
    'v2.name': ['Jumpy brake rule', 'ink'], 'v2.note': ['adds a time-to-collision rule', 'muted'],
    'v3.name': ['Foresight', 'ink'], 'v3.note': ["runs the AI's reflex every 1 ms", 'muted'],
    'axis.0': ['0', 'muted'], 'axis.10': ['10', 'muted'], 'axis.20': ['20', 'muted'], 'axis.30': ['30', 'muted'],
    'axis.40': ['40', 'muted'], 'axis.50': ['50 m', 'muted'],
    'foot.left': ['phantom: braked at -5 m/s² or harder for 20 ms or more for a pedestrian who stays out '
                  'of the path', 'muted'],
}
# 2.7 and 5.3 (PLAN.md 6.1, decision 4): what the build recorded was shown to be, by the scene line's source.
# The C build on the host is E2's (1,204 of 1,204). A recording on QNX has the wording the user approved (decision
# 36, F-Q1): the same, with "C build" made "QNX build" where it names the build; it is right only for a recording
# that carries a passing E3 and E4 identity for its own build (1,204 of 1,204; check_e3, S12).
SAME_FOOT = {'recorded from the C build on the host':
             'this C build: shown to be the same design (kill 3050010: see the panel), not re-measured',
             'recorded on QNX 8.0 under QEMU, in step mode':
             'this QNX build: shown to be the same design (kill 3050010: see the panel), not re-measured'}
SAME_CLAIM = {'recorded from the C build on the host':
              'Every rate here comes from RESULTS-3: the Python reference on the host. The C build recorded here '
              'was shown to be the same design (the same outcome in each of 301 scenarios for all four vehicles; in '
              'kill 3050010 its commands differ from the reference\'s after the kill: a killed AI cannot deliver a '
              'cycle begun in the kill\'s tick), not re-measured',
              'recorded on QNX 8.0 under QEMU, in step mode':
              'Every rate here comes from RESULTS-3: the Python reference on the host. The QNX build recorded here '
              'was shown to be the same design (the same outcome in each of 301 scenarios for all four vehicles; in '
              'kill 3050010 its commands differ from the reference\'s after the kill: a killed AI cannot deliver a '
              'cycle begun in the kill\'s tick), not re-measured'}
SOURCE_QNX = 'recorded on QNX 8.0 under QEMU, in step mode'
# PLAN.md decision 22 (the user's answer to question 10): seed 3050010 is reported with decision 19's explanation
# wherever equivalence is reported. What p.c5 must say of it: the seed, that the build's commands differ from the
# reference's after the kill (README, PLAN.md 6.4), and decision 19's reason (a killed AI cannot deliver the output
# of a cycle begun in the kill's tick: "a killed AI cannot deliver a cycle begun in the kill's tick", cut to fit
# p.c5's two lines, DESIGN.md 5.3)
C5_3050010 = ('kill 3050010', "commands differ from the reference's after the kill", 'a killed AI cannot deliver',
              "in the kill's tick")
# foot.right reports equivalence too ("shown to be the same design"), in a line with no room for the explanation:
# it names the seed and points to the panel, where p.c5 gives the explanation (DESIGN.md 2.7)
FOOT_3050010 = ('kill 3050010', 'see the panel')
D22 = 'Seed 3050010 is reported with this explanation wherever equivalence is reported'
# 4.3: child, object, phantom at -5 m/s^2, per row
RATES = [('18.0%', '14.9%', '1.8%'), ('16.6%', '13.7%', '2.1%'), ('16.4%', '12.9%', '72.2%'),
         ('14.8%', '8.3%', '2.0%')]
CAPS5 = {'v3.cap1': ['its mode: first seen just outside the corridor', 'muted'],
         'v3.cap2': ["130 of foresight's 148 child failures", 'muted']}

# 5.2: the panel's table
PCOLS = ['child', 'object', 'kill', 'ooc', 'slip', 'gust', 'benign', 'ph5', 'ph3']
PCLASS_N = {'child': 1000, 'object': 1000, 'kill': 600, 'ooc': 400, 'slip': 300, 'gust': 200, 'benign': 1000}
# RESULTS-3 "Failures by vehicle": the line of each class
RES_LINE = {'child': 424, 'object': 425, 'slip': 426, 'gust': 427, 'ooc': 428, 'kill': 429, 'benign': 430}
PTABLE = [
    ['18.0%', '14.9%', '11.8%', '8.2%', '7.3%', '1.5%', '0.0%', '1.8%', '10.1%'],
    ['16.6%', '13.7%', '10.5%', '8.2%', '7.3%', '1.5%', '0.0%', '2.1%', '10.3%'],
    ['16.4%', '12.9%', '9.8%', '8.8%', '7.3%', '1.5%', '0.0%', '72.2%', '73.5%'],
    ['14.8%', '8.3%', '9.5%', '8.8%', '7.3%', '1.5%', '0.0%', '2.0%', '10.7%'],
]
ROW_NAMES = ['AI alone', 'Quiet brake rule', 'Jumpy brake rule', 'Foresight']
C8 = ("150 ms after the AI's last command, foresight's loop starts a controlled stop and stops using the "
      "reflex; until the last reflex expires, 1.0 s after its observation, its street thresholds still detect "
      "hazards, and a hazard in the path gets full braking.")
# PLAN.md 13, risk 10: "The AI is slow" is configured, and the demo says so (5.3, p.c6; 2.5, top.note)
C6 = ('"The AI is slow" is configured: the network itself is small, and its 100 ms latency stands for a large '
      'model, while the imagination\'s work per cycle is real')
# the vehicle (src/common/fs_const.h, src/model/vehicle.h): the front bumper's distance from the reference
# point, the time step, the state's order
FS_FRONT = float.fromhex('0x1.0cccccccccccdp+1')
X_S, X_EY, X_EPSI, X_VX = 0, 1, 2, 3
PERIOD = 100     # the AI's cycle, in ticks (FS_P = 0.1 s)


def expected_panel(sd, source, kill_times, seen_time=None):
    p = {'p.head.scene': ['Scene %d of 5' % sd['scene'], 'muted'], 'p.head.title': ['The held-out test', 'ink'],
         'p.head.src1': ['host simulation in Python (RESULTS-3)', 'muted'],
         'p.head.src2': ['this scene: ' + source, 'muted'],
         'p.head.failed': ['failed, % of held-out runs', 'muted'],
         'p.head.phantom': ['phantom braking, % of benign runs', 'muted']}
    for c, w in zip(PCOLS, ['child', 'object', 'kill', 'ooc', 'slip', 'gust', 'benign', '-5 m/s²',
                            '-3 m/s²']):
        p['p.col.' + c] = [w, 'muted']
    p['p.runs.l'] = ['runs', 'muted']
    for c, n in zip(PCOLS, ['1000', '1000', '600', '400', '300', '200', '1000', '1000', '1000']):
        p['p.runs.' + c] = [n, 'muted']
    for i in range(4):
        p['p.v%d.name' % i] = [ROW_NAMES[i], 'ink']
        for c, val in zip(PCOLS, PTABLE[i]):
            p['p.v%d.%s' % (i, c)] = [val, 'red' if i == 2 and c in ('ph5', 'ph3') else 'ink']
    p['p.c1'] = ['Object, the lead result: foresight failed in 8.3% of 1000 runs, the best of five brake rules in '
                 '12.9% (brake-ttc-hand, chosen after the run, exact two-sided McNemar test on the same seeds, '
                 'p = 3.5e-09), a rule that braked at -5 m/s² or harder for 72% of the benign pedestrians', 'ink']
    p['p.c2'] = ['Child: foresight 14.8%, the same rule 16.4%, p = 0.048, not adjusted for testing two classes, '
                 'child and object', 'ink']
    p['p.c3'] = ['Post hoc, not part of the verdict: against the quiet brake rule, child 14.8% against 16.6% '
                 '(p = 0.013), object 8.3% against 13.7% (p = 2.7e-12)', 'ink']
    p['p.c4'] = ["Foresight's main failure mode: a child first seen just outside the corridor, 130 of its 148 "
                 "child failures. Scope: child and object only, no slip or gust reflex", 'ink']
    p['p.c5'] = [SAME_CLAIM.get(source, '<no wording decided for a recording %r>' % source), 'ink']
    p['p.c6'] = [C6, 'ink']
    p['p.c7'] = ['This scene is one example: ' + sd['common'], 'ink']
    if kill_times is not None:
        t_kill, t_restart, t_first = kill_times
        p['p.c8'] = [C8, 'ink']
        k_kill, k_first = first_tick_at(t_kill), round(t_first / DT)
        k_seen = None if seen_time is None else round(seen_time / DT)
        when = ('after they command again' if k_seen is not None and k_seen >= k_first else
                'before they command again' if k_seen is not None and k_seen >= k_kill else 'before they are killed')
        p['p.c9'] = ['In this scene the four AIs are killed at %.3f s, restart at %.3f s and command again at '
                     '%.3f s, and the %s is first sensed at %.3f s, %s' % (
                         t_kill, t_restart, t_first, sd['hazard'], seen_time if seen_time is not None else -1.0,
                         when), 'muted']
    p['p.foot.names'] = ['in RESULTS-3: AI alone is normal, the quiet brake rule brake-lane, the jumpy brake rule '
                         'brake-ttc-hand', 'muted']
    p['p.foot.left'] = ['ooc: hazards never imagined, a pedestrian from the left, an animal, a runner', 'muted']
    p['p.foot.right'] = ['simulated time, simulated vehicles and sensors', 'muted']
    return p


def expected_labels(sd, source):
    lab = dict(FIXED_LABELS)
    lab['foot.right'] = [SAME_FOOT.get(source, '<no wording decided for a recording %r>' % source), 'muted']
    lab['head.scene'] = ['Scene %d of 5' % sd['scene'], 'muted']
    lab['head.title'] = [sd['title'], 'ink']
    lab['head.seed'] = ['seed %d' % sd['seed'], 'muted']
    lab['head.common'] = [sd['common'], 'muted']
    lab['tick.seen'] = [sd['hazard'] + ' seen', 'muted']
    for i in range(4):
        for col, val in zip(('child', 'object', 'phantom'), RATES[i]):
            lab['v%d.rate.%s' % (i, col)] = [val, 'red' if (i, col) == (2, 'phantom') else 'ink']
    if sd['scene'] == 5:
        lab.update(CAPS5)
    return lab


# 4.4: the end frame of each scene: the stats slots, word, detail and ticks of each row (from the re-run of
# the frozen reference; a C result that differs is investigated as a possible defect, never edited here)
R_, B_, S_ = 'reacted', 'braked by', 'steered by'
END44 = {
    1: [([(R_, '+271 ms'), (B_, 'the AI'), (S_, 'the AI')], 'HIT', 'at 17 km/h', ['seen', 'brake']),
        ([(R_, '+271 ms'), (B_, 'the AI'), (S_, 'the AI')], 'HIT', 'at 16 km/h', ['seen', 'brake']),
        ([(R_, '+271 ms'), (B_, 'the AI'), (S_, 'the AI')], 'HIT', 'at 16 km/h', ['seen', 'brake']),
        ([(R_, '+271 ms'), (B_, 'the AI'), (S_, 'the reflex')], 'AVOIDED', '0.6 m clear', ['seen', 'brake'])],
    2: [([('hard braking', 'none')], 'DROVE ON', '35 km/h', ['seen']),
        ([('hard braking', 'none')], 'DROVE ON', '35 km/h', ['seen']),
        ([('hard braking', '-10.0 m/s²'), (B_, 'the rule')], 'PHANTOM', 'braked 177 ms for no one',
         ['phantom', 'seen']),
        ([('hard braking', 'none')], 'DROVE ON', '35 km/h', ['seen'])],
    3: [([(R_, '+147 ms'), (S_, 'the AI'), (B_, 'the AI')], 'HIT', 'at 34 km/h', ['seen', 'brake']),
        ([(R_, '+4 ms'), (B_, 'the rule'), (S_, 'the AI')], 'HIT', 'at 32 km/h', ['seen', 'brake']),
        ([(R_, '+4 ms'), (B_, 'the rule'), (S_, 'the AI')], 'HIT', 'at 29 km/h', ['phantom', 'seen', 'brake']),
        ([(R_, '+4 ms'), (S_, 'the reflex'), (B_, 'the reflex')], 'AVOIDED', '0.2 m clear', ['seen', 'brake'])],
    4: [([(R_, '+197 ms'), (S_, 'the AI'), (B_, 'the AI')], 'HIT', 'at 31 km/h', ['stop', 'seen', 'brake']),
        ([(R_, '+197 ms'), (S_, 'the AI'), (B_, 'the AI')], 'HIT', 'at 31 km/h', ['stop', 'seen', 'brake']),
        ([(R_, '+197 ms'), (S_, 'the AI'), (B_, 'the AI')], 'HIT', 'at 31 km/h', ['stop', 'seen', 'brake']),
        ([(R_, '+6 ms'), (S_, 'the reflex'), (B_, 'the AI')], 'AVOIDED', '0.4 m clear', ['stop', 'seen', 'brake'])],
    5: [([(R_, '+216 ms'), (S_, 'the AI'), (B_, 'the AI')], 'HIT', 'at 23 km/h', ['seen', 'brake']),
        ([(R_, '+216 ms'), (S_, 'the AI'), (B_, 'the AI')], 'HIT', 'at 23 km/h', ['seen', 'brake']),
        ([(R_, '+216 ms'), (S_, 'the AI'), (B_, 'the rule')], 'HIT', 'at 22 km/h', ['seen', 'brake']),
        ([(R_, '+4 ms'), (S_, 'the reflex'), (B_, 'the AI')], 'HIT', 'at 36 km/h', ['seen', 'brake'])],
}
# 4.4, scene 4: the stop ticks (Foresight late at 1.157 s, the others' watchdog at 1.257 s), and 4.4/7.2:
# the jumpy rule's phantom braking starts at its trigger (2.528 s in scene 2, 1.648 s in scene 3)
STOP4 = [1257, 1257, 1257, 1157]
HARD_V2 = {2: 2528, 3: 1648}
# 4.4, scene 4: the AIs' last command before the kill (adopted at 1.006 s) and their first after the restart
# (1.706 s)
CMD4 = (1006, 1706)
# src/common/fs_const.h: the AI's cycle and its latency (FS_P, FS_L), 0.1 s each
FS_P = FS_L = float.fromhex('0x1.999999999999ap-4')

WORD_ATTR = {'DRIVING': 'muted', 'BRAKING': 'magenta', 'HIT': 'block-red', 'AVOIDED': 'green',
             'DROVE ON': 'green', 'PHANTOM': 'block-amber', 'STOPPED': 'green', 'OFF THE ROAD': 'block-red',
             'SPUN': 'block-red'}
SRC_WORD = {'ai': 'the AI', 'rule': 'the rule', 'reflex': 'the reflex', 'loop': 'the loop',
            'stop': 'the controlled stop'}
ATTRS = {'ink', 'muted', 'magenta', 'green', 'amber', 'red', 'block-red', 'block-amber'}
EVENT_TYPES = {'hazard.appear', 'hazard.move', 'hazard.seen', 'react', 'steer.first', 'brake.first',
               'hard.start', 'hard.end', 'rule.trigger', 'rule.release', 'mode', 'reflex.adopt',
               'reflex.expired', 'cmd.adopt', 'ai.late', 'ai.watchdog', 'stop.start', 'ai.killed', 'ai.restart',
               'ai.first', 'slow.start', 'slow.end', 'show.end', 'end'}
SCENE_WIDE = {'ai.killed', 'ai.restart', 'ai.first', 'slow.start', 'slow.end', 'show.end'}
SOURCES = {'recorded from the C build on the host', 'recorded on QNX 8.0 under QEMU, in step mode'}


# ------------------------------------------------------------------------------------------- helpers

class Checks:
    def __init__(self):
        self.passed = self.failed = 0

    def check(self, name, ok, found=''):
        if ok:
            self.passed += 1
            print('  ok:   ' + name)
        else:
            self.failed += 1
            print('  FAIL: %s: %s' % (name, found))
        return ok

    @staticmethod
    def info(text):
        """information only (decision 34: S5's distances in ulp): counted neither as passed nor as failed"""
        print('  info: ' + text)


class CannotRun(Exception):
    pass


def llround(x):
    """C's llround: to the nearest integer, halves away from zero, exactly"""
    q = Fraction(x)
    n = math.floor(abs(q) + Fraction(1, 2))
    return n if q >= 0 else -n


def first_tick_at(t):
    """the first tick whose time k * DT is at or after t (fs_sched.h fs_first_tick_at)"""
    k = max(int(t / DT) - 3, 0)
    while k > 0 and (k - 1) * DT >= t:
        k -= 1
    while not (k * DT >= t):
        k += 1
    return k


def first_tick_when(t0, pred):
    """the first tick k >= 0 whose time k * DT satisfies pred, a predicate monotonic in t; the search starts
    three ticks before t0 / DT, as fs_sched.h's fs_first_tick_cycle and fs_first_tick_release do"""
    k = max(int(t0 / DT) - 3, 0)
    while k > 0 and pred((k - 1) * DT):
        k -= 1
    while not pred(k * DT):
        k += 1
    return k


def cmd_grid(blk):
    """the ticks at which the AI's commands are released in the scenario's run, from the scenario alone
    (src/common/fs_sched.h's rule, as src/sim/run.c applies it): the cycles are at next_cycle = phase, then
    next_cycle += P (accumulated, not multiplied); a cycle is due at the first tick with t >= next_cycle - 1e-9 and
    its output is released at the first tick with next_cycle + L <= t + 1e-9. The kill (PLAN.md 4.2, decision 19):
    at the first tick at or after the kill time the outputs not yet released are lost, and from that tick no cycle
    starts while next_cycle < the restart time. Returns (the release ticks before n_ticks, in order; the release
    ticks lost to the kill)"""
    n_ticks, phase = blk['n_ticks'], blk['phase']
    k_kill = first_tick_at(blk['kill'][0]) if blk['kill'] else n_ticks + 1
    out, lost, c = [], [], phase
    while True:
        k_due = first_tick_when(c, lambda t, c=c: t >= c - 1e-9)
        if k_due >= n_ticks:
            break
        k_rel = first_tick_when(c + FS_L, lambda t, c=c: c + FS_L <= t + 1e-9)
        dead = blk['kill'] is not None and k_due >= k_kill and c < blk['kill'][1]
        if dead or k_due < k_kill <= k_rel:
            lost.append(k_rel)
        elif k_rel < n_ticks:
            out.append(k_rel)
        c += FS_P
    return out, lost


def need(path):
    if not os.path.exists(path):
        raise CannotRun('missing ' + os.path.relpath(path, ROOT))
    return path


def read_scenarios(path, wanted):
    """the blocks of the scenario file for the (cls, seed) wanted: their text and what this test reads"""
    out, cur = {}, None
    with open(need(path)) as f:
        for line in f:
            tok = line.split()
            if not tok or line.startswith('#'):
                continue
            if tok[0] == 'scenario':
                key = (tok[1], int(tok[2]))
                cur = dict(lines=[line], cars=[], objs=[], kill=None) if key in wanted else None
                if cur is not None:
                    out[key] = cur
                continue
            if cur is None:
                continue
            cur['lines'].append(line)
            if tok[0] == 'car':
                cur['cars'].append([float.fromhex(x) for x in tok[1:5]])
            elif tok[0] == 'obj':
                # obj id x y r ux uy vmax acc v0 trig_dx trig_t travel appear (src/sim/scenario.c)
                h = lambda s: None if s == 'none' else float.fromhex(s)
                cur['objs'].append(dict(x=h(tok[2]), y=h(tok[3]), r=h(tok[4]), ux=h(tok[5]), uy=h(tok[6]),
                                        vmax=h(tok[7]), acc=h(tok[8]), v0=h(tok[9]), trig_dx=h(tok[10]),
                                        trig_t=h(tok[11]), travel=h(tok[12]), appear=tok[-1] == '1'))
            elif tok[0] == 'kill' and tok[1] != 'none':
                cur['kill'] = (float.fromhex(tok[1]), float.fromhex(tok[2]))
            elif tok[0] == 'onc':
                cur['onc'] = tok[1] != 'none'
                cur['onc_spec'] = (float.fromhex(tok[1]), float.fromhex(tok[2])) if tok[1] != 'none' else None
            elif tok[0] == 'x0':
                cur['x0'] = [float.fromhex(x) for x in tok[1:]]
            elif tok[0] == 'n_ticks':
                cur['n_ticks'] = int(tok[1])
            elif tok[0] == 'phase':
                cur['phase'] = float.fromhex(tok[1])
    return out


def read_reference(path):
    ref = {}
    with open(need(path)) as f:
        for line in f:
            if line.startswith('#'):
                continue
            tok = line.split()
            if len(tok) != 10:
                continue
            ref[(tok[0], int(tok[1]), tok[2])] = dict(end=tok[3], t_end=tok[4], impact=tok[5], hard=int(tok[6]),
                                                      b3=int(tok[7]), trig=tok[8], v_end=tok[9])
    return ref


def read_v2(path):
    recs = {}
    with gzip.open(need(path), 'rt') as f:
        for line in f:
            o = json.loads(line)
            if 'meta' in o:
                continue
            recs[(o['cls'], o['seed'], o['vehicle'])] = o
    return recs


def newest_stream():
    cands = []
    for p in glob.glob(os.path.join(ROOT, 'reports', 'scenes', '*.jsonl')) + \
            glob.glob(os.path.join(ROOT, 'reports', 'scenes', '*.jsonl.gz')):
        m = re.match(r'(host|qnx)-(\d{8})-', os.path.basename(p))
        if m:
            cands.append((m.group(2), os.path.getmtime(p), p))
    if not cands:
        raise CannotRun('no stream in reports/scenes (make scenes)')
    return max(cands)[2]


def plan_text():
    """PLAN.md's text, or None where it is not (the public copy of this repository, which does not carry the
    working plan; the three checks against it are then reported as not made, never as passed)"""
    path = os.path.join(ROOT, 'PLAN.md')
    if not os.path.exists(path):
        return None
    return open(path, encoding='utf-8').read()


def plan_sentence(raw):
    """PLAN.md 4.2's sentence on the AI's death, as written there (in bold)"""
    text = ' '.join(raw.split())
    m = re.search(r'\*\*(150 ms after the AI.s last command,.*?)\*\*', text)
    return m.group(1) if m else None


def fs_equiv_digests(scen, ref_path):
    """build/host/fs_equiv on the five scenarios: {(cls, seed, vehicle): (same, digest)}"""
    binp = os.path.join(ROOT, 'build', 'host', 'fs_equiv')
    if not os.access(binp, os.X_OK):
        raise CannotRun('build/host/fs_equiv is not built (make build/host/fs_equiv)')
    d = os.path.join(ROOT, 'build', 'scene-test')
    os.makedirs(d, exist_ok=True)
    path = os.path.join(d, 'five-scenarios.txt')
    with open(path, 'w') as f:
        for key in sorted(scen):
            f.writelines(scen[key]['lines'])
    procs = [subprocess.Popen([binp, path, ref_path, '--vehicles', v], stdout=subprocess.PIPE, text=True)
             for v in VEH]
    out = {}
    for p in procs:
        txt, _ = p.communicate()
        if p.returncode != 0:
            raise CannotRun('fs_equiv failed (exit %d)' % p.returncode)
        out.update(parse_equiv(txt))
    return out


def parse_equiv(txt):
    """fs_equiv's lines: {(cls, seed, vehicle): (same, digest, foresight's (ticks per mode 0 1 2 3 5, reflexes))}"""
    out = {}
    for line in txt.splitlines():
        m = re.match(r'run (\S+) (\d+) (\S+) (same|DIFF) .* digest=([0-9a-f]{16})', line)
        if m:
            mm_ = re.search(r' modes=(\d+)/(\d+)/(\d+)/(\d+)/(\d+) reflexes=(\d+)/(\d+)', line)
            counts = ([int(mm_.group(j)) for j in range(1, 6)], int(mm_.group(6))) if mm_ else None
            out[(m.group(1), int(m.group(2)), m.group(3))] = (m.group(4) == 'same', '0x' + m.group(5), counts)
    return out


def load_stream(path, ck):
    raw = gzip.open(path, 'rb').read() if path.endswith('.gz') else open(path, 'rb').read()
    lines = raw.split(b'\n')
    ck.check('S1 the stream ends with a newline', lines[-1] == b'', 'last line %r' % lines[-1][:60])
    if lines[-1] == b'':
        lines.pop()
    objs, bad_utf8, bad_json, bad_t, not_brace = [], [], [], [], []
    for i, b in enumerate(lines, 1):
        try:
            s = b.decode('utf-8', errors='strict')
        except UnicodeDecodeError:
            bad_utf8.append(i)
            continue
        if not s.startswith('{'):
            not_brace.append(i)
            continue
        try:
            o = json.loads(s)
        except ValueError:
            bad_json.append(i)
            continue
        if not isinstance(o, dict) or o.get('t') not in ('scene', 'frame', 'event'):
            bad_t.append(i)
            continue
        objs.append(o)
    ck.check('S1 every line is valid UTF-8', not bad_utf8, 'lines %s' % bad_utf8[:5])
    ck.check('S1 every line starts with {', not not_brace, 'lines %s' % not_brace[:5])
    ck.check('S1 every line is one JSON object', not bad_json, 'lines %s' % bad_json[:5])
    ck.check('S1 only scene, frame and event lines', not bad_t, 'lines %s' % bad_t[:5])
    sup = '²'.encode('utf-8')
    ck.check('S1 "²" appears as itself (its two UTF-8 bytes), never escaped or re-encoded',
             sup in raw and b'\\u00b2' not in raw and b'\\u00c2' not in raw and 'Â²'.encode() not in raw,
             'raw bytes: %d of it, %d escaped' % (raw.count(sup), raw.count(b'\\u00b2')))
    return objs, raw


# --------------------------------------------------------------------------------------------- checks

def ai_state(k, kill):
    if kill is None:
        return 'RUNNING'
    if kill['tick'] <= k < kill['restart_tick']:
        return 'KILLED'
    if kill['restart_tick'] <= k < kill['first_cmd_tick']:
        return 'RESTARTING'
    return 'RUNNING'


def t_hz_of(r):
    """run.py: t0 = min(t_det, t_zone) over those that exist (the first if equal), else t_onset; then
    min(t0, t_onset); with the sensor that gave it"""
    cand = [(r.get('t_det'), 'track'), (r.get('t_zone'), 'zone')]
    cand = [c for c in cand if c[0] is not None]
    if cand:
        t0, how = cand[0]
        for c in cand[1:]:
            if c[0] < t0:
                t0, how = c
    elif r.get('t_onset') is not None:
        t0, how = r['t_onset'], 'onset'
    else:
        return None, None
    if r.get('t_onset') is not None and r['t_onset'] < t0:
        t0, how = r['t_onset'], 'onset'
    return t0, how


def ms_of(x):
    return None if x is None else round(x * 1000)


def ulps(got, want):
    """how far apart two pairs of hexadecimal floats are, in units in the last place"""
    import struct
    out = []
    for g, w in zip(got, want):
        try:
            a = struct.unpack('<q', struct.pack('<d', float.fromhex(g)))[0]
            b = struct.unpack('<q', struct.pack('<d', float.fromhex(w)))[0]
            out.append('%d ulp' % abs(a - b))
        except (TypeError, ValueError):
            out.append('?')
    return ', '.join(out)


def is_hex_float(s):
    """a hexadecimal-float string as C's "%a" writes it (3.1)"""
    try:
        return isinstance(s, str) and s.lower().startswith(('0x', '-0x')) and math.isfinite(float.fromhex(s))
    except ValueError:
        return False


def check_scene(ck, idx, sc, sd, scen, ref, v2, equiv, equiv_file):
    s = sc['scene']
    lines = sc['lines']
    tag = 'scene %d' % sd['scene']
    key = (sd['cls'], sd['seed'])
    blk = scen[key]
    recs = [v2.get((sd['cls'], sd['seed'], v)) for v in VEH]
    refs = [ref.get((sd['cls'], sd['seed'], v)) for v in VEH]
    if not ck.check('%s: the reference records exist' % tag, all(recs) and all(refs), 'missing'):
        return

    # ---------------------------------------------------------------- S2: the scene line
    want = dict(t='scene', demo='foresight', scene=sd['scene'], of=5, seed=sd['seed'], cls=sd['cls'],
                hazard=sd['hazard'], title=sd['title'], common=sd['common'],
                common_src='feasibility/results/v2-final.jsonl.gz, the rule of viewer/DESIGN.md 4.1',
                rates_src='feasibility/RESULTS-3.md lines 424-425 (failures by vehicle) and 118-124 (phantom '
                          'braking at -5 m/s²)',
                vehicles=[{'key': 'v%d' % i, 'ref': VEH[i]} for i in range(4)], frame_ticks=5)
    for k, v in want.items():
        ck.check('S2 %s: %s' % (tag, k), s.get(k) == v, 'found %r' % (s.get(k),))
    ck.check('S2 %s: a recording, not the fixture' % tag, not s.get('fixture'), 'fixture %r' % s.get('fixture'))
    ck.check('S2 %s: source' % tag, s.get('source') in SOURCES, 'found %r' % s.get('source'))
    x_h = blk['objs'][0]['x']
    s0 = x_h - 40.0
    win = s.get('window') or {}
    ck.check('S2 %s: the window (s0 = the hazard x - 40 m, 50 m long)' % tag,
             win == {'s0_mm': llround(s0 * 1000), 's0_hex': s0.hex(), 'len_mm': 50000}, 'found %r' % win)
    parked = [[llround((c[0] - s0) * 1000), llround((c[1] - s0) * 1000), llround(c[2] * 1000), llround(c[3] * 1000)]
              for c in blk['cars'] if c[1] > s0 - 5.0 and c[0] < s0 + 55.0]
    ck.check('S2 %s: the parked cars from -5 to 55 m' % tag, s.get('parked') == parked,
             'found %d cars, expected %d' % (len(s.get('parked') or []), len(parked)))
    lab = expected_labels(sd, s.get('source', ''))
    got = s.get('labels') or {}
    diff = sorted(k for k in set(lab) | set(got) if lab.get(k) != got.get(k))
    ck.check('S2 %s: every fixed label exactly as DESIGN.md 2.4 to 2.7, 4.1, 4.3' % tag, not diff,
             '; '.join('%s: %r, expected %r' % (k, got.get(k), lab.get(k)) for k in diff[:4]))

    events = [o for o in lines if o['t'] == 'event']
    frames = [o for o in lines if o['t'] == 'frame']
    ev = lambda typ, veh=None: [e for e in events if e.get('type') == typ and (veh is None or e.get('veh') == veh)]

    # the kill: from the scenario's times
    kill = s.get('kill')
    adopt = sorted({e['tick'] for e in ev('cmd.adopt')})
    kill_times = None
    if blk['kill'] is None:
        ck.check('S2 %s: kill is null' % tag, kill is None, 'found %r' % (kill,))
    else:
        t_kill, t_restart = blk['kill']
        k_kill, k_rs = first_tick_at(t_kill), first_tick_at(t_restart)
        first = min([a for a in adopt if a >= k_rs], default=None)
        wk = {'tick': k_kill, 'restart_tick': k_rs, 'first_cmd_tick': first, 't_kill_hex': t_kill.hex(),
              't_restart_hex': t_restart.hex()}
        ck.check('S2 %s: the kill, from the scenario (ticks at or after its times; the first command adopted '
                 'after the restart)' % tag, kill == wk, 'found %r, expected %r' % (kill, wk))
        kill_times = (t_kill, t_restart, (first or 0) * DT)
    # the hazard first sensed in the scene: the earliest t_hz of the four records (v2-final.jsonl.gz)
    hz_times = [t_hz_of(r)[0] for r in recs if t_hz_of(r)[0] is not None]
    pan = expected_panel(sd, s.get('source', ''), kill_times, min(hz_times) if hz_times else None)
    got = s.get('panel') or {}
    diff = sorted(k for k in set(pan) | set(got) if pan.get(k) != got.get(k))
    ck.check('S12 %s: the panel texts exactly as DESIGN.md 5' % tag, not diff,
             '; '.join('%s: %r, expected %r' % (k, got.get(k), pan.get(k)) for k in diff[:4]))
    # decision 22: p.c5 reports equivalence, so it reports seed 3050010 with decision 19's explanation; both the
    # stream's p.c5 and the wording this test expects (DESIGN.md 5.3) must say it
    c5 = (got.get('p.c5') or [''])[0]
    c5w = pan['p.c5'][0]
    ck.check('S12 %s: p.c5 names kill 3050010 and decision 19\'s reason (a killed AI cannot deliver a cycle begun '
             'in the kill\'s tick), as decision 22 asks' % tag,
             isinstance(c5, str) and all(w in c5 and w in c5w for w in C5_3050010),
             'missing %r in the stream\'s p.c5, %r in the wording expected' % (
                 [w for w in C5_3050010 if not (isinstance(c5, str) and w in c5)], [w for w in C5_3050010 if w not in c5w]))
    # decision 22 for foot.right, which reports equivalence on the sheet: it names kill 3050010 and points to the
    # panel's explanation (p.c5); both the stream's foot.right and the wording this test expects (DESIGN.md 2.7)
    fr = ((s.get('labels') or {}).get('foot.right') or [''])[0]
    frw = expected_labels(sd, s.get('source', ''))['foot.right'][0]
    ck.check('S12 %s: foot.right names kill 3050010 and points to the panel\'s explanation, as decision 22 asks'
             % tag, isinstance(fr, str) and all(w in fr and w in frw for w in FOOT_3050010),
             'stream %r, expected %r' % (fr, frw))

    # ---------------------------------------------------------------- S3: frames
    show_end = s.get('show_end')
    slow = s.get('slow')
    end_frames = [f for f in frames if f.get('why') == 'end']
    ck.check('S3 %s: exactly one end frame, the last frame, at show_end' % tag,
             len(end_frames) == 1 and frames and frames[-1] is end_frames[0] and end_frames[0]['tick'] == show_end,
             'end frames at %s, show_end %r' % ([f['tick'] for f in end_frames], show_end))
    ck.check('S3 %s: frames numbered from 1, consecutive' % tag,
             [f.get('n') for f in frames] == list(range(1, len(frames) + 1)), 'n: %s ...' %
             [f.get('n') for f in frames][:5])
    ticks = [o['tick'] for o in lines]
    ck.check('S3/S4 %s: frame and event ticks in order (non-decreasing)' % tag,
             all(a <= b for a, b in zip(ticks, ticks[1:])),
             'first out of order at line %s' % next((i for i, (a, b) in enumerate(zip(ticks, ticks[1:])) if a > b),
                                                    None))
    ev_ticks = {e['tick'] for e in events}
    tick_frames = [f for f in frames if f.get('why') != 'end']
    want_ticks = sorted({k for k in range(0, (show_end or 0) + 1, 5)} | {t for t in ev_ticks if t <= (show_end or 0)})
    got_ticks = [f['tick'] for f in tick_frames]
    ck.check('S3 %s: a frame at every 5th tick from 0 to show_end and at every event tick up to it, one each'
             % tag, got_ticks == want_ticks,
             '%d frames, expected %d; first difference %r' % (len(got_ticks), len(want_ticks), next(
                 ((a, b) for a, b in zip(got_ticks, want_ticks) if a != b), None)))
    ck.check('S3 %s: why is event exactly at the ticks with events' % tag,
             all(f.get('why') == ('event' if f['tick'] in ev_ticks else 'tick') for f in tick_frames),
             [(f['tick'], f.get('why')) for f in tick_frames
              if f.get('why') != ('event' if f['tick'] in ev_ticks else 'tick')][:4])
    # events before the frame of their tick; after the end frame only events after show_end
    order_ok, after_ok = True, True
    end_pos = lines.index(end_frames[0]) if end_frames else len(lines)
    for i, o in enumerate(lines):
        if o['t'] != 'event':
            continue
        if o['tick'] <= (show_end or 0):
            nxt = next((x for x in lines[i + 1:] if x['t'] == 'frame'), None)
            if i > end_pos or not nxt or nxt['tick'] != o['tick']:
                order_ok = False
        elif i < end_pos:
            after_ok = False
    ck.check('S3 %s: each event up to show_end comes just before the frame of its tick' % tag, order_ok, 'no')
    ck.check('S3 %s: the events after show_end come after the end frame' % tag, after_ok, 'no')
    # show_end: the first tick at which every vehicle has ended or has its front at or beyond 50 m
    def done(f):
        return all(v.get('end') != '' or v.get('f', -10 ** 9) >= 50000 for v in f['veh'])
    at_end = [f for f in tick_frames if f['tick'] == show_end]
    ck.check('S3 %s: show_end obeys its rule (every vehicle ended or at 50 m there, not at any frame before)'
             % tag, at_end and done(at_end[0]) and not any(done(f) for f in tick_frames if f['tick'] < show_end),
             'show_end %r' % show_end)
    ck.check('S3 %s: show.end event at show_end' % tag, [e['tick'] for e in ev('show.end')] == [show_end],
             [e['tick'] for e in ev('show.end')])
    # the end frame: the same picture as the last tick frame, the outcome words, no AI texts
    if end_frames and at_end:
        ef, lf = end_frames[0], at_end[0]
        ck.check('S3 %s: the end frame shows the vehicles as the frame at show_end' % tag, ef['veh'] == lf['veh'],
                 'differs')
        et = ef.get('texts', {})
        ck.check('S3 %s: the end frame: finished, no AI texts, slow 0, AI bar 0' % tag,
                 et.get('top.left') == ['finished', 'muted'] and 'top.ai' not in et and 'top.due' not in et and
                 ef.get('slow') == 0 and ef.get('nums') == {'ai_bar': 0, 'ai_out': 0},
                 'top.left %r, slow %r, nums %r' % (et.get('top.left'), ef.get('slow'), ef.get('nums')))

    # ---------------------------------------------------------------- the slow window (4.2)
    seen_ticks = [e['tick'] for e in ev('hazard.seen')]
    k_seen = min(seen_ticks) if seen_ticks else None
    if sd['scene'] == 2:
        hs = ev('hard.start', 2)
        ka = kb = hs[0]['tick'] if hs else None
    elif sd['scene'] == 4:
        ka, kb = (kill or {}).get('tick'), k_seen
    else:
        ka = kb = k_seen
    rule_slow = [ka - 100, kb + 500] if ka is not None and kb is not None else None
    ck.check('S3 %s: the slow window by the rule of 4.2, and as DESIGN.md gives it' % tag,
             slow == rule_slow == sd['slow'], 'found %r, by the rule %r, DESIGN %r' % (slow, rule_slow, sd['slow']))
    ck.check('S3 %s: slow.start and slow.end at the window' % tag,
             [e['tick'] for e in ev('slow.start')] == [sd['slow'][0]] and
             [e['tick'] for e in ev('slow.end')] == [sd['slow'][1]], 'found %s %s' % (
                 [e['tick'] for e in ev('slow.start')], [e['tick'] for e in ev('slow.end')]))
    ck.check('S3 %s: each frame\'s slow flag follows the window' % tag,
             all(f.get('slow') == (1 if sd['slow'][0] <= f['tick'] <= sd['slow'][1] else 0) for f in tick_frames),
             [f['tick'] for f in tick_frames if f.get('slow') != (1 if sd['slow'][0] <= f['tick'] <= sd['slow'][1]
                                                                  else 0)][:4])

    # the end frame's outcome words, for S8's how-common line (decision 38: it describes what is on screen)
    if end_frames:
        sc['shown'] = [(end_frames[0].get('texts', {}).get('v%d.word' % i) or [None])[0] for i in range(4)]

    # ---------------------------------------------------------------- S4, S5, S6, S7, S11: per vehicle
    end_ev = {}
    for i, v in enumerate(VEH):
        r, x = recs[i], refs[i]
        vt = '%s %s' % (tag, v)
        ends = ev('end', i)
        if not ck.check('S4 %s: one end event' % vt, len(ends) == 1, '%d' % len(ends)):
            continue
        e = end_ev[i] = ends[0]
        t_end = float.fromhex(x['t_end'])
        ck.check('S4 %s: end event at its true tick, round(t_end / DT)' % vt, e['tick'] == round(t_end / DT),
                 'tick %r, t_end %r' % (e['tick'], t_end))
        # S5: character for character with the reference's line
        trig = None if x['trig'] == 'none' else x['trig']
        got5 = (e.get('end'), e.get('t_end_hex'), e.get('hard_ms'), e.get('brake3_ms'), e.get('trig_hex'))
        want5 = (x['end'], x['t_end'], x['hard'], x['b3'], trig)
        ck.check('S5 %s: end, t_end, hard_ms, brake3_ms, trig equal reference-equiv.txt, character for character'
                 % vt, got5 == want5, 'found %r, expected %r' % (got5, want5))
        got5b, want5b = (e.get('impact_hex'), e.get('v_end_hex')), (x['impact'], x['v_end'])
        ck.check('S5 %s: impact_hex and v_end_hex are hexadecimal floats (3.1)' % vt,
                 all(is_hex_float(g) for g in got5b), 'found %r' % (got5b,))
        imp = float.fromhex(got5b[0]) if is_hex_float(got5b[0]) else None
        same64 = e.get('end') == x['end'] and e.get('t_end_hex') == x['t_end'] and imp is not None and \
            (x['end'] == 'ok' or abs(imp - float.fromhex(x['impact'])) <= 0.01)
        # the user's decision 34 (Q-B1): PLAN.md 6.4's definition decides (the check below); how far the impact and
        # the final speed are from the reference's, in units in the last place, is printed as information only
        ck.info('S5 %s: impact %s, v_end %s from reference-equiv.txt (information; PLAN.md 6.4 decides)'
                % ((vt,) + tuple(ulps([g], [w]) for g, w in zip(got5b, want5b))))
        ck.check('S5 %s: the same outcome as PLAN.md 6.4 defines it (the end, its tick, the impact within 0.01 m/s)'
                 % vt, same64, 'found %r %r %r' % (e.get('end'), e.get('t_end_hex'), e.get('impact_hex')))
        # S6: the record's reaction times, t_hz and min_clear
        t_hz, how = t_hz_of(r)
        k0 = None if t_hz is None else round(t_hz / DT)
        got6 = (e.get('react_ms'), e.get('react_brake_ms'), e.get('react_steer_ms'), e.get('t_hz_tick'),
                e.get('min_clear_mm'))
        want6 = (ms_of(r.get('react')), ms_of(r.get('react_brake')), ms_of(r.get('react_steer')), ms_of(r.get('t_hz')),
                 round(r['min_clear'] * 1000))
        ck.check('S6 %s: react, react_brake, react_steer, t_hz, min_clear equal v2-final.jsonl.gz' % vt,
                 got6 == want6, 'found %r, expected %r' % (got6, want6))
        ck.check('S6 %s: t_hz as run.py computes it from t_det, t_zone, t_onset' % vt,
                 (t_hz is None and r.get('t_hz') is None) or t_hz == r.get('t_hz'), '%r %r' % (t_hz, r.get('t_hz')))
        # S7: the outcome's word and detail, rebuilt from the reference's values
        end = x['end']
        impact, v_end = float.fromhex(x['impact']), float.fromhex(x['v_end'])
        if end in ('object', 'parked', 'oncoming'):
            word = 'HIT'
            detail = {'object': 'at %.0f km/h', 'parked': 'a parked car at %.0f km/h',
                      'oncoming': 'the oncoming car at %.0f km/h'}[end] % (impact * 3.6)
        elif end in ('road', 'spin'):
            word, detail = ('OFF THE ROAD' if end == 'road' else 'SPUN'), 'at %.0f km/h' % (impact * 3.6)
        elif sd['cls'] in HAZARD_CLS:
            word, detail = 'AVOIDED', '%.1f m clear' % r['min_clear']
            if r.get('stop_dist') is not None:
                word, detail = 'STOPPED', None
        elif x['hard'] >= 20:
            word, detail = 'PHANTOM', 'braked %d ms for no one' % x['hard']
        else:
            word, detail = 'DROVE ON', '%.0f km/h' % (v_end * 3.6)
        ck.check('S7 %s: the end event\'s word and detail, rebuilt from the reference' % vt,
                 e.get('word') == word and (detail is None or e.get('detail') == detail),
                 'found %r %r, expected %r %r' % (e.get('word'), e.get('detail'), word, detail))
        _, w44, d44, _ = END44[sd['scene']][i]
        ck.check('S7 %s: and DESIGN.md 4.4\'s' % vt, (word, detail) == (w44, d44),
                 'rebuilt %r %r, 4.4 %r %r' % (word, detail, w44, d44))
        if end_frames:
            et = end_frames[0].get('texts', {})
            ck.check('S7 %s: the end frame\'s word and detail' % vt,
                     et.get('v%d.word' % i) == [word, WORD_ATTR[word]] and et.get('v%d.detail' % i) == [detail, 'ink'],
                     'found %r %r' % (et.get('v%d.word' % i), et.get('v%d.detail' % i)))
        # S11: the digest of the run equals fs_equiv's
        eq = equiv.get((sd['cls'], sd['seed'], v))
        ck.check('S11 %s: digest equals fs_equiv\'s on the same scenario, and fs_equiv calls it the same' % vt,
                 eq is not None and eq[0] and e.get('digest') == eq[1],
                 'stream %r, fs_equiv %r' % (e.get('digest'), eq))
        if equiv_file is not None:
            eqf = equiv_file.get((sd['cls'], sd['seed'], v))
            ck.check('S11 %s: digest equals build/equiv-host.txt\'s' % vt, eqf is not None and e.get('digest') == eqf[1],
                     'stream %r, equiv-host.txt %r' % (e.get('digest'), eqf))
        # S4: the events the reference implies, at the reference's ticks
        hs = ev('hazard.seen', i)
        if t_hz is None:
            ck.check('S4 %s: no hazard.seen (never sensed)' % vt, not hs, hs)
        else:
            ck.check('S4 %s: hazard.seen at round(t_hz / DT), by the sensor that gave t_hz' % vt,
                     len(hs) == 1 and hs[0]['tick'] == k0 and hs[0].get('how') == how,
                     'found %r, expected tick %d how %s' % ([(h['tick'], h.get('how')) for h in hs], k0, how))
        for typ, fld in (('react', 'react'), ('steer.first', 'react_steer'), ('brake.first', 'react_brake')):
            es = ev(typ, i)
            ms = ms_of(r.get(fld))
            if ms is None:
                ck.check('S4 %s: no %s (none in the reference)' % (vt, typ), not es, es)
            else:
                ck.check('S4 %s: %s at t_hz + %d ms, with ms %d' % (vt, typ, ms, ms),
                         len(es) == 1 and es[0]['tick'] == k0 + ms and es[0].get('ms') == ms,
                         [(x_['tick'], x_.get('ms')) for x_ in es])
        re_ = ev('react', i)
        if re_ and r.get('react') is not None:
            w = re_[0].get('what')
            brakes = w in ('brake', 'both')
            okw = w in ('brake', 'steer', 'both') and brakes == (r.get('react_brake') == r.get('react')) and \
                (r.get('react_steer') != r.get('react') or w in ('steer', 'both'))
            ck.check('S4 %s: react\'s what agrees with the reference (a brake part exactly when react_brake is '
                     'react; a steer part when react_steer is)' % vt, okw, 'what %r' % w)
        for typ in ('steer.first', 'brake.first', 'hard.start'):
            for x_ in ev(typ, i):
                ck.check('S4 %s: %s at tick %d by a source word' % (vt, typ, x_['tick']), x_.get('by') in SRC_WORD,
                         x_.get('by'))
        for x_ in ev('hard.end', i):
            ck.check('S4 %s: hard.end at tick %d with a_min at -5 m/s² or below' % (vt, x_['tick']),
                     isinstance(x_.get('a_min'), int) and x_['a_min'] <= -5000, x_.get('a_min'))
        # hard braking: runs of 20 ticks or more; the longest is hard_ms
        st, en = ev('hard.start', i), ev('hard.end', i)
        runs = [b['tick'] - a['tick'] + 1 for a, b in zip(st, en)]
        ck.check('S4 %s: hard.start and hard.end pair up, each run 20 ticks or more, the longest hard_ms' % vt,
                 len(st) == len(en) and all(n >= 20 for n in runs) and
                 (max(runs, default=0) == x['hard'] if x['hard'] >= 20 else not runs),
                 'runs %r, hard_ms %d' % (runs, x['hard']))
        if sd['scene'] in HARD_V2 and i == 2:
            ck.check('S4 %s: the jumpy rule\'s hard braking starts at its trigger, tick %d' % (vt, HARD_V2[sd['scene']]),
                     bool(st) and st[0]['tick'] == HARD_V2[sd['scene']], [a['tick'] for a in st])
        if i in (1, 2):
            tr, rl = ev('rule.trigger', i), ev('rule.release', i)
            ck.check('S4 %s: rule triggers and releases alternate' % vt,
                     len(tr) - len(rl) in (0, 1) and all(a['tick'] < b['tick'] for a, b in zip(tr, rl)),
                     '%r %r' % ([a['tick'] for a in tr], [b['tick'] for b in rl]))
            if x['trig'] != 'none':
                ck.check('S4 %s: the first rule.trigger at the reference\'s trig' % vt,
                         bool(tr) and tr[0]['tick'] == round(float.fromhex(x['trig']) / DT), [a['tick'] for a in tr])
        if sd['cls'] == 'kill':
            ss = ev('stop.start', i)
            ck.check('S4 %s: stop.start at tick %d (DESIGN.md 4.4)' % (vt, STOP4[i]),
                     bool(ss) and ss[0]['tick'] == STOP4[i], [a['tick'] for a in ss])
        ck.check('S4 %s: cmd.adopt events' % vt, len(ev('cmd.adopt', i)) > 0, 'none')
        if i == 3:
            eqm = equiv.get((sd['cls'], sd['seed'], v))
            counts = eqm[2] if eqm else None
            ck.check('S4 %s: reflex.adopt events, as many as fs_equiv counts reflexes' % vt,
                     counts is not None and len(ev('reflex.adopt', 3)) == counts[1] > 0,
                     '%d events, fs_equiv %r' % (len(ev('reflex.adopt', 3)), counts))
            # the ticks in each mode, from the mode events, equal the loop's own counts (fs_equiv's modes=)
            m0 = frames[0]['veh'][3].get('mode') if frames and frames[0].get('tick') == 0 else None
            per_mode, cur, last = {}, m0, 0
            ok_from = True
            for me in ev('mode', 3):
                ok_from &= me.get('from') == cur
                per_mode[cur] = per_mode.get(cur, 0) + me['tick'] - last
                cur, last = me.get('mode'), me['tick']
            per_mode[cur] = per_mode.get(cur, 0) + e['tick'] - last
            got_m = [per_mode.get(m, 0) for m in (0, 1, 2, 3, 5)]
            ck.check('S4 %s: the mode events chain (each from the mode before), and the ticks in each mode equal '
                     'the loop\'s counts' % vt, counts is not None and ok_from and got_m == counts[0],
                     'from the events %r, fs_equiv %r' % (got_m, counts and counts[0]))
    if sd['cls'] == 'kill':
        for typ in ('ai.killed', 'ai.restart', 'ai.first'):
            ck.check('S4 %s: one %s event, at the kill\'s tick' % (tag, typ),
                     [e['tick'] for e in ev(typ)] == [kill[{'ai.killed': 'tick', 'ai.restart': 'restart_tick',
                                                             'ai.first': 'first_cmd_tick'}[typ]]],
                     [e['tick'] for e in ev(typ)])
    else:
        ck.check('S4 %s: no AI death events' % tag, not ev('ai.killed') and not ev('ai.restart') and not ev('ai.first'),
                 'found some')
    unknown = sorted({e.get('type') for e in events} - EVENT_TYPES)
    ck.check('S4 %s: only the event types of DESIGN.md 3.4' % tag, not unknown, unknown)
    badveh = [e for e in events if (e.get('type') in SCENE_WIDE) != (e.get('veh') == -1) or e.get('veh') not in
              (-1, 0, 1, 2, 3)]
    ck.check('S4 %s: veh -1 exactly for the scene-wide events' % tag, not badveh, badveh[:3])

    # ---------------------------------------------------------------- S9: the AI's commands and states
    per = [sorted(e['tick'] for e in ev('cmd.adopt', i)) for i in range(4)]
    endt = [end_ev[i]['tick'] if i in end_ev else 10 ** 9 for i in range(4)]
    same = all(per[i] == [a for a in adopt if a < endt[i]] for i in range(4))
    ck.check('S9 %s: cmd.adopt at the same ticks for the four vehicles, while each runs' % tag, same,
             [len(p) for p in per])
    # the AI's cycle: a command every 100 ticks while it runs (FS_P); only the outage may part two of them
    gaps = [(a, b) for a, b in zip(adopt, adopt[1:])
            if b - a != PERIOD and not (kill and a < kill['tick'] <= b)]
    ck.check('S9 %s: while the AI runs, a command every %d ticks (its cycle)' % (tag, PERIOD), not gaps and adopt,
             gaps[:3] if adopt else 'no cmd.adopt')
    # the grid itself, from the scenario (its phase, n_ticks and kill) by fs_sched.h's rule, never from the stream:
    # the commands adopted are exactly the release ticks of the AI's cycles that the kill did not lose, up to the
    # last vehicle's end (a vehicle's events end before its end tick)
    grid, lost = cmd_grid(blk)
    want_adopt = [g for g in grid if g < max(endt)]
    ck.check('S9 %s: the cmd.adopt ticks are the release ticks of the AI\'s cycles from the scenario\'s phase '
             '(src/common/fs_sched.h), none lost to the kill' % tag, adopt == want_adopt,
             'stream %s ... (%d), from the phase %s ... (%d); not on the grid %s, missing %s, lost to the kill %s' % (
                 adopt[:4], len(adopt), want_adopt[:4], len(want_adopt), sorted(set(adopt) - set(want_adopt))[:4],
                 sorted(set(want_adopt) - set(adopt))[:4], sorted(set(adopt) & set(lost))[:4]))
    if kill:
        first_g = min([g for g in grid if g >= kill['restart_tick']], default=None)
        last_g = max([g for g in grid if g < kill['tick']], default=None)
        ck.check('S9 %s: the first command after the restart (kill.first_cmd_tick, ai.first, p.c9) is the grid\'s'
                 % tag, kill.get('first_cmd_tick') == first_g and first_g is not None,
                 'first_cmd_tick %r, the grid\'s %r' % (kill.get('first_cmd_tick'), first_g))
        if sd['scene'] == 4:
            last_a = max([a for a in adopt if a < kill['tick']], default=None)
            ck.check('S9 %s: the last command before the kill at tick %d and the first after the restart at %d '
                     '(DESIGN.md 4.4)' % (tag, CMD4[0], CMD4[1]),
                     (last_a, kill.get('first_cmd_tick')) == CMD4 and (last_g, first_g) == CMD4,
                     'stream %r, the grid %r' % ((last_a, kill.get('first_cmd_tick')), (last_g, first_g)))
    bad_due, bad_ai = [], []
    for f in tick_frames:
        k = f['tick']
        st = ai_state(k, kill)
        t = f.get('texts', {})
        nxt = min([a for a in adopt if a > k], default=None)
        due = None if nxt is None else nxt - k
        last = max([a for a in adopt if a <= k], default=None)
        lost = kill and k < kill['tick'] and (nxt is None or kill['tick'] <= nxt)
        if st == 'RUNNING' and last is not None and (nxt is None or lost) and any(k <= n_ for n_ in endt):
            # the running AI's next command is due one cycle after its last (DESIGN 3.5). A kill loses it, and a
            # run can end before it: then the next command adopted (after the restart, or none) is not the one
            # the top line counts down to
            due = last + PERIOD - k
        want_ai = {'RUNNING': ['next AI command', 'muted'], 'KILLED': ['AI killed', 'red'],
                   'RESTARTING': ['AI restarting', 'muted']}[st]
        want_due = ['in %d ms' % due, 'ink'] if st != 'KILLED' and due is not None else None
        want_bar = max(0, min(1000, (100 - due) * 10)) if st == 'RUNNING' and due is not None else 0
        want_nums = {'ai_bar': want_bar, 'ai_out': 1 if st != 'RUNNING' else 0}
        if t.get('top.due') != want_due or f.get('nums') != want_nums:
            bad_due.append((k, t.get('top.due'), f.get('nums'), want_due, want_nums))
        if t.get('top.ai') != want_ai or any(v.get('ai') != st for v in f['veh']):
            bad_ai.append((k, t.get('top.ai'), st))
    ck.check('S9 %s: top.due and nums.ai_bar follow the cmd.adopt ticks' % tag, not bad_due, bad_due[:2])
    if kill:
        dead = [a for a in adopt if kill['tick'] <= a < (kill.get('first_cmd_tick') or 10 ** 9)]
        ck.check('S9 %s: no command adopted from the kill until the first after the restart' % tag, not dead, dead)
    ck.check('S9 %s: the AI\'s state words follow ai.killed, ai.restart, ai.first' % tag, not bad_ai, bad_ai[:2])

    # ---------------------------------------------------------------- the frames follow the events
    hz_word = sd['hazard']
    bad = {'left': [], 'word': [], 'speed': [], 'end': [], 'ticks': [], 'mode': [], 'hz': [], 'stats': [],
           'keys': [], 'veh': []}
    seen_ev = {i: ev('hazard.seen', i) for i in range(4)}
    mode_ev = ev('mode', 3)
    frame_at = {f['tick']: f for f in tick_frames}
    # each vehicle's strip ticks, from the events (m from the event, or the frame at its tick)
    strip = {}
    for i in range(4):
        lst = []
        if seen_ev[i]:
            lst.append((seen_ev[i][0]['tick'], 2, seen_ev[i][0].get('m_mm'), 'seen'))
        bf = ev('brake.first', i)
        if bf:
            lst.append((bf[0]['tick'], 3, bf[0].get('m_mm'), 'brake'))
        ss = ev('stop.start', i)
        if ss:
            lst.append((ss[0]['tick'], 0, ss[0].get('m_mm'), 'stop'))
        k_s = seen_ev[i][0]['tick'] if seen_ev[i] else None
        ph = [h for h in ev('hard.start', i) if k_s is None or h['tick'] < k_s]
        if ph and ph[0]['tick'] in frame_at:
            lst.append((ph[0]['tick'], 1, frame_at[ph[0]['tick']]['veh'][i].get('f'), 'phantom'))
        strip[i] = sorted(lst)
        for tk, _, m, _k in lst:
            fr = frame_at.get(tk)
            if tk <= show_end and (fr is None or fr['veh'][i].get('f') != m):
                bad['ticks'].append(('m_mm', i, tk, m))
    for f in tick_frames:
        k = f['tick']
        t = f.get('texts', {})
        want_left = ('%s not seen' % hz_word) if k_seen is None or k < k_seen else \
            '%s seen +%.2f s' % (hz_word, (k - k_seen) / 1000.0)
        if t.get('top.left') != [want_left, 'muted']:
            bad['left'].append((k, t.get('top.left'), want_left))
        if len(f.get('veh', [])) != 4:
            bad['veh'].append(k)
            continue
        for i, vv in enumerate(f['veh']):
            ended = i in end_ev and k >= end_ev[i]['tick']
            want_end = end_ev[i].get('end') if ended else ''
            if vv.get('end') != want_end or vv.get('hit') != (1 if ended and want_end in ('object', 'parked',
                                                                                         'oncoming') else 0):
                bad['end'].append((k, i, vv.get('end'), vv.get('hit')))
            w = t.get('v%d.word' % i)
            if not ended:
                want_w = ['BRAKING', 'magenta'] if vv.get('brk') == 1 else ['DRIVING', 'muted']
                if w != want_w or (vv.get('brk') == 1) != (vv.get('a', 0) <= -1000 and vv.get('brk') == 1) or \
                        (vv.get('a', 0) <= -1001 and vv.get('brk') != 1):
                    bad['word'].append((k, i, w, vv.get('brk'), vv.get('a')))
                det = t.get('v%d.detail' % i)
                if not det or not re.fullmatch(r'\d+ km/h', det[0]) or det[1] != 'ink':
                    bad['word'].append((k, i, det))
                elif not isinstance(vv.get('v'), int) or \
                        abs(int(det[0].split()[0]) - vv['v'] * 3.6 / 1000.0) > 0.5 + 3.6 * 0.5 / 1000.0 + 1e-9:
                    # DESIGN 3.5: "%.0f km/h" of v * 3.6; the frame's v is that speed in mm/s, rounded, so the
                    # two can differ by the rounding of each, never more
                    bad['speed'].append((k, i, det[0], vv.get('v')))
            elif end_ev[i].get('end') != 'ok' and (
                    w != [end_ev[i].get('word'), WORD_ATTR.get(end_ev[i].get('word'))] or
                    t.get('v%d.detail' % i) != [end_ev[i].get('detail'), 'ink']):
                bad['word'].append((k, i, w, t.get('v%d.detail' % i)))
            want_strip = [[m, kind] for tk, _, m, kind in strip[i] if tk <= k]
            if vv.get('ticks') != want_strip:
                bad['ticks'].append((k, i, vv.get('ticks'), want_strip))
            hz = vv.get('hz') or []
            if len(hz) != 1 or hz[0][0] != hz_word or hz[0][3] not in (0, 1, 2, 3):
                bad['hz'].append((k, i, hz))
            else:
                st_ = hz[0][3]
                appear = ev('hazard.appear', i)
                want_hit = ended and want_end == 'object'
                if (st_ == 3) != want_hit or (appear and (st_ == 0) != (k < appear[0]['tick'])) or \
                        (not appear and st_ == 0):
                    bad['hz'].append((k, i, st_))
            if i == 3 and mode_ev:
                prior = [m for m in mode_ev if m['tick'] <= k]
                want_mode = prior[-1]['mode'] if prior else mode_ev[0].get('from')
                if vv.get('mode') != want_mode:
                    bad['mode'].append((k, vv.get('mode'), want_mode))
            elif i != 3 and vv.get('mode') != -1:
                bad['mode'].append((k, i, vv.get('mode')))
            if vv.get('src') not in SRC_WORD or (i != 3 and vv.get('rx') != '') or \
                    (i == 3 and vv.get('rx') not in ('none', 'valid', 'unused', 'expired')):
                bad['veh'].append((k, i, vv.get('src'), vv.get('rx')))
            # the stats, by the rule of 3.5
            got_st = []
            for sl in (1, 2, 3):
                lk, vk = 'v%d.s%d.l' % (i, sl), 'v%d.s%d.v' % (i, sl)
                if lk in t or vk in t:
                    got_st.append((t.get(lk), t.get(vk)))
            if stats_at(ev, i, k, sd) != got_st:
                bad['stats'].append((k, i, got_st, stats_at(ev, i, k, sd)))
        allowed = {'top.left', 'top.ai', 'top.due'} | {'v%d.%s' % (i, x) for i in range(4) for x in (
            's1.l', 's1.v', 's2.l', 's2.v', 's3.l', 's3.v', 'word', 'detail', 'gap')}
        if set(t) - allowed:
            bad['keys'].append((k, sorted(set(t) - allowed)))
    for name, lst in (('top.left (hazard not seen / seen +s, from the first hazard.seen)', bad['left']),
                      ('each row\'s word and detail while running (DRIVING / BRAKING) and after its end', bad['word']),
                      ('each running speed "%.0f km/h" is the frame\'s own v (DESIGN 3.5)', bad['speed']),
                      ('each vehicle\'s end and hit from its end event\'s tick', bad['end']),
                      ('each strip\'s ticks from the events, at the vehicle\'s front at that tick', bad['ticks']),
                      ('foresight\'s mode from the mode events; -1 for the others', bad['mode']),
                      ('the hazard: its word; absent before it appears; hit from the end', bad['hz']),
                      ('the stats slots by the rule of DESIGN.md 3.5, from the events', bad['stats']),
                      ('sources and reflex states are words of DESIGN.md 3.3', bad['veh']),
                      ('only the frame texts of DESIGN.md 2.5 and 2.6', bad['keys'])):
        ck.check('S3 %s: frames: %s' % (tag, name), not lst, lst[:2])

    # ---------------------------------------------------------------- S10: the end frame's stats and ticks
    if end_frames:
        et = end_frames[0].get('texts', {})
        for i in range(4):
            slots, _, _, tick_kinds = END44[sd['scene']][i]
            got_st = []
            for sl in (1, 2, 3):
                lk, vk = 'v%d.s%d.l' % (i, sl), 'v%d.s%d.v' % (i, sl)
                if lk in et or vk in et:
                    got_st.append((et.get(lk, [None])[0], et.get(vk, [None])[0]))
            ck.check('S10 %s %s: the end frame\'s stats as DESIGN.md 4.4' % (tag, VEH[i]), got_st == slots,
                     'found %r, expected %r' % (got_st, slots))
            kinds = [x_[1] for x_ in end_frames[0]['veh'][i].get('ticks', [])]
            ck.check('S10 %s %s: the end frame\'s strip ticks as DESIGN.md 4.4' % (tag, VEH[i]), kinds == tick_kinds,
                     'found %r, expected %r' % (kinds, tick_kinds))

    # ---------------------------------------------------------------- S13: the picture's numbers
    check_picture(ck, tag, blk, s0, frames, events, refs)

    # ---------------------------------------------------------------- S12: no wall clock, no host timing
    def keys_of(o, acc):
        if isinstance(o, dict):
            for k_, v_ in o.items():
                acc.append(k_)
                keys_of(v_, acc)
        elif isinstance(o, list):
            for v_ in o:
                keys_of(v_, acc)
        return acc
    bad_ms = []
    for o in [s] + lines:
        ks = keys_of(o, [])
        if o['t'] == 'event' and o.get('type') in ('react', 'steer.first', 'brake.first'):
            i = o['veh']
            k_s = seen_ev[i][0]['tick'] if seen_ev.get(i) else None
            if k_s is None or o.get('ms') != o['tick'] - k_s:
                bad_ms.append(('ms is not the simulated time since seen', o))
            ks = [k_ for k_ in ks if k_ != 'ms']
        if 'ms' in ks:
            bad_ms.append(o.get('t'))
        if any(re.search(r'wall|elapsed|clock|host_?time|runtime|duration|cpu|fps|^time$', k_, re.I) for k_ in ks):
            bad_ms.append(('key', [k_ for k_ in ks if re.search(r'wall|elapsed|clock|host_?time|runtime|duration|'
                                                                   r'cpu|fps|^time$', k_, re.I)]))
    ck.check('S12 %s: no field named ms (the reaction events\' ms is the simulated time since seen), no '
             'wall-clock or run-time field' % tag, not bad_ms, bad_ms[:2])


def sim_object(o, k_dx, n):
    """Obj.update (src/sim/world.c, fs/world.py at dce0abc), the scenario's object 0 over steps 1 to n: its
    trigger at the first update whose time (the world's clock, summed step by step) is at or after trig_t,
    or at update k_dx (the trigger by the ego's front, found and checked by the caller). Returns, for each
    j = 0 .. n, (x, y, started, speed) after j steps: what a frame at tick j shows."""
    x, y, sp, gone, started, t = o['x'], o['y'], 0.0, 0.0, False, 0.0
    out = [(x, y, False, 0.0)]
    for j in range(1, n + 1):
        t += DT
        if not started and ((o['trig_t'] is not None and t >= o['trig_t']) or (k_dx is not None and j >= k_dx)):
            started, sp = True, o['v0']
        if started and o['vmax'] > 0:
            if o['travel'] is not None and o['travel'] - gone <= sp * sp / 8.0:
                sp = max(sp - 4.0 * DT, 0.0)
            else:
                sp = min(sp + o['acc'] * DT, o['vmax'])
            x += sp * o['ux'] * DT
            y += sp * o['uy'] * DT
            gone += sp * DT
        out.append((x, y, started, sp))
    return out


def check_picture(ck, tag, blk, s0, frames, events, refs):
    """S13: the numbers that place things in the picture (DESIGN 3.3), in every frame, against truths that are
    not the stream: the scenario (the vehicle's initial state, the hazard's place, motion and trigger, the
    oncoming car) and the vehicle's own motion from frame to frame (its front moves as its speed says; its
    lateral place, heading and speed change no faster than a car can)."""
    ev = lambda typ, i: [e for e in events if e.get('type') == typ and e.get('veh') == i]
    tf = sorted((f for f in frames if f.get('why') != 'end' and len(f.get('veh', [])) == 4), key=lambda f: f['tick'])
    x0, o = blk['x0'], blk['objs'][0]
    mmw = lambda s: llround((s - s0) * 1000)
    near = lambda a, b, tol=1: isinstance(a, int) and abs(a - b) <= tol
    for i, v in enumerate(VEH):
        vt = '%s %s' % (tag, v)
        n = round(float.fromhex(refs[i]['t_end']) / DT)
        seq = [(f['tick'], f['veh'][i]) for f in tf]
        # tick 0: the scenario's initial state
        want0 = dict(f=llround((x0[X_S] + FS_FRONT * math.cos(x0[X_EPSI]) - s0) * 1000),
                     yf=llround((x0[X_EY] + FS_FRONT * math.sin(x0[X_EPSI])) * 1000),
                     psi=llround(x0[X_EPSI] * 1000), v=llround(x0[X_VX] * 1000))
        got0 = [vv for k, vv in seq if k == 0]
        ck.check('S13 %s: the frame at tick 0 shows the scenario\'s initial state (f, yf, psi, v, 1 mm)' % vt,
                 bool(got0) and all(near(got0[0].get(key), w) for key, w in want0.items()),
                 'found %r, expected %r' % ({key: got0[0].get(key) for key in want0} if got0 else None, want0))
        # frame to frame: the vehicle's own motion
        bad = []
        for (k1, a), (k2, b) in zip(seq, seq[1:]):
            j1, j2 = min(k1, n), min(k2, n)
            if not all(isinstance(x.get(key), int) for x in (a, b) for key in ('f', 'yf', 'psi', 'v')):
                bad.append((k2, 'not integers'))
                continue
            if j1 == j2:
                if any(a[key] != b[key] for key in ('f', 'yf', 'psi', 'v')):
                    bad.append((k2, 'moved after its run ended'))
                continue
            dt = (j2 - j1) * DT
            exp = (a['v'] * math.cos(a['psi'] / 1000.0) + b['v'] * math.cos(b['psi'] / 1000.0)) / 2 * dt
            if abs((b['f'] - a['f']) - exp) > 2 + 0.02 * abs(exp):
                bad.append((k2, 'f moved %d mm, its speed says %.1f' % (b['f'] - a['f'], exp)))
            if abs(b['yf'] - a['yf']) > (max(abs(a['v']), abs(b['v'])) + 3000) * dt + 2:
                bad.append((k2, 'yf jumped %d mm in %d ticks' % (b['yf'] - a['yf'], j2 - j1)))
            if abs(b['psi'] - a['psi']) > 2000 * dt + 2:
                bad.append((k2, 'psi jumped %d mrad in %d ticks' % (b['psi'] - a['psi'], j2 - j1)))
            if abs(b['v'] - a['v']) > 12000 * dt + 2:
                bad.append((k2, 'v jumped %d mm/s in %d ticks' % (b['v'] - a['v'], j2 - j1)))
        ck.check('S13 %s: frame to frame, the front moves as the speed says (2 mm and 2%%), and yf, psi and v '
                 'change no faster than the vehicle can' % vt, not bad, bad[:3])
        # the hazard: the trigger by the ego's front (checked against the frames' f), then Obj.update
        k_dx, badt = None, []
        moves = o['vmax'] > 0
        if o['trig_dx'] is not None and (o['appear'] or moves):
            thr = mmw(o['x'] - o['trig_dx'])
            st_ev = ev('hazard.appear' if o['appear'] else 'hazard.move', i)
            fk = {k: vv for k, vv in seq}
            if st_ev:
                k_dx = st_ev[0]['tick']
                at = fk.get(k_dx)
                if at is None or not (at['f'] >= thr - 1 and at['f'] - at['v'] / 1000.0 < thr + 2):
                    badt.append(('the front at the trigger tick %d' % k_dx, at and at['f'], thr))
                early = [k for k, vv in seq if k < k_dx and vv['f'] >= thr + 2]
                if early:
                    badt.append(('the front passed the trigger before it, at', early[:2]))
            else:
                late = [k for k, vv in seq if k <= n and vv['f'] >= thr + 2]
                if late:
                    badt.append(('no start event, but the front passed the trigger at', late[:2]))
        ck.check('S13 %s: the hazard\'s trigger by the front: its start event at the tick the front reaches '
                 'x - trig_dx (DESIGN 3.4)' % vt, not badt, badt)
        sim = sim_object(o, k_dx, n)
        badh = []
        for k, vv in seq:
            x, y, started, sp = sim[min(k, n)]
            want_state = 3 if refs[i]['end'] == 'object' and k >= n else \
                0 if o['appear'] and not started else 2 if started and sp > 0 else 1
            hz = (vv.get('hz') or [[None, None, None, None]])[0]
            if not (near(hz[1], mmw(x)) and near(hz[2], llround(y * 1000)) and hz[3] == want_state):
                badh.append((k, hz[1:], [mmw(x), llround(y * 1000), want_state]))
        ck.check('S13 %s: the hazard in every frame where the scenario puts and moves it (1 mm), with its state '
                 '(0 not there, 1 standing, 2 moving, 3 hit)' % vt, not badh, badh[:3])
        moving = [s_[2] and s_[3] > 0 for s_ in sim]
        want_mv = [j for j in range(1, n) if moving[j] and not moving[j - 1]]
        want_ap = [j for j in range(1, n) if o['appear'] and sim[j][2] and not sim[j - 1][2]]
        got_mv = [e['tick'] for e in ev('hazard.move', i)]
        got_ap = [(e['tick'], e.get('x_mm'), e.get('y_mm')) for e in ev('hazard.appear', i)]
        okap = [t_ for t_, _, _ in got_ap] == want_ap and all(
            near(xm, mmw(sim[t_][0])) and near(ym, llround(sim[t_][1] * 1000)) for t_, xm, ym in got_ap)
        ck.check('S13 %s: hazard.move exactly when the hazard starts to move (none if it never does), '
                 'hazard.appear when it appears, where it appears' % vt, got_mv == want_mv and okap,
                 'move %r, expected %r; appear %r, expected %r' % (got_mv, want_mv, got_ap, want_ap))
        # the oncoming car: its front moves at its speed from the scenario's place
        if blk.get('onc_spec'):
            onc, vel = blk['onc_spec']
            pos = [onc]
            for j in range(1, n + 1):
                onc -= vel * DT
                pos.append(onc)
            bado = [(k, vv.get('onc'), mmw(pos[min(k, n)])) for k, vv in seq if not near(vv.get('onc'), mmw(pos[min(k, n)]))]
        else:
            bado = [(k, vv.get('onc')) for k, vv in seq if 'onc' in vv]
        ck.check('S13 %s: the oncoming car where the scenario puts and moves it, in every frame (none if it has '
                 'none)' % vt, not bado, bado[:3])


def stats_at(ev, i, k, sd):
    """the stats slots of vehicle i at tick k, by DESIGN.md 3.5, from the events"""
    first = lambda typ: (ev(typ, i) or [None])[0]
    if sd['cls'] == 'benign':
        hs = first('hard.start')
        if hs is None or k < hs['tick']:
            return [(['hard braking', 'muted'], ['none', 'ink'])]
        he = next((e for e in ev('hard.end', i) if e['tick'] >= hs['tick']), None)
        a_min = '?' if he is None or not isinstance(he.get('a_min'), int) else '%.1f m/s²' % (he['a_min'] / 1000.0)
        return [(['hard braking', 'muted'], [a_min, 'amber']),
                (['braked by', 'muted'], [SRC_WORD.get(hs.get('by'), '?'), 'ink'])]
    re_, sf, bf = first('react'), first('steer.first'), first('brake.first')
    out = [(['reacted', 'muted'], ['+%d ms' % re_['ms'], 'ink'] if re_ and k >= re_['tick'] else ['not yet', 'muted'])]
    later = []
    if sf and k >= sf['tick']:
        later.append((sf['tick'], 0, (['steered by', 'muted'], [SRC_WORD.get(sf.get('by'), '?'), 'ink'])))
    if bf and k >= bf['tick']:
        later.append((bf['tick'], 1, (['braked by', 'muted'], [SRC_WORD.get(bf.get('by'), '?'), 'ink'])))
    return out + [x[2] for x in sorted(later)]


def page_word(r, cls):
    """a vehicle's outcome word as the page labels it at the end (3.5; src/sim/scene_main.c), from its record in
    v2-final.jsonl.gz, with what a HIT hit (the detail names it): ('HIT', 'object') and so on"""
    if r['end'] in ('object', 'parked', 'oncoming'):
        return 'HIT', r['end']
    if r['end'] in ('road', 'spin'):
        return ('OFF THE ROAD' if r['end'] == 'road' else 'SPUN'), None
    if cls not in HAZARD_CLS:
        return ('PHANTOM' if r['hard_ms'] >= 20 else 'DROVE ON'), None
    return ('STOPPED' if r.get('stop_dist') is not None else 'AVOIDED'), None


def check_rates(ck, v2, scenes_shown=None):
    """S8: the rates recounted from v2-final.jsonl.gz, and as RESULTS-3 prints them at the lines cited; the
    how-common lines recounted (scenes_shown: each scene's end-frame words, as the stream shows them)"""
    recs = [r for r in v2.values() if r['vehicle'] in VEH]
    by = {}
    for r in recs:
        by.setdefault((r['cls'], r['vehicle']), []).append(r)
    res = open(need(os.path.join(ROOT, 'feasibility', 'RESULTS-3.md')), encoding='utf-8').read().split('\n')
    header = [c.strip() for c in res[421].split('|')]
    for i, v in enumerate(VEH):
        for j, c in enumerate(PCOLS):
            if c in PCLASS_N:
                rs = by.get((c, v), [])
                n = sum(1 for r in rs if r['end'] != 'ok')
                got = '%.1f%%' % (100 * n / PCLASS_N[c])
                line = RES_LINE[c]
                cells = [x.strip() for x in res[line - 1].split('|')]
                in_res = header[:2] == ['', 'class'] and cells[1] == c and v in header and \
                    cells[header.index(v)].startswith(got + ' [')
                okn = len(rs) == PCLASS_N[c]
            else:
                rs = by.get(('benign', v), [])
                fld = 'hard_ms' if c == 'ph5' else 'brake3_ms'
                n = sum(1 for r in rs if r[fld] >= 20)
                got = '%.1f%%' % (100 * n / 1000)
                line = {'normal': 118, 'brake-ttc-hand': 122, 'brake-lane': 123, 'foresight': 124}[v]
                cells = [x.strip() for x in res[line - 1].split('|')]
                in_res = cells[1].strip('*') == v and ('(%s)' % got) in cells[2 if c == 'ph5' else 4]
                okn = len(rs) == 1000
            ck.check('S8 %s %s: %s recounted from v2-final.jsonl.gz, as the panel and RESULTS-3 line %d give it'
                     % (v, c, got, line), okn and got == PTABLE[i][j] and in_res,
                     'recount %s of %d, panel %s, RESULTS-3 %s' % (got, len(rs), PTABLE[i][j], in_res))
        for col, val in zip(('child', 'object', 'phantom'), RATES[i]):
            ck.check('S8 %s: the sheet\'s %s rate is the panel\'s' % (v, col),
                     val == PTABLE[i][{'child': 0, 'object': 1, 'phantom': 7}[col]], val)
    # how common (4.1)
    sc = {}
    for (cls, seed, veh), r in v2.items():
        if veh in VEH:
            sc.setdefault((cls, seed), {})[veh] = r
    # how common (4.1; the user's decision 38: the line describes what is on screen). The pattern is computed
    # from the data, never written here: each vehicle's outcome word as the page labels it (3.5), worked out from
    # the scene's own record in v2-final.jsonl.gz, with what a HIT's detail names (the hazard, a parked car, the
    # oncoming car), and what else the line claims (SCENES' among and also). The words must be the ones the
    # stream's end frame shows; the count is over the class, or the runs `among` names, and must be the line's.
    among = {None: lambda r: True,
             'standing': lambda r: r['normal'].get('detail') is not None and not r['normal']['detail'].get('steps'),
             'child': lambda r: r['normal'].get('detail') is not None}
    # scene 5's "foresight the fastest" is what the details show (3.5: "at %.0f km/h" of impact * 3.6): foresight's
    # shown speed strictly above each other vehicle's; a lead finer than the screen shows does not count
    shown_kmh = lambda x: int('%.0f' % (x['impact'] * 3.6))
    also = {None: lambda r: True,
            'fastest': lambda r: all(shown_kmh(r['foresight']) > shown_kmh(r[v]) for v in VEH[:3])}
    for sd in SCENES:
        cls = sd['cls']
        own = sc.get((cls, sd['seed']), {})
        if not ck.check('S8 scene %d: the scene\'s own record is in v2-final.jsonl.gz' % sd['scene'], len(own) == 4,
                        'vehicles %r' % sorted(own)):
            continue
        pattern = [page_word(own[v], cls) for v in VEH]
        shown = (scenes_shown or {}).get(sd['scene'])
        ck.check('S8 scene %d: the pattern\'s words, worked out from v2-final.jsonl.gz by 3.5, are the end frame\'s'
                 % sd['scene'], shown is not None and [w for w, _ in pattern] == shown,
                 'pattern %r, end frame %r' % (pattern, shown))
        ck.check('S8 scene %d: the scene\'s own run is in its pattern (%s, %s)' % (sd['scene'], sd['among'], sd['also']),
                 among[sd['among']](own) and also[sd['also']](own), 'it is not')
        runs = sorted(seed for (c, seed), r in sc.items() if c == cls and len(r) == 4 and among[sd['among']](r))
        like = [seed for seed in runs if [page_word(sc[(cls, seed)][v], cls) for v in VEH] == pattern and
                also[sd['also']](sc[(cls, seed)])]
        n, of, lowest = len(like), len(runs), (like[0] if like else None)
        text = '%d of %d ' % (n, of)
        ck.check('S8 scene %d: how common recounted by the rule of 4.1 (%s): %s, the lowest seed %d' %
                 (sd['scene'], ', '.join('%s %s' % (w, k) if k else w for w, k in pattern), text.strip(), sd['seed']),
                 lowest == sd['seed'] and sd['common'].startswith(text),
                 'recount %d of %d, lowest %r; the line %r' % (n, of, lowest, sd['common']))
    oc = [x.strip() for x in res[328].split('|')]
    fail = sum(1 for (c, seed), r in sc.items() if c == 'child' and r['foresight']['end'] != 'ok')
    ck.check('S8 130 of foresight\'s 148 child failures: RESULTS-3 line 329 and the recount',
             oc[1] == 'outside-corridor' and oc[3] == '130' and fail == 148, 'line 329 %r, recount %d' % (oc[1:4], fail))
    plan_raw = plan_text()
    if plan_raw is None:
        ck.info('S12: PLAN.md is not in this copy of the repository, so its three checks are not made here (p.c8 as '
                'PLAN.md 4.2\'s sentence; p.c6 and top.note as PLAN.md 13, risk 10, says; decision 22 for seed '
                '3050010); the working repository, which holds PLAN.md, makes them')
    else:
        sent = plan_sentence(plan_raw)
        ck.check('S12 p.c8 is PLAN.md 4.2\'s sentence, verbatim', sent == C8, 'PLAN.md: %r' % sent)
    # p.c1: the lead claim with RESULTS-3's numbers and its last clause (the user's decision, PLAN.md "Decided")
    lead = next((l for l in res if l.startswith('- **Lead claim**')), '')
    in_res = ['8.3% of 1000', '12.9%', 'brake-ttc-hand', 'chosen after the run', 'exact two-sided McNemar p = 3.5e-09',
              'braked at -5 m/s^2 or harder for 72% of the benign pedestrians']
    c1 = expected_panel(SCENES[0], '', None)['p.c1'][0]
    in_c1 = ['8.3% of 1000', '12.9%', 'brake-ttc-hand', 'chosen after the run', 'exact two-sided McNemar',
             'p = 3.5e-09', 'braked at -5 m/s² or harder for 72% of the benign pedestrians']
    ck.check('S12 p.c1 carries RESULTS-3\'s lead claim, its numbers and its last clause (72%)',
             all(p_ in lead for p_ in in_res) and all(p_ in c1 for p_ in in_c1),
             'RESULTS-3 lead claim %r' % lead[:160])
    # p.c6 and top.note: PLAN.md 13, risk 10, which says the demo discloses it
    plan = ' '.join(plan_raw.replace('**', '').split()) if plan_raw is not None else None
    if plan is not None:
        ck.check('S12 p.c6 and top.note say what PLAN.md 13 (risk 10) says the demo discloses',
                 '"The AI is slow" is configured. The network itself is small; its 100 ms latency stands for a large '
                 'model, while the imagination\'s work per cycle is real. This is disclosed in the README and the demo'
                 in plan, 'not in PLAN.md 13')
    note = FIXED_LABELS['top.note'][0]
    ck.check('S12 top.note is a label of six words or fewer, no sentence, that says the AI\'s 100 ms latency is '
             'configured (the user\'s decision 36)', len(note.split()) <= 6 and not re.search(r'[.;]', note) and
             all(w in note for w in ('AI', 'latency', '100 ms', 'configured')), repr(note))
    # decision 22 is the truth for p.c5's clause on seed 3050010 (check_scene), and decision 19 its reason
    if plan is not None:
        ck.check('S12 PLAN.md decision 22 asks for seed 3050010 with its explanation wherever equivalence is reported, '
                 'and decision 19 gives the reason (a killed process cannot release the output)',
                 D22 in plan and 'A killed process cannot do that' in plan,
                 'not in PLAN.md')


HEX64 = re.compile(r'^[0-9a-f]{64}$')
ID_KEYS = ('commit', 'changes', 'changes_sha256', 'fs_equiv_sha256', 'scenarios_sha256', 'reference_sha256')


def sha256_file(path):
    h = hashlib.sha256()
    with open(need(path), 'rb') as f:
        for b in iter(lambda: f.read(1 << 20), b''):
            h.update(b)
    return h.hexdigest()


def check_e2(ck, scenes):
    """S12, p.c5 and foot.right: what E2 showed (PLAN.md 6.1 to 6.4), for the build that made this recording.
    The recording carries it (DESIGN.md 3.2): the scene line's build (the identity of the tree and of
    build/host/fs_equiv when it was recorded) and e2 (the identity of the E2 run, scripts/equiv_host.sh, and its
    result), which scripts/record_scenes.sh wrote only when they matched. Nothing here reads build/equiv-host.txt:
    a stream committed is checked at later commits, when that file is another build's."""
    nscen = sum(1 for l in open(need(os.path.join(ROOT, 'tests', 'data', 'scenarios-equiv.txt'))) if
                l.startswith('scenario '))
    sha_scen = sha256_file(os.path.join(ROOT, 'tests', 'data', 'scenarios-equiv.txt'))
    sha_ref = sha256_file(os.path.join(ROOT, 'tests', 'data', 'reference-equiv.txt'))
    lines = [s['scene'] for s in scenes]
    builds = [o.get('build') for o in lines]
    e2s = [o.get('e2') for o in lines]
    ck.check('S12 every scene line carries the same build and e2 (DESIGN.md 3.2)',
             len(lines) == 5 and all(b == builds[0] for b in builds) and all(e == e2s[0] for e in e2s) and
             builds[0] is not None and e2s[0] is not None,
             'build %r; e2 %r' % (builds[:1], e2s[:1]))
    b = builds[0] if lines and isinstance(builds[0], dict) else {}
    e = e2s[0] if lines and isinstance(e2s[0], dict) else {}
    shape = (sorted(b) == sorted(ID_KEYS) and isinstance(b.get('commit'), str) and
             re.match(r'^[0-9a-f]{40}$', b['commit']) is not None and isinstance(b.get('changes'), bool) and
             all(isinstance(b.get(k), str) and HEX64.match(b[k]) for k in ID_KEYS[2:]))
    ck.check('S12 the build: its commit, whether the tree had changes, and the sha256 of those changes, of '
             'build/host/fs_equiv and of the scenario and reference files', shape, 'build %r' % (b,))
    ck.check('S12 p.c5: the E2 run of this recording\'s build: e2.id equals the scene line\'s build (the same '
             'commit, changes and fs_equiv)', shape and e.get('id') == b, 'e2.id %r, build %r' % (e.get('id'), b))
    ck.check('S12 p.c5: E2 ran on the equivalence set this test reads (its 301 scenarios) and the reference\'s '
             'outcomes it reads', nscen == 301 and b.get('scenarios_sha256') == sha_scen and
             b.get('reference_sha256') == sha_ref,
             '%d scenarios; sha256 %r %r, the files\' %r %r' % (nscen, b.get('scenarios_sha256'),
                                                              b.get('reference_sha256'), sha_scen, sha_ref))
    # e2's result fields are copied from build/equiv-host.id (scripts/record_scenes.sh), never written as literals
    # there: E2's own record of its run, its status included
    ck.check('S12 p.c5: E2 on this build gave the same outcome in all 1,204 runs: 301 scenarios, four vehicles each, '
             '1,204 expected, status pass',
             e.get('scenarios') == nscen == 301 and e.get('vehicles') == VEH and e.get('expected') == 1204 and
             e.get('runs') == 1204 and e.get('same') == 1204 and e.get('status') == 'pass' and
             isinstance(e.get('lines_sha256'), str) and HEX64.match(e['lines_sha256']) is not None,
             'e2 %r' % ({k: v for k, v in e.items() if k != 'id'},))


def check_e3(ck, scenes):
    """S12, p.c5 and foot.right of a recording on QNX (decision 37; F-Q1): what E3 and E4 showed for the QNX build
    that made it. The recording carries it (DESIGN.md 3.2, 3.9): e3, the identity of the E3 and E4 run
    (scripts/run_step.sh's build/step-target.id: the tree, build/host/fs_equiv, the scenario and reference files and
    the sha256 of the QNX programs) and its result, which scripts/record_scenes_qnx.sh copied only when they matched
    the tree and build it recorded with, and target_sha256, the QNX programs it recorded with. As check_e2, nothing
    here reads a file of E3's on disk."""
    lines = [s['scene'] for s in scenes]
    e3s = [o.get('e3') for o in lines]
    tgts = [o.get('target_sha256') for o in lines]
    ck.check('S12 QNX: every scene line was recorded on QNX, and carries the same e3 and target_sha256 (DESIGN.md 3.9)',
             len(lines) == 5 and all(o.get('source') == SOURCE_QNX for o in lines) and
             all(e == e3s[0] for e in e3s) and all(t == tgts[0] for t in tgts) and e3s[0] is not None,
             'sources %r; e3 %r' % ([o.get('source') for o in lines], e3s[:1]))
    b = lines[0].get('build') if lines and isinstance(lines[0].get('build'), dict) else {}
    e = e3s[0] if lines and isinstance(e3s[0], dict) else {}
    e2 = lines[0].get('e2') if lines and isinstance(lines[0].get('e2'), dict) else {}
    tgt = tgts[0] if lines else None
    ck.check('S12 QNX p.c5: the E3 and E4 run of this recording\'s build: e3.id equals the scene line\'s build (the '
             'same commit, changes and fs_equiv), and e3.target_sha256 the QNX programs it was recorded with',
             bool(b) and e.get('id') == b and isinstance(tgt, str) and HEX64.match(tgt) is not None and
             e.get('target_sha256') == tgt,
             'e3.id %r, build %r; e3.target_sha256 %r, target_sha256 %r' % (e.get('id'), b, e.get('target_sha256'), tgt))
    ck.check('S12 QNX p.c5: E3 on this build gave the reference\'s outcome in all 1,204 runs and E4 the host build\'s '
             'bits in all 1,204: 301 scenarios, four vehicles each, 1,204 expected, status pass',
             e.get('scenarios') == 301 and e.get('vehicles') == VEH and e.get('expected') == 1204 and
             e.get('runs') == 1204 and e.get('same') == 1204 and e.get('bits') == 1204 and e.get('status') == 'pass' and
             isinstance(e.get('lines_sha256'), str) and HEX64.match(e['lines_sha256']) is not None,
             'e3 %r' % ({k: v for k, v in e.items() if k != 'id'},))
    ck.check('S12 QNX: E4\'s baseline is the lines of this build\'s E2 run (e3.baseline_sha256 is e2.lines_sha256)',
             isinstance(e.get('baseline_sha256'), str) and e.get('baseline_sha256') == e2.get('lines_sha256'),
             'e3.baseline_sha256 %r, e2.lines_sha256 %r' % (e.get('baseline_sha256'), e2.get('lines_sha256')))


def check_texts(ck, objs):
    """S12 and the attributes: every text of the stream"""
    texts = []
    for o in objs:
        for grp in ('labels', 'panel', 'texts'):
            for k, v in (o.get(grp) or {}).items():
                texts.append((k, v))
        if o['t'] == 'event':
            for k in ('word', 'detail'):
                if o.get(k) is not None:
                    texts.append((k, [o[k], 'ink']))
    shape = [k for k, v in texts if not (isinstance(v, list) and len(v) == 2 and isinstance(v[0], str) and v[1] in ATTRS)]
    ck.check('S1 every text is a [text, attr] pair with an attribute of DESIGN.md 3.1', not shape, shape[:4])
    pat = re.compile(r'\b\d{1,2}:\d{2}\b|\b20\d\d-\d\d-\d\d\b|\d\s*(µs|us|ns)\b|\bfps\b|frame rate|wall|elapsed|'
                     r'host tim|measured|cpu|\bWSL\b|Windows|Linux|faster than|slower than|\bRTOS\b', re.I)
    # "not re-measured" is PLAN.md 6.1's statement that the build was NOT measured (foot.right, p.c5): that
    # phrase alone is taken out before the search; any other "measured" still fails
    bad = [(k, v[0]) for k, v in texts if isinstance(v, list) and isinstance(v[0], str) and
           pat.search(v[0].replace('not re-measured', ''))]
    ck.check('S12 no text with a wall clock, a host or measured timing, or another operating system', not bad, bad[:3])
    # and as the build a recording on QNX was made with, in the approved wording of foot.right and p.c5 only (F-Q1),
    # and only in a recording made on QNX
    on_qnx = any(o['t'] == 'scene' and o.get('source') == SOURCE_QNX for o in objs)
    fq1 = {('foot.right', SAME_FOOT[SOURCE_QNX]), ('p.c5', SAME_CLAIM[SOURCE_QNX])} if on_qnx else set()
    qnx = [(k, v[0]) for k, v in texts if isinstance(v, list) and 'QNX' in str(v[0]) and
           v[0] != 'this scene: recorded on QNX 8.0 under QEMU, in step mode' and (k, v[0]) not in fq1]
    ck.check('S12 QNX named only as where a recording was made, and as its build in F-Q1\'s foot.right and p.c5',
             not qnx, qnx[:3])


def main(argv):
    ck = Checks()
    try:
        path = argv[1] if len(argv) > 1 else newest_stream()
        if not os.path.exists(path):
            raise CannotRun('no stream ' + path)
        print('stream: %s' % os.path.relpath(os.path.abspath(path), ROOT))
        ref_path = os.path.join(ROOT, 'tests', 'data', 'reference-equiv.txt')
        ref = read_reference(ref_path)
        v2 = read_v2(os.path.join(ROOT, 'feasibility', 'results', 'v2-final.jsonl.gz'))
        scen = read_scenarios(os.path.join(ROOT, 'tests', 'data', 'scenarios-equiv.txt'),
                              {(sd['cls'], sd['seed']) for sd in SCENES})
        if len(scen) != 5:
            raise CannotRun('the five scenarios are not all in tests/data/scenarios-equiv.txt')
        equiv = fs_equiv_digests(scen, ref_path)
        ef = os.path.join(ROOT, 'build', 'equiv-host.txt')
        equiv_file = parse_equiv(open(ef).read()) if os.path.exists(ef) else None
        print('fs_equiv on the five scenarios: %d runs%s' % (len(equiv), '' if equiv_file is None else
                                                           '; build/equiv-host.txt: %d runs' % len(equiv_file)))
    except CannotRun as e:
        print('test_scene_stream: CANNOT RUN: %s' % e)
        return 2
    objs, raw = load_stream(path, ck)
    scenes, stray = [], 0
    for o in objs:
        if o['t'] == 'scene':
            scenes.append(dict(scene=o, lines=[]))
        elif scenes:
            scenes[-1]['lines'].append(o)
        else:
            stray += 1
    ck.check('S2 five scenes, 1 to 5 in order, each starting with its scene line',
             stray == 0 and [s['scene'].get('scene') for s in scenes] == [1, 2, 3, 4, 5],
             'scenes %r, %d lines before the first' % ([s['scene'].get('scene') for s in scenes], stray))
    for idx, sd in enumerate(SCENES):
        sc = next((s for s in scenes if s['scene'].get('scene') == sd['scene']), None)
        if not ck.check('scene %d: present' % sd['scene'], sc is not None, 'missing'):
            continue
        try:
            check_scene(ck, idx, sc, sd, scen, ref, v2, equiv, equiv_file)
        except (KeyError, TypeError, ValueError, IndexError, AttributeError) as e:
            # a stream so malformed that a check could not be made is a failure, never a pass
            ck.check('scene %d: every check could be made' % sd['scene'], False,
                     '%s: %s' % (type(e).__name__, e))
    check_rates(ck, v2, {s['scene'].get('scene'): s['shown'] for s in scenes if 'shown' in s})
    check_e2(ck, scenes)
    if any(s['scene'].get('source') == SOURCE_QNX for s in scenes):
        check_e3(ck, scenes)
    check_texts(ck, objs)
    print('test_scene_stream: %d passed, %d failed' % (ck.passed, ck.failed))
    print('PASS' if ck.failed == 0 else 'FAIL')
    return 0 if ck.failed == 0 else 1


if __name__ == '__main__':
    sys.exit(main(sys.argv))
