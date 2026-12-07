#!/usr/bin/env python3
"""Diagnosis of PLAN.md decision 19's case, for decision 66: the kill scenarios of RESULTS-3's final run in which an
AI cycle falls in the kill's tick but before the kill time. The reference's code (Driver.tick) clears what is pending
in that tick and then still runs the cycle, whose output it releases 100 ms later, during the outage; the build's AI
is killed as a process is (src/common/fs_sched.h): from the first tick at or after the kill time until the restart
time it starts no cycle, and loses what it has not released (decisions 19 and 22: the build's behaviour is kept).

    killtick_diag.py find
    killtick_diag.py run [--vehicles normal,brake-lane,...] [--c-lines FILE] SEED...

find: the seeds of the final run's 600 kill scenarios (3,050,000 + i) with such a cycle, by the rule of
src/common/fs_sched.h.

run: each kill scenario SEED with each vehicle (by default the nine of RESULTS-3), twice, in the frozen reference (feasibility/fs at dce0abc): as it is,
and with the build's death of the AI, made by replacing Driver.tick in memory only (feasibility/ is not changed). It
prints both outcomes and the first tick at which their commands differ, and checks:
  - the reference as it is gives RESULTS-3's recorded outcome for the run (feasibility/results/v2-final.jsonl.gz: the
    end, end time, impact speed, longest runs of braking at -5 and -3 m/s^2 and final speed, exactly);
  - with --c-lines (fs_equiv's lines for these runs, the C build on the host), the run with the build's death gives
    the C build's outcome as fs_equiv prints it (end; end time and final speed to 6 decimals, impact speed to 4,
    the two braking runs in ms), for each of the four vehicles the C build has.
Then, for each vehicle, the seeds whose failure verdict (any end but ok) the build's death changes; and when SEED... are
all the seeds that find lists and every vehicle of RESULTS-3 is run: class kill's failures for each vehicle and
foresight's paired comparison with each (exact two-sided McNemar, evaluate.py), as RESULTS-3 has them and with the
build's death in these seeds (RESULTS-3's records for the other 595), which decides nothing.
Exit 0 when every check holds, 1 if not. Needs NumPy 2.5.5, the environment of the final run (tools/record_inputs.py).
"""
import argparse
import gzip
import json
import os
import sys
from multiprocessing import Pool

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, 'feasibility'))
sys.path.insert(0, os.path.join(ROOT, 'tools'))

from record_inputs import check_frozen  # noqa: E402

check_frozen()

from fs import core, run as fsrun, scenarios  # noqa: E402
from fs.drivers import Cfg, Driver  # noqa: E402

BASE = 3_000_000 + 10_000 * scenarios.CLASSES.index('kill')
N_KILL = 600                              # the final run's kill scenarios (RESULTS-3.md, "What was run")
ORIG_TICK = Driver.tick
VEHICLES = ('normal', 'brake-latch', 'brake-hand', 'brake-ttc', 'brake-ttc-hand', 'brake-lane', 'foresight',
            'foresight-brake', 'oracle')        # evaluate.py VEHICLES
C_VEHICLES = ('normal', 'brake-lane', 'brake-ttc-hand', 'foresight')


def tick_build(self, t, m):
    """Driver.tick with the build's death of the AI: nothing pending survives the kill's tick, and no cycle starts
    from the first tick at or after the kill time until the restart time."""
    if t >= self.t_kill and not self.killed:
        self.pending.clear()
        self.killed = True
    while t >= self.next_cycle - 1e-9:
        dead = t >= self.t_kill and self.next_cycle < self.t_restart
        if self.alive(self.next_cycle) and not dead:
            self.cycle(self.next_cycle, m)
        self.next_cycle += self.cfg.P
    while self.pending and self.pending[0][0] <= t + 1e-9:
        _, kind, payload = self.pending.pop(0)
        self.on_output(t, kind, payload)
    u = self.fast(t, m)
    self.u_prev = u
    return u


def find():
    edge = []
    for i in range(N_KILL):
        s = scenarios.make('kill', BASE + i)
        tk = s['kill']['t_kill']
        k_kill = 0
        while k_kill * 0.001 < tk:
            k_kill += 1
        nc = s['phase']
        while nc < tk:
            kc = 0
            while kc * 0.001 < nc - 1e-9:
                kc += 1
            if kc == k_kill:
                edge.append(BASE + i)
            nc += 0.1
    return edge


_NET = None


def one(job):
    global _NET
    seed, kind = job
    if _NET is None:
        _NET = core.Net.load(os.path.join(ROOT, 'feasibility', 'net.npz'))
    scn = scenarios.make('kill', seed)
    res = {}
    for name, fn in (('reference', ORIG_TICK), ('build', tick_build)):
        Driver.tick = fn
        out, us, _ = fsrun.run(scn, kind, _NET, Cfg(L=0.1, LF=0.1), keep=True)
        res[name] = (out, us)
    Driver.tick = ORIG_TICK
    (a, ua), (b, ub) = res['reference'], res['build']
    n = min(len(ua), len(ub))
    first = next((k for k in range(n) if abs(ua[k] - ub[k]).max() > 1e-6), None)
    pick = lambda o: dict(end=o['end'], t_end=o['t_end'], impact=o['impact'], hard_ms=o['hard_ms'],
                          brake3_ms=o['brake3_ms'], v_end=o['v_end'])
    return seed, kind, pick(a), pick(b), first


def fmt(o):
    return (f"end={o['end']} t_end={o['t_end']:.6f} impact={o['impact']:.4f} hard={o['hard_ms']} b3={o['brake3_ms']} "
            f"v_end={o['v_end']:.6f}")


def c_outcome(line):
    kv = dict(x.split('=', 1) for x in line.split()[5:] if '=' in x)
    c = {k: kv[k].split('/')[0] for k in ('end', 't_end', 'impact', 'hard', 'b3', 'v_end')}
    return f"end={c['end']} t_end={c['t_end']} impact={c['impact']} hard={c['hard']} b3={c['b3']} v_end={c['v_end']}"


def main():
    ap = argparse.ArgumentParser()
    sub = ap.add_subparsers(dest='cmd', required=True)
    sub.add_parser('find')
    r = sub.add_parser('run')
    r.add_argument('--vehicles', default=','.join(VEHICLES))
    r.add_argument('--c-lines')
    r.add_argument('seeds', nargs='+', type=int)
    a = ap.parse_args()
    if a.cmd == 'find':
        edge = find()
        print(f'{len(edge)} of the final run\'s {N_KILL} kill scenarios have an AI cycle in the kill\'s tick before the '
              f'kill time: ' + ' '.join(str(s) for s in edge))
        return 0
    vehicles = [v for v in a.vehicles.split(',') if v]
    rec = {}
    with gzip.open(os.path.join(ROOT, 'feasibility', 'results', 'v2-final.jsonl.gz'), 'rt') as f:
        for line in f:
            d = json.loads(line)
            if 'meta' not in d and d['cls'] == 'kill' and d['seed'] in a.seeds and d['vehicle'] in vehicles:
                rec[(d['seed'], d['vehicle'])] = dict(end=d['end'], t_end=d['t_end'], impact=d['impact'],
                                                      hard_ms=d['hard_ms'], brake3_ms=d['brake3_ms'], v_end=d['v_end'])
    cl = {}
    if a.c_lines:
        with open(a.c_lines) as f:
            for line in f:
                t = line.split()
                if len(t) > 5 and t[0] == 'run' and t[1] == 'kill':
                    cl[(int(t[2]), t[3])] = c_outcome(line)
    jobs = [(s, v) for s in a.seeds for v in vehicles]
    with Pool(min(len(jobs), os.cpu_count() or 1)) as p:
        results = p.map(one, jobs)
    bad = nc = 0
    flips = {}
    for seed, kind, ref, bld, first in results:
        r0 = rec.get((seed, kind))
        same_rec = r0 is not None and ref == r0
        print(f'kill {seed} {kind}:')
        print(f'  reference as it is:   {fmt(ref)}   (RESULTS-3\'s record: {"the same" if same_rec else "DIFFERENT: " + (fmt(r0) if r0 else "none")})')
        line = f'  with the build\'s death: {fmt(bld)}'
        if a.c_lines and kind in C_VEHICLES:
            c = cl.get((seed, kind))
            same_c = c == fmt(bld)
            line += f'   (the C build: {"the same" if same_c else "DIFFERENT: " + (c or "no line")})'
            bad += not same_c
            nc += 1
        elif a.c_lines:
            line += '   (no C build of this vehicle)'
        print(line)
        if (ref['end'] != 'ok') != (bld['end'] != 'ok'):
            flips.setdefault(kind, []).append(f'{seed} ({ref["end"]} -> {bld["end"]})')
        print(f'  the two runs\' commands first differ at tick {first}')
        bad += not same_rec
    print('failure verdicts the build\'s death changes (the reference as it is -> with the build\'s death):')
    for v in vehicles:
        print(f'  {v}: ' + (', '.join(flips[v]) if v in flips else 'none'))
    if sorted(a.seeds) == find() and vehicles == list(VEHICLES):
        from evaluate import mcnemar_p
        recs = {}
        with gzip.open(os.path.join(ROOT, 'feasibility', 'results', 'v2-final.jsonl.gz'), 'rt') as f:
            for line in f:
                d = json.loads(line)
                if 'meta' not in d and d['cls'] == 'kill':
                    recs.setdefault(d['seed'], {})[d['vehicle']] = d['end'] != 'ok'
        alt = {sd: dict(v) for sd, v in recs.items()}
        for seed, kind, ref, bld, first in results:
            alt[seed][kind] = bld['end'] != 'ok'

        def tab(by):
            fails = {v: sum(by[sd][v] for sd in by) for v in VEHICLES}
            pr = {}
            for v in VEHICLES:
                if v != 'foresight':
                    w = sum(by[sd]['foresight'] and not by[sd][v] for sd in by)
                    b = sum(not by[sd]['foresight'] and by[sd][v] for sd in by)
                    pr[v] = (w, b, mcnemar_p(w, b))
            return fails, pr
        f0, p0 = tab(recs)
        f1, p1 = tab(alt)
        print(f'class kill ({len(recs)} scenarios), decides nothing: failures, RESULTS-3 -> with the build\'s death in '
              f'these {len(a.seeds)} seeds; foresight against each vehicle, worse / better, p:')
        for v in VEHICLES:
            tail = '' if v == 'foresight' else (f'; foresight against it {p0[v][0]} / {p0[v][1]}, p = {p0[v][2]:.2g} -> '
                                                 f'{p1[v][0]} / {p1[v][1]}, p = {p1[v][2]:.2g}')
            print(f'  {v}: {f0[v]} -> {f1[v]}{tail}')
    what = 'RESULTS-3\'s record' + (f', and with the build\'s death the C build\'s outcome in the {nc} runs of the C '
                                     f'build\'s vehicles' if a.c_lines else '')
    if bad:
        print(f'KILLTICK FAIL: {bad} of the checks failed (the reference as it is gives {what})')
    else:
        print(f'KILLTICK PASS: in all {len(results)} runs the reference as it is gives {what}')
    return 0 if not bad else 1


if __name__ == '__main__':
    sys.exit(main())
