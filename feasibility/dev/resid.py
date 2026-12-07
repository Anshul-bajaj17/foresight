"""Monitor mode: drive as 'normal', run Foresight's detection alongside, record residuals and
events relative to when the hazard became visible. Dev seeds only."""
import sys, json, time, multiprocessing as mp, numpy as np
sys.path.insert(0, '.')
from fs.core import Net
from fs import scenarios
from fs.drivers import Cfg
from fs import foresight2 as F
from fs.world import World, DT

class Mon(F.Foresight2):
    def __init__(s, *a, **k):
        super().__init__(*a, **k); s.log_er, s.log_ea, s.log_dev = [], [], []
    def fast(s, t, m):
        u = super().fast(t, m)
        s.log_er.append(s.er); s.log_ea.append(s.ea); s.log_dev.append(len(s.dev))
        return u
    def on_event(s, t, m, tab, valid):
        super().on_event(t, m, tab, valid)       # match as usual, but drive as normal
        return s.cmd

import os
def job(a):
    cls, seed = a
    for kv in os.environ.get('FSET', '').split(','):
        if kv:
            k, v = kv.split('='); setattr(F, k, type(getattr(F, k))(float(v)))
    net = Net.load('net.npz')
    scn = scenarios.make(cls, seed); cfg = Cfg(L=0.1, LF=0.1); cfg.stall_slots = scn.get('kill') is not None
    w = World(scn); d = Mon(net, scn, cfg, True)
    t0 = time.time()
    for k in range(int(scn['T'] / DT)):
        t = k * DT; m = w.sense(); u = d.tick(t, m); w.step(u)
        if w.end: break
    cand = [x for x in (w.t_zone, w.t_onset, w.t_det) if x is not None]
    thz = min(cand) if cand else None
    np.savez_compressed('%s/runs/resid/%s-%d.npz' % (sys.argv[1], cls, seed), er=np.array(d.log_er, np.float32),
                        ea=np.array(d.log_ea, np.float32), dev=np.array(d.log_dev, np.int16))
    evs = [dict(t=round(e['t_on'], 3), k=e['kind'], what=e['what'], z=e['zones'], m=e['t_match'] is not None) for e in d.events]
    return dict(cls=cls, seed=seed, thz=thz, t_zone=w.t_zone, t_onset=w.t_onset, t_det=w.t_det, end=w.end[0] if w.end else 'ok',
                t_end=w.t, evs=evs, host=round(time.time() - t0, 1))

if __name__ == '__main__':
    n = int(sys.argv[2])
    jobs = [(c, b + i) for c, b in (('child', 1), ('object', 151), ('slip', 301), ('gust', 451), ('ooc', 601), ('kill', 751)) for i in range(n)]
    with mp.Pool(19) as p, open('%s/runs/resid/summary%s.jsonl' % (sys.argv[1], os.environ.get('TAG', '')), 'w') as f:
        for r in p.imap_unordered(job, jobs):
            f.write(json.dumps(r, default=float) + '\n'); f.flush()
