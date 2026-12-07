#!/usr/bin/env python3
"""Export scenarios of the frozen generator (feasibility/fs/scenarios.py at dce0abc) for the C side, and
the Python reference's recorded outcomes for them (PLAN.md 1.4, 6.3).

The C side does not port the generator. Each scenario is written as text, every number a hexadecimal
float, with everything the reference derives from it in Python already done, so the C world starts
from the reference's very bits: the world's vehicle parameters, its initial state, the parked cars'
boxes, each object's direction (math.sin and math.cos of its angle), the scene's boxes for the range
sensor (world.scene_boxes), the number of ticks (int(round(T / DT))) and the world's generator seed.

    export_scenarios.py equiv [--out tests/data/scenarios-equiv.txt] [--ref tests/data/reference-equiv.txt]
    export_scenarios.py seeds child:3000161 object:3010008 ... [--out FILE] [--ref FILE]
    export_scenarios.py heldout [--dir build/heldout] [--parts 20]

The set "equiv" is PLAN.md 6.3: the first 60 child, 60 object, 60 benign, 50 kill, 40 ooc, 15 slip and
15 gust seeds of the final run (3,000,000 + 10,000 x class index + i), and 3000161: 301 scenarios. The
reference's outcomes come from feasibility/results/v2-final.jsonl.gz, for the four vehicles of the build.

The set "heldout" is PLAN.md decision 66: every seed of the final run (RESULTS-3.md, "What was run": child, object and
benign 1000 each, kill 600, ooc 400, slip 300, gust 200), 4,500 scenarios, written round robin into DIR/scn-K.txt with
their reference outcomes in DIR/ref-K.txt (K = 0 to parts - 1; the parts of an earlier export are removed first),
since fs_equiv holds at most 400 scenarios. scripts/heldout.sh checks them and runs them.
"""
import argparse
import glob
import gzip
import json
import math
import os
import sys

import numpy as np

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, 'feasibility'))
sys.path.insert(0, os.path.join(ROOT, 'tools'))

from record_inputs import check_frozen  # noqa: E402

check_frozen()

from fs import scenarios, world  # noqa: E402
from fs.core import Params  # noqa: E402

VEHICLES = ('normal', 'brake-lane', 'brake-ttc-hand', 'foresight')
SET_SIZES = (('child', 60), ('object', 60), ('benign', 60), ('kill', 50), ('ooc', 40), ('slip', 15), ('gust', 15))
EXTRA = (('child', 3000161),)
SEED0, STRIDE = 3_000_000, 10_000
HELDOUT_SIZES = (('child', 1000), ('object', 1000), ('benign', 1000), ('kill', 600), ('ooc', 400), ('slip', 300),
                 ('gust', 200))
MAX_PART = 400                            # fs_equiv's MAX_SCN (src/sim/equiv_main.c)


def equiv_set():
    out = []
    for cls, n in SET_SIZES:
        base = SEED0 + STRIDE * scenarios.CLASSES.index(cls)
        out += [(cls, base + i) for i in range(n)]
    for cls, seed in EXTRA:
        if (cls, seed) not in out:
            out.append((cls, seed))
    return out


def heldout_set():
    out = []
    for cls, n in HELDOUT_SIZES:
        base = SEED0 + STRIDE * scenarios.CLASSES.index(cls)
        out += [(cls, base + i) for i in range(n)]
    return out


def heldout(d, parts):
    pairs = heldout_set()
    if parts < 1 or -(-len(pairs) // parts) > MAX_PART:
        sys.exit(f'--parts {parts}: each part must hold 1 to {MAX_PART} of the {len(pairs)} scenarios')
    os.makedirs(d, exist_ok=True)
    for f in glob.glob(os.path.join(d, 'scn-*.txt')) + glob.glob(os.path.join(d, 'ref-*.txt')):
        os.remove(f)
    ref = reference(pairs)
    for k in range(parts):
        idx = range(k, len(pairs), parts)
        head = (f'# exported by tools/export_scenarios.py heldout from fs/scenarios.py (the frozen design, dce0abc) with '
                f'NumPy {np.__version__}; part {k} of {parts}: {len(idx)} of the {len(pairs)} held-out scenarios\n')
        with open(os.path.join(d, f'scn-{k}.txt'), 'w') as f:
            f.write(head)
            for i in idx:
                f.write(write_scenario(*pairs[i]))
        with open(os.path.join(d, f'ref-{k}.txt'), 'w') as f:
            f.write(head.replace('scenarios\n', 'scenarios, the reference\'s outcomes for the vehicles '
                                 + ', '.join(VEHICLES) + ' from feasibility/results/v2-final.jsonl.gz\n'))
            f.write('# cls seed vehicle end t_end impact hard_ms brake3_ms trig v_end\n')
            for i in idx:
                f.writelines(ref[len(VEHICLES) * i:len(VEHICLES) * (i + 1)])
    print(f'{d}: {len(pairs)} scenarios in {parts} parts (scn-K.txt), {len(VEHICLES) * len(pairs)} outcomes (ref-K.txt)')


def hx(v):
    return 'none' if v is None else float(v).hex()


def write_scenario(cls, seed):
    s = scenarios.make(cls, seed)
    w = world.World(s)                    # what the reference's world computes from the scenario
    p = Params(**s.get('params', {}))
    L = []
    L.append(f'scenario {cls} {seed}')
    L.append(f'T {hx(s["T"])}')
    L.append(f'n_ticks {int(round(s["T"] / world.DT))}')
    L.append(f'phase {hx(s["phase"])}')
    L.append(f'vref {hx(s["vref"])}')
    L.append(f'mu {hx(s["mu"])}')
    L.append(f'kappa {hx(s.get("kappa", 0.0))}')
    L.append(f'delta0 {hx(s.get("delta0", 0.0))}')
    u0 = s.get('u0', (s.get('delta0', 0.0), 0.0))
    L.append(f'u0 {hx(u0[0])} {hx(u0[1])}')
    L.append(f'rng_seed {s["seed"] * 7919 + 13}')
    L.append('params ' + ' '.join(hx(getattr(p, k)) for k in
                                  ('m', 'Iz', 'lf', 'lr', 'h', 'Cf', 'Cr', 'tau_d', 'ddot_max', 'dmax', 'tau_a',
                                   'amin', 'amax', 'brake_front', 'L')))
    L.append('x0 ' + ' '.join(hx(v) for v in w.x))
    L.append(f'yin {hx(s.get("yin"))}')
    L.append(f'cars {len(w.cars)}')
    for (a, b, y0, y1) in w.cars:
        L.append(f'car {hx(a)} {hx(b)} {hx(y0)} {hx(y1)}')
    L.append(f'objs {len(w.objs)}')
    for o in w.objs:
        L.append('obj ' + ' '.join([str(o.id), hx(o.x), hx(o.y), hx(o.r), hx(o.ux), hx(o.uy), hx(o.vmax), hx(o.acc),
                                    hx(o.v0), hx(o.trig_dx), hx(o.trig_t), hx(o.travel), '1' if o.appear else '0']))
    onc = s.get('onc')
    L.append(f'onc {hx(onc["front"])} {hx(onc["v"])}' if onc else 'onc none')
    pt = s.get('patch')
    L.append(f'patch {hx(pt[0])} {hx(pt[1])} {hx(pt[2])}' if pt else 'patch none')
    g = s.get('gust')
    L.append(f'gust {hx(g["t0"])} {hx(g["dur"])} {hx(g["rise"])} {hx(g["F"])} {hx(g["arm"])}' if g else 'gust none')
    k = s.get('kill')
    L.append(f'kill {hx(k["t_kill"])} {hx(k["t_restart"])}' if k else 'kill none')
    L.append(f'boxes {len(w.boxes)}')
    for b in w.boxes:
        L.append('box ' + ' '.join(hx(v) for v in b))
    L.append('end')
    return '\n'.join(L) + '\n'


def reference(pairs):
    want = {(c, s) for c, s in pairs}
    rows = {}
    with gzip.open(os.path.join(ROOT, 'feasibility', 'results', 'v2-final.jsonl.gz'), 'rt') as f:
        for line in f:
            d = json.loads(line)
            if 'meta' in d or d['vehicle'] not in VEHICLES:
                continue
            if (d['cls'], d['seed']) in want:
                rows[(d['cls'], d['seed'], d['vehicle'])] = d
    out = []
    for c, s in pairs:
        for v in VEHICLES:
            d = rows.get((c, s, v))
            if d is None:
                sys.exit(f'no reference outcome for {c} {s} {v}')
            trig = d.get('trig')
            out.append(f'{c} {s} {v} {d["end"]} {hx(d["t_end"])} {hx(d["impact"])} {d["hard_ms"]} {d["brake3_ms"]} '
                       f'{hx(trig)} {hx(d["v_end"])}\n')
    return out


def main():
    ap = argparse.ArgumentParser()
    sub = ap.add_subparsers(dest='cmd', required=True)
    e = sub.add_parser('equiv')
    e.add_argument('--out', default=os.path.join(ROOT, 'tests', 'data', 'scenarios-equiv.txt'))
    e.add_argument('--ref', default=os.path.join(ROOT, 'tests', 'data', 'reference-equiv.txt'))
    s = sub.add_parser('seeds')
    s.add_argument('pairs', nargs='+', help='cls:seed')
    s.add_argument('--out', required=True)
    s.add_argument('--ref')
    h = sub.add_parser('heldout')
    h.add_argument('--dir', default=os.path.join(ROOT, 'build', 'heldout'))
    h.add_argument('--parts', type=int, default=20)
    a = ap.parse_args()
    if a.cmd == 'heldout':
        heldout(a.dir, a.parts)
        return
    pairs = equiv_set() if a.cmd == 'equiv' else [(p.split(':')[0], int(p.split(':')[1])) for p in a.pairs]
    head = (f'# exported by tools/export_scenarios.py from fs/scenarios.py (the frozen design, dce0abc) with NumPy '
            f'{np.__version__}; {len(pairs)} scenarios\n')
    with open(a.out, 'w') as f:
        f.write(head)
        for c, sd in pairs:
            f.write(write_scenario(c, sd))
    if a.ref:
        with open(a.ref, 'w') as f:
            f.write(head.replace('scenarios\n', 'scenarios, the reference\'s outcomes for the vehicles '
                                 + ', '.join(VEHICLES) + ' from feasibility/results/v2-final.jsonl.gz\n'))
            f.write('# cls seed vehicle end t_end impact hard_ms brake3_ms trig v_end\n')
            f.writelines(reference(pairs))
    print(f'{a.out}: {len(pairs)} scenarios' + (f'; {a.ref}: {4 * len(pairs)} outcomes' if a.ref else ''))


if __name__ == '__main__':
    main()
