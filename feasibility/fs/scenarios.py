"""Reality: the scenario generator. Written before the imagination was tuned, and kept apart
from it on purpose: continuous random parameters, behaviour the AI does not model (children
who stop, run at an angle or are already running; animals; objects that appear), and the
vehicle's own parameters differ from the AI's model.

Classes:
    child   a child steps or runs out between parked cars (dry or wet road)
    object  an object appears in the lane ahead (falling load)
    slip    a low-friction patch in a curve
    gust    a side gust at road speed
    ooc     out of catalogue: a pedestrian crossing from the left, a fast animal, a runner at
            a shallow angle; none of these is imagined, so the honest answer is to brake
    kill    the AI process dies mid-drive and is restarted later; sometimes a child steps out
            while it is down
    benign  a pedestrian at a gap between parked cars who never enters the vehicle's path: stands
            at the gap, or steps out and stops before the path (for phantom braking; v2)
"""
import math

import numpy as np

from .core import FRONT, NOM

KMH = 1 / 3.6
CLASSES = ('child', 'object', 'slip', 'gust', 'ooc', 'kill', 'benign')


def _mismatch(rng):
    f = rng.uniform(0.9, 1.15)
    return dict(m=1500 * f, Iz=2500 * f * rng.uniform(0.95, 1.05),
                Cf=90000 * rng.uniform(0.85, 1.15), Cr=110000 * rng.uniform(0.85, 1.15),
                tau_a=0.08 * rng.uniform(0.8, 1.25), h=0.55 * rng.uniform(0.9, 1.1))


def _road_mu(rng):
    return (rng.uniform(0.8, 1.0), 'dry') if rng.random() < 0.5 else (rng.uniform(0.4, 0.6), 'wet')


def _parked(rng, x_from=12.0, x_to=200.0):
    cars, gaps, x = [], [], x_from
    while x < x_to:
        ln = rng.uniform(4.0, 5.0)
        cars.append((x, x + ln))
        x += ln
        g = rng.uniform(0.5, 2.5)
        gaps.append((x, x + g))
        x += g
    return cars, gaps, rng.uniform(-2.15, -1.9)


def _from_gap(rng, gaps, lo, hi, yin, radius):
    cand = [g for g in gaps if lo <= g[0] <= hi] or gaps[:1]
    g = cand[rng.integers(len(cand))]
    xc = rng.uniform(g[0] + radius, g[1] - radius) if g[1] - g[0] > 2 * radius else 0.5 * (g[0] + g[1])
    depth = rng.uniform(0.2, 1.0)
    return xc, yin - depth - radius, depth


def _base(cls, seed, rng):
    return dict(cls=cls, seed=seed, phase=float(rng.uniform(0.0, 0.1)), params=_mismatch(rng))


def child(seed, rng=None, time_trigger=None):
    rng = rng or np.random.default_rng(seed)
    s = _base('child', seed, rng)
    v = rng.uniform(30, 50) * KMH
    mu, surf = _road_mu(rng)
    cars, gaps, yin = _parked(rng)
    r = rng.uniform(0.18, 0.28)
    if time_trigger is None:
        xc, y0, depth = _from_gap(rng, gaps, 40, 80, yin, r)
        trig = dict(trig_dx=float(rng.uniform(6, 40)))
        t_start = (xc - trig['trig_dx'] - FRONT) / v
    else:
        lo = v * time_trigger + FRONT + 6
        xc, y0, depth = _from_gap(rng, gaps, lo, lo + 24, yin, r)
        trig = dict(trig_t=float(time_trigger))
        t_start = time_trigger
    th = math.radians(rng.uniform(-35, 35))
    vmax = rng.uniform(1.0, 3.5)
    stop = rng.random() < 0.4
    travel = (depth + r + rng.uniform(0.3, 2.2)) / math.cos(th) if stop else None
    s.update(vref=v, mu=mu, surface=surf, cars=cars, yin=yin, T=min(t_start + 4.0, 12.0),
             objs=[dict(oid=1, x=xc, y=y0, theta=th, vmax=vmax, acc=rng.uniform(2, 5),
                        v0=vmax if rng.random() < 0.4 else 0.0, travel=travel, radius=r, **trig)],
             detail=dict(vmax=vmax, theta=math.degrees(th), stops=stop, depth=depth))
    if rng.random() < 0.3:
        vo = rng.uniform(8, 14)
        s['onc'] = dict(front=xc + vo * (t_start + rng.uniform(0.3, 2.0)), v=vo)
    return s


def obj(seed, rng=None):
    rng = rng or np.random.default_rng(seed)
    s = _base('object', seed, rng)
    v = rng.uniform(30, 60) * KMH
    mu, surf = _road_mu(rng)
    s.update(vref=v, mu=mu, surface=surf, T=0.0)
    if rng.random() < 0.5:
        cars, gaps, yin = _parked(rng)
        s.update(cars=cars, yin=yin)
    x = rng.uniform(40, 80)
    trig = rng.uniform(8, 40)
    s['objs'] = [dict(oid=1, x=x, y=rng.uniform(-1.2, 1.2), radius=rng.uniform(0.2, 0.35),
                      appear=True, trig_dx=trig)]
    s['T'] = (x - trig - FRONT) / v + 4.0
    return s


def slip(seed, rng=None):
    rng = rng or np.random.default_rng(seed)
    s = _base('slip', seed, rng)
    R = rng.uniform(60, 150)
    k = (1 if rng.random() < 0.5 else -1) / R
    mu = rng.uniform(0.6, 1.0)
    ay = rng.uniform(0.45, 0.75) * mu * 9.81
    v = min(math.sqrt(ay * R), 25.0)
    patch = (rng.uniform(25, 45), rng.uniform(3, 25), rng.uniform(0.1, 0.45))
    s.update(vref=v, mu=mu, kappa=k, patch=patch, delta0=NOM.L * k + 0.0032 * v * v * k,
             T=(patch[0] + patch[1]) / v + 3.0, detail=dict(R=R, ay_frac=ay / (mu * 9.81)))
    return s


def gust(seed, rng=None):
    rng = rng or np.random.default_rng(seed)
    s = _base('gust', seed, rng)
    v = rng.uniform(70, 120) * KMH
    g = dict(t0=rng.uniform(1.0, 2.0), F=(1 if rng.random() < 0.5 else -1) * rng.uniform(800, 3000),
             rise=rng.uniform(0.05, 0.3), dur=rng.uniform(0.5, 2.0), arm=rng.uniform(0.0, 0.6))
    s.update(vref=v, mu=rng.uniform(0.6, 1.0), gust=g, T=g['t0'] + g['dur'] + 1.5)
    return s


def ooc(seed, rng=None):
    rng = rng or np.random.default_rng(seed)
    s = _base('ooc', seed, rng)
    v = rng.uniform(30, 50) * KMH
    mu, surf = _road_mu(rng)
    cars, gaps, yin = _parked(rng)
    u = rng.random()
    trig = rng.uniform(6, 40)
    if u < 0.4:
        what = 'left'
        x = rng.uniform(50, 80)
        o = dict(oid=1, x=x, y=rng.uniform(5.6, 6.5), theta=math.pi + math.radians(rng.uniform(-25, 25)),
                 vmax=rng.uniform(1.0, 3.0), acc=rng.uniform(2, 5), v0=0.0, trig_dx=trig, radius=0.25)
    elif u < 0.7:
        what = 'animal'
        x, y0, _ = _from_gap(rng, gaps, 40, 80, yin, 0.3)
        o = dict(oid=1, x=x, y=y0, theta=math.radians(rng.uniform(-20, 20)), vmax=rng.uniform(5, 9),
                 acc=8.0, v0=0.0, trig_dx=trig, radius=0.3)
    else:
        what = 'runner'
        x, y0, _ = _from_gap(rng, gaps, 40, 80, yin, 0.25)
        o = dict(oid=1, x=x, y=y0, theta=math.radians(rng.uniform(50, 75)), vmax=rng.uniform(2.5, 4.0),
                 acc=4.0, v0=0.0, trig_dx=trig, radius=0.25)
    s.update(vref=v, mu=mu, surface=surf, cars=cars, yin=yin, objs=[o],
             T=(o['x'] - trig - FRONT) / v + 4.0, detail=dict(what=what))
    return s


def kill(seed, rng=None):
    rng = rng or np.random.default_rng(seed)
    t_kill = rng.uniform(1.0, 2.0)
    restart = rng.uniform(0.4, 1.5)
    if rng.random() < 0.6:
        s = child(seed, rng, time_trigger=t_kill + rng.uniform(0.0, 0.7))
    else:
        s = _base('kill', seed, rng)
        v = rng.uniform(30, 50) * KMH
        mu, surf = _road_mu(rng)
        cars, gaps, yin = _parked(rng)
        s.update(vref=v, mu=mu, surface=surf, cars=cars, yin=yin, objs=[])
    s['cls'] = 'kill'
    s['kill'] = dict(t_kill=t_kill, t_restart=t_kill + restart)
    s['T'] = t_kill + 3.0
    return s


def benign(seed, rng=None):
    """A pedestrian at a gap between parked cars who never enters the vehicle's path. 40% stand
    at the gap; 60% step out (from standing, at an angle) and stop with their leading edge
    between 0.1 m behind and 0.5 m beyond the line of the parked cars, at least 0.5 m outside the
    vehicle's side if it keeps its lane. Braking hard here is phantom braking."""
    rng = rng or np.random.default_rng(seed)
    s = _base('benign', seed, rng)
    v = rng.uniform(30, 50) * KMH
    mu, surf = _road_mu(rng)
    cars, gaps, yin = _parked(rng)
    r = rng.uniform(0.18, 0.28)
    xc, y0, depth = _from_gap(rng, gaps, 40, 80, yin, r)
    trig_dx = float(rng.uniform(6, 40))
    steps = bool(rng.random() < 0.6)
    th = math.radians(rng.uniform(-35, 35))
    vmax = rng.uniform(0.8, 2.5) if steps else 0.0
    edge = rng.uniform(-0.1, 0.5)
    travel = (depth + edge) / math.cos(th) if steps else None
    s.update(vref=v, mu=mu, surface=surf, cars=cars, yin=yin, T=min((xc + 5.0) / v + 1.0, 14.0),
             objs=[dict(oid=1, x=xc, y=y0, theta=th, vmax=vmax, acc=rng.uniform(2, 5), v0=0.0,
                        travel=travel, radius=r, trig_dx=trig_dx)],
             detail=dict(steps=steps, vmax=vmax, theta=math.degrees(th), edge=edge if steps else None,
                         depth=depth))
    if rng.random() < 0.3:
        vo = rng.uniform(8, 14)
        t_start = (xc - trig_dx - FRONT) / v
        s['onc'] = dict(front=xc + vo * (t_start + rng.uniform(0.3, 2.0)), v=vo)
    return s


GEN = dict(child=child, object=obj, slip=slip, gust=gust, ooc=ooc, kill=kill, benign=benign)


def make(cls, seed):
    return GEN[cls](seed)
