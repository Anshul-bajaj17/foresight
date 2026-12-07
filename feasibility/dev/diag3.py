import sys, numpy as np
sys.path.insert(0, '.')
from fs.core import Net, FRONT
from fs import scenarios
from fs.drivers import Cfg
from fs.foresight2 import make2, THR_R, THR_AY
from fs.fast import Z_CEN, cast_boxes, cast_circles, sensor_pose
from fs.world import World, DT
net = Net.load('net.npz')
cls, seed, kind = sys.argv[1], int(sys.argv[2]), sys.argv[3]
scn = scenarios.make(cls, seed); cfg = Cfg(L=0.1, LF=0.1); cfg.stall_slots = scn.get('kill') is not None
print('scn', {k: v for k, v in scn.items() if k not in ('cars',)})
print('cars', [(round(a,1), round(b,1)) for a, b in scn.get('cars', [])][:12])
w = World(scn); d = make2(kind, net, scn, cfg)
nprint = 0
for k in range(int(scn['T']/DT)):
    t = k*DT; m = w.sense(); n0 = len(d.events); u = d.tick(t, m); w.step(u)
    if len(d.events) > n0 and nprint < 10:
        ev = d.events[-1]; tab = d.table; j = int((t - tab.t_obs)/0.01)
        if ev['kind'] == 1:
            sx, sy, ps = sensor_pose(w.x[0], w.x[1], w.x[2])
            rb, wb = cast_boxes(np.array([sx]), np.array([sy]), np.array([ps]), w.boxes)
            live = [o for o in w.objs if o.exists]
            print('t=%.3f RANGE  actual sensor (%.2f %.3f %.4f) pred j=%d (%.2f %.3f %.4f)' % (t, sx, sy, ps, j, tab.sx[j], tab.sy[j], tab.ps[j]))
            for i in d.dev[:4]:
                hit = int(wb[0][i])
                what = 'box%d %s' % (hit, np.round(w.boxes[hit], 1)) if hit >= 0 else 'none'
                for o in live:
                    rc, _ = cast_circles(np.array([sx]), np.array([sy]), np.array([ps]), np.array([[o.x]]), np.array([[o.y]]), np.array([[o.r]]))
                    if rc[0][i] < rb[0][i]: what = 'obj at (%.1f %.2f) r=%.2f started=%s' % (o.x, o.y, o.r, o.started)
                print('   zone %d (%.1f deg) zr=%.2f zv=%.2f thr=%.2f rhat[j-1:j+2]=%s nb rhat=%s  hit: %s' % (i, np.degrees(Z_CEN[i]), m.fast.zr[i], m.fast.zv[i], tab.thr[j][i],
                      np.round(tab.rhat[max(j-1,0):j+2, i], 2), np.round(tab.rhat[j, max(i-2,0):i+3], 2), what))
        else:
            print('t=%.3f IMU er=%.3f ea=%.3f r=%.3f ay=%.2f nom_r=%.3f nom_ay=%.2f off=%s' % (t, d.er, d.ea, m.fast.r, m.fast.ay, tab.nom_r[j], tab.nom_ay[j], getattr(tab, 'off', None)))
        nprint += 1
    if w.end: break
print('end', w.end, 'events', len(d.events), [(round(e['t_on'],3), e['kind'], e['what']) for e in d.events][:20])
