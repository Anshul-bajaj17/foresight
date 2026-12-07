import sys, numpy as np, multiprocessing as mp
sys.path.insert(0, '.')
from fs.core import Net
from fs import scenarios
from fs.drivers import Cfg
from fs import foresight2 as F
from fs.fast import sensor_pose
from fs.world import World, DT
JS = (0, 5, 10, 15, 20, 40, 80)
def job(a):
    cls, seed, ss = a
    net = Net.load('net.npz')
    if not ss:
        F.side_slip = lambda o0, ay, mu, k: float(o0[F.I['vy']])
    scn = scenarios.make(cls, seed); cfg = Cfg(L=0.1, LF=0.1); cfg.stall_slots = False
    w = World(scn); d = F.Foresight2(net, scn, cfg, True)
    d.on_event = lambda t, m, tab, valid: d.cmd
    tabs = {}
    orig = F.imagine2
    poses = []
    for k in range(int(scn['T'] / DT)):
        t = k * DT; m = w.sense()
        u = d.tick(t, m)
        if d.pending:
            for (ta, kind, p) in d.pending:
                if kind == 'table' and id(p) not in tabs: tabs[id(p)] = p
        poses.append(sensor_pose(w.x[0], w.x[1], w.x[2]))
        w.step(u)
        if w.t_zone is not None or w.t_onset is not None or w.end: break
    P = np.array(poses)
    err = {j: [] for j in JS}
    for T in tabs.values():
        k0 = int(round(T.t_obs / DT))
        for j in JS:
            k = k0 + 10 * j
            if k < len(P):
                err[j].append((P[k, 0] - T.sx[j], P[k, 1] - T.sy[j], P[k, 2] - T.ps[j]))
    return {j: np.array(v) for j, v in err.items()}
if __name__ == '__main__':
    for ss in (True, False):
        jobs = [(c, b + i, ss) for c, b in (('child', 1), ('object', 151), ('kill', 751), ('ooc', 601)) for i in range(10)]
        with mp.Pool(19) as p:
            res = p.map(job, jobs)
        print('side_slip correction' if ss else 'no correction')
        for j in JS:
            a = np.concatenate([r[j] for r in res if len(r[j])])
            print('  j=%3d n=%4d  dx mean %+.3f sd %.3f   dy mean %+.3f sd %.3f   dpsi mean %+.4f sd %.4f  |dpsi| p99 %.4f' % (
                j, len(a), a[:, 0].mean(), a[:, 0].std(), a[:, 1].mean(), a[:, 1].std(), a[:, 2].mean(), a[:, 2].std(), np.percentile(abs(a[:, 2]), 99)))
