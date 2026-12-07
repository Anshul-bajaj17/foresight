import sys, numpy as np
sys.path.insert(0, '.')
from fs.core import Net, I
from fs import scenarios
from fs.drivers import Cfg
from fs import foresight2 as F
from fs.fast import Z_CEN, cast_boxes, cast_circles, sensor_pose
from fs.world import World, DT
net = Net.load('net.npz')
cls, seed = sys.argv[1], int(sys.argv[2])
scn = scenarios.make(cls, seed); cfg = Cfg(L=0.1, LF=0.1); cfg.stall_slots = False
print('detail', scn.get('detail'), 'v', round(scn['vref'],2), 'mu', round(scn['mu'],2), 'obj', {k: round(v,2) if isinstance(v,float) else v for k,v in scn['objs'][0].items()})
w = World(scn); d = F.Foresight2(net, scn, cfg, True); d.on_event = lambda t, m, tab, valid: d.cmd
for k in range(int(scn['T'] / DT)):
    t = k * DT; m = w.sense(); u = d.tick(t, m)
    o = w.objs[0]
    if w.t_zone is not None and t <= w.t_zone + 0.35 and k % 5 == 0:
        tab = d.table; j = int((t - tab.t_obs) / 0.01)
        sx, sy, ps = sensor_pose(w.x[0], w.x[1], w.x[2])
        rc, _ = cast_circles(np.array([sx]), np.array([sy]), np.array([ps]), np.array([[o.x]]), np.array([[o.y]]), np.array([[o.r]]))
        zs = np.nonzero(np.isfinite(rc[0]))[0]
        vis = [i for i in zs if abs(m.fast.zr[i] - rc[0][i]) < 0.2]
        print('t=%.3f tab_obs=%.2f knows_ped=%s child (%.2f, %.2f) dx=%.1f started=%s | ' % (t, tab.t_obs, getattr(tab, 'knows', '?'), o.x, o.y, o.x - sx, o.started),
              ' '.join('z%d r=%.2f thr=%.2f rhat=%.2f' % (i, m.fast.zr[i], tab.thr[j][i], tab.rhat[j][i]) for i in vis[:3]), '| devcnt', d.devcnt[vis].tolist() if vis else '')
    w.step(u)
    if w.end or (w.t_zone is not None and t > w.t_zone + 0.4): break
print('events', [(round(e['t_on'],3), e['kind']) for e in d.events])
