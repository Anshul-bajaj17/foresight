#!/usr/bin/env python3
"""Train the AI: behaviour cloning of the teacher (fs.core.plan), then DAgger rounds in which
the network drives the training scenarios and the teacher labels the states it visited.

    python3 train.py --out net.npz [--workers 18] [--rounds 2]

Training scenarios use seeds from 1,000,000 up; the evaluation uses seeds below 1,000,000.
"""
import argparse
import json
import multiprocessing as mp
import os
import sys
import time

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from fs import scenarios                                   # noqa: E402
from fs.core import I, NO_ONC, NO_PARK, NOBS, NOM, Net, plan_chunked   # noqa: E402
from fs.drivers import Cfg                                 # noqa: E402
from fs.run import run                                     # noqa: E402


def sample_states(n, rng):
    o = np.zeros((n, NOBS))
    v = rng.uniform(1.0, 33.0, n)
    o[:, I['v']] = v
    vref = np.clip(v + rng.normal(0, 2.5, n), 5, 33)
    keep = rng.random(n) < 0.5
    vref[keep] = np.clip(v[keep], 5, 33)
    o[:, I['vref']] = vref
    curve = rng.random(n) < 0.35
    k = np.where(curve, rng.choice([-1, 1], n) * rng.uniform(1 / 150, 1 / 50, n), 0.0)
    o[:, I['kappa']] = k
    o[:, I['mu']] = rng.uniform(0.3, 1.0, n)
    slide = rng.random(n) < 0.25
    o[:, I['vy']] = np.where(slide, rng.uniform(-3, 3, n) * np.minimum(1, v / 10), rng.normal(0, 0.15, n))
    o[:, I['r']] = v * k + np.where(rng.random(n) < 0.25, rng.uniform(-1, 1, n), rng.normal(0, 0.04, n))
    o[:, I['ey']] = np.where(rng.random(n) < 0.3, rng.uniform(-1.5, 3.8, n), rng.normal(0, 0.25, n))
    o[:, I['epsi']] = np.where(rng.random(n) < 0.25, rng.uniform(-0.35, 0.35, n), rng.normal(0, 0.03, n))
    o[:, I['delta']] = NOM.L * k + np.where(rng.random(n) < 0.3, rng.uniform(-0.3, 0.3, n),
                                            rng.normal(0, 0.03, n))
    o[:, I['a']] = np.where(rng.random(n) < 0.4, rng.uniform(-9, 1.5, n), rng.normal(0, 0.5, n))
    park = rng.random(n) < 0.7
    ypark = np.where(park, rng.uniform(-2.2, -1.85, n), NO_PARK)
    o[:, I['ypark']] = ypark
    ped = rng.random(n) < 0.55
    o[:, I['ped']] = ped
    near = rng.random(n) < 0.5
    o[:, I['pdx']] = np.where(ped, np.where(near, rng.uniform(-3, 20, n), rng.uniform(-3, 50, n)), 60.0)
    emerg = rng.random(n) < 0.5
    o[:, I['py']] = np.where(ped, np.where(emerg & park, ypark + rng.uniform(-1.0, 0.6, n),
                                           rng.uniform(-2.5, 3.0, n)), -3.0)
    o[:, I['pvx']] = np.where(ped, rng.normal(0, 0.7, n), 0.0)
    u = rng.random(n)
    o[:, I['pvy']] = np.where(ped, np.where(u < 0.6, rng.uniform(0, 4, n),
                                            np.where(u < 0.85, 0.0, rng.uniform(-3, 0, n))), 0.0)
    onc = rng.random(n) < 0.25
    o[:, I['odx']] = np.where(onc, rng.uniform(-3, 90, n), NO_ONC[0])
    o[:, I['ov']] = np.where(onc, rng.uniform(5, 15, n), NO_ONC[1])
    return o


def _label(chunk):
    return plan_chunked(chunk, 300)


def label(pool, X, workers):
    parts = np.array_split(X, max(1, workers * 4))
    return np.concatenate(pool.map(_label, parts))


_NET = None


def _init(path):
    global _NET
    _NET = Net.load(path)


def _visit(job):
    cls, seed, kind = job
    scn = scenarios.make(cls, seed)
    _, rec = run(scn, kind, _NET, Cfg(), record_every=40)
    return rec


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--out', required=True)
    ap.add_argument('--workers', type=int, default=18)
    ap.add_argument('--n0', type=int, default=80000)
    ap.add_argument('--rounds', type=int, default=2)
    ap.add_argument('--scen', type=int, default=120, help='training scenarios per class per round')
    ap.add_argument('--hidden', default='96,96')
    ap.add_argument('--epochs', type=int, default=40)
    a = ap.parse_args()
    rng = np.random.default_rng(1)
    t0 = time.time()
    log = {'rounds': []}
    with mp.Pool(a.workers) as pool:
        X = sample_states(a.n0, rng)
        Y = label(pool, X, a.workers)
        print(f'round 0: {len(X)} random states labelled in {time.time() - t0:.0f} s', flush=True)
        net = Net(tuple(int(h) for h in a.hidden.split(',')), seed=0)
        net.train(X, Y, epochs=a.epochs, log=lambda e, l: print(f'  epoch {e} loss {l:.3f}', flush=True)
                  if e % 10 == 9 else None)
        net.save(a.out)
        for r in range(1, a.rounds + 1):
            jobs = [(c, 1_000_000 + 10_000 * r + i, kind) for c in scenarios.CLASSES
                    for i in range(a.scen) for kind in ('normal', 'oracle')]
            with mp.Pool(a.workers, initializer=_init, initargs=(a.out,)) as p2:
                recs = p2.map(_visit, jobs, chunksize=4)
            Xn = np.concatenate([r_ for r_ in recs if len(r_)])
            Yn = label(pool, Xn, a.workers)
            X, Y = np.concatenate([X, Xn]), np.concatenate([Y, Yn])
            print(f'round {r}: +{len(Xn)} visited states, {len(X)} in all, {time.time() - t0:.0f} s', flush=True)
            net.train(X, Y, epochs=a.epochs, seed=r,
                      log=lambda e, l: print(f'  epoch {e} loss {l:.3f}', flush=True) if e % 10 == 9 else None)
            net.save(a.out)
            log['rounds'].append(dict(round=r, visited=int(len(Xn)), total=int(len(X))))
    # held-out accuracy on fresh random states
    Xt = sample_states(4000, np.random.default_rng(99))
    with mp.Pool(a.workers) as pool:
        Yt = label(pool, Xt, a.workers)
    err = np.abs(net(Xt) - Yt)
    log.update(n0=a.n0, hidden=a.hidden, epochs=a.epochs, seconds=round(time.time() - t0),
               heldout_mae_delta=float(err[:, 0].mean()), heldout_mae_a=float(err[:, 1].mean()),
               heldout_p95_delta=float(np.percentile(err[:, 0], 95)),
               heldout_p95_a=float(np.percentile(err[:, 1], 95)), macs=net.macs())
    np.savez_compressed(a.out.replace('.npz', '-data.npz'), X=X, Y=Y)
    with open(a.out.replace('.npz', '-train.json'), 'w') as f:
        json.dump(log, f, indent=1)
    print(json.dumps(log, indent=1))


if __name__ == '__main__':
    main()
