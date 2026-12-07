#!/usr/bin/env python3
"""Reference data for the host tests of the port (PLAN.md 9.1), recorded from the Python reference.

It must run with the environment of the final run (NumPy 2.5.5): every file it writes names the
NumPy and Python versions, and it refuses to run if feasibility/fs differs from the frozen design
(dce0abc), whose SHA-256 sums are listed below.

    record_inputs.py rng  [--out tests/data/h1_rng.txt]     H1: NumPy's generator for 100 seeds
    record_inputs.py tanh [--out tests/data/h2_tanh.txt]    H2t: np.tanh on a million inputs
    record_inputs.py model [--dir build/data]              H3, H5: the vehicle model and the network
    record_inputs.py world [--dir build/data]              H4: five runs of the world and its sensors
    record_inputs.py rules [--dir build/data]              H10: the brake rules' trigger and release ticks
    record_inputs.py reflex [--dir build/data]             H6 to H9: foresight's AI (its drive, thresholds,
                                                           futures and fit) and its loop, eight runs
    (the last four: tools/record_traces.py)

H1 holds, per seed: SeedSequence(seed).generate_state(4, uint64); SHA-256 of the first 100,000 raw
outputs of PCG64(seed); SHA-256 of the first 100,000 standard normals of default_rng(seed) with the
tail draws (|z| >= the ziggurat's r) set to zero, and each tail draw by itself (the plan allows a tail
draw to differ by one ulp, since it goes through log1p); SHA-256 of 1,000 normal(0.3, 0.05) and of
1,000 random() of a fresh default_rng(seed).

H2t holds SHA-256 digests of np.tanh on five sets of 200,000 inputs drawn in turn from one
default_rng(TANH_SEED): a + (b - a) * random() for four ranges, then raw 64-bit patterns read as doubles
(every exponent, subnormals, infinities and NaNs). The C test draws the same inputs with its port of the
generator (H1) and requires the same bits. The first 20 inputs and outputs of each set are listed too.
"""
import argparse
import hashlib
import os
import platform
import sys

import numpy as np

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
FEAS = os.path.join(ROOT, 'feasibility')

# feasibility/fs at dce0abc (the frozen design, PLAN.md decision 1)
FROZEN = {
    'core.py': 'bfa64620696dca2f2ca038846db6f100da9c2f4dfeab66449cf6a06025d0a515',
    'drivers.py': 'dca5806741a982801896fdc56ec1b55760105bf2b3e0f273393e09801b668c11',
    'fast.py': '2e9da61c2d895063329a03327b14fc62df9439fdae093115acbc45f8a7c0920c',
    'foresight2.py': '465c166387d1ce901e4379e1156bc82ddec6679f69a2306b496869ecb5eb5ac5',
    'reflex.py': '44b71bc53fa4172f51d8da6067772437276713144bd819bba62be185699ec9b4',
    'rules.py': 'e6d5a3f6b68ae9265926283322ff46e49e31be701fed59e2ff629414e7958dee',
    'run.py': 'dad856073f4efed537aba6536eb1bb11a1c004e7f75a1ed045b98a69cde32ab4',
    'scenarios.py': 'f8682c66185a07338370895a9b38c03b3081de839eea07d64b5ae377c3a559ee',
    'world.py': '221d5815d9a7ed9b0fb67d0b9e9a683630517f575f9300da65617a7810de629e',
}
NUMPY_VERSION = '2.5.5'
ZIGGURAT_NOR_R = 3.6541528853610087963519472518     # numpy/random/src/distributions/ziggurat_constants.h

N_RAW = 100_000
N_NORMAL = 100_000
N_SMALL = 1_000
TANH_SEED = 20261201
TANH_N = 200_000
TANH_RANGES = ((-25.0, 25.0), (-1.0, 1.0), (-0.3, 0.3), (0.1, 0.26))


def check_frozen():
    for name, want in FROZEN.items():
        with open(os.path.join(FEAS, 'fs', name), 'rb') as f:
            got = hashlib.sha256(f.read()).hexdigest()
        if got != want:
            sys.exit(f'feasibility/fs/{name} is not the frozen design (dce0abc): {got}')
    if np.__version__ != NUMPY_VERSION:
        sys.exit(f'NumPy {np.__version__}: the reference data must come from NumPy {NUMPY_VERSION}')


def header(what):
    return (f'# {what}\n# made by tools/record_inputs.py with NumPy {np.__version__}, '
            f'Python {platform.python_version()}; feasibility/fs is the frozen design (dce0abc)\n')


def sha(a, dtype):
    return hashlib.sha256(np.ascontiguousarray(a, dtype=dtype).tobytes()).hexdigest()


def h1_seeds():
    """100 seeds: edge cases, the world's seeds of the equivalence set (seed * 7919 + 13, PLAN.md 6.3)
    and seeds of the AI's fits (int(t_obs * 1000) + 7)."""
    seeds = [0, 1, 2, 7, 13, 2**32 - 1, 2**32, 2**63, 2**64 - 1]
    for ci in range(7):                                   # scenarios.CLASSES, in order
        for i in range(9):
            seeds.append((3_000_000 + 10_000 * ci + i) * 7919 + 13)
    for k in range(28):
        seeds.append(int((0.0371 + 0.5 * k) * 1000) + 7)
    assert len(seeds) == 100 and len(set(seeds)) == 100
    return seeds


def cmd_rng(a):
    out = [header('H1: NumPy\'s generator (PCG64, SeedSequence, the ziggurat normal) for 100 seeds')]
    out.append(f'# per seed: state words, sha256 of {N_RAW} raw outputs, sha256 of {N_NORMAL} standard '
               f'normals with tail draws zeroed, the tail draws, sha256 of {N_SMALL} normal(0.3, 0.05) '
               f'and of {N_SMALL} random()\n')
    for seed in h1_seeds():
        ss = np.random.SeedSequence(seed)
        st = ss.generate_state(4, np.uint64)
        raw = np.random.PCG64(seed).random_raw(N_RAW)
        z = np.random.default_rng(seed).standard_normal(N_NORMAL)
        tail = np.nonzero(np.abs(z) >= ZIGGURAT_NOR_R)[0]
        zm = z.copy()
        zm[tail] = 0.0
        g = np.random.default_rng(seed)
        nl = g.normal(0.3, 0.05, N_SMALL)
        rd = np.random.default_rng(seed).random(N_SMALL)
        out.append(f'seed {seed}\n')
        out.append('state ' + ' '.join(f'{int(w):016x}' for w in st) + '\n')
        out.append(f'raw {sha(raw, "<u8")}\n')
        out.append(f'normal_masked {sha(zm, "<f8")}\n')
        out.append(f'tails {len(tail)}\n')
        for i in tail:
            out.append(f'tail {int(i)} {float(z[i]).hex()}\n')
        out.append(f'normal_loc {sha(nl, "<f8")}\n')
        out.append(f'random {sha(rd, "<f8")}\n')
        out.append('end\n')
    with open(a.out, 'w') as f:
        f.writelines(out)
    print(f'{a.out}: {len(h1_seeds())} seeds')


def cmd_tanh(a):
    out = [header('H2t: np.tanh, NumPy\'s own float64 tanh, on a million inputs')]
    out.append(f'seed {TANH_SEED}\nn {TANH_N}\n')
    g = np.random.default_rng(TANH_SEED)
    sets = []
    for lo, hi in TANH_RANGES:
        x = lo + (hi - lo) * g.random(TANH_N)
        sets.append((f'range {lo.hex()} {hi.hex()}', x))
    x = g.bit_generator.random_raw(TANH_N).view(np.float64)
    sets.append(('bits', x))
    for name, x in sets:
        with np.errstate(all='ignore'):
            y = np.tanh(x)
        out.append(f'{name} {sha(y, "<f8")}\n')
        for k in range(20):
            out.append(f'pair {int(x[k:k+1].view(np.uint64)[0]):016x} {int(y[k:k+1].view(np.uint64)[0]):016x}\n')
    with open(a.out, 'w') as f:
        f.writelines(out)
    print(f'{a.out}: {len(sets)} sets of {TANH_N}')


def _traces(a, what):
    sys.path.insert(0, os.path.join(ROOT, 'tools'))
    import record_traces
    os.makedirs(a.dir, exist_ok=True)
    if what == 'model':
        record_traces.cmd_model(a.dir)
    elif what == 'reflex':
        record_traces.cmd_reflex(a.dir)
    elif what == 'world':
        record_traces.cmd_world(a.dir)
    else:
        from export_scenarios import equiv_set
        record_traces.cmd_rules(a.dir, [p for p in equiv_set() if p[0] in ('child', 'object', 'benign', 'ooc')])


def main():
    ap = argparse.ArgumentParser()
    sub = ap.add_subparsers(dest='cmd', required=True)
    r = sub.add_parser('rng')
    r.add_argument('--out', default=os.path.join(ROOT, 'tests', 'data', 'h1_rng.txt'))
    r = sub.add_parser('tanh')
    r.add_argument('--out', default=os.path.join(ROOT, 'tests', 'data', 'h2_tanh.txt'))
    for what in ('model', 'world', 'rules', 'reflex'):
        r = sub.add_parser(what)
        r.add_argument('--dir', default=os.path.join(ROOT, 'build', 'data'))
    a = ap.parse_args()
    check_frozen()
    if a.cmd in ('model', 'world', 'rules', 'reflex'):
        _traces(a, a.cmd)
    else:
        dict(rng=cmd_rng, tanh=cmd_tanh)[a.cmd](a)


if __name__ == '__main__':
    main()
