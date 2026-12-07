import sys, numpy as np
sys.path.insert(0, '.')
from fs.core import Net, I
from fs import scenarios
from fs.drivers import Cfg
from fs import foresight2 as F
from fs.world import World, DT
net = Net.load('net.npz')
cls, seed = sys.argv[1], int(sys.argv[2]); t0, t1 = float(sys.argv[3]), float(sys.argv[4])
kinds = sys.argv[5].split(',')
scn = scenarios.make(cls, seed)
print('detail', scn.get('detail'), 'v', round(scn['vref'], 2), 'mu', round(scn['mu'], 2), 'onc', scn.get('onc') is not None)
logs = {}
for kind in kinds:
    cfg = Cfg(L=0.1, LF=0.1); cfg.stall_slots = scn.get('kill') is not None
    w = World(scn); d = F.make2(kind, net, scn, cfg)
    L = []
    for k in range(int(scn['T'] / DT)):
        t = k * DT; m = w.sense(); u = d.tick(t, m)
        o = w.objs[0] if w.objs else None
        st = ''
        if isinstance(d, F.Foresight2) and d.event is not None:
            st = 'LATCH' if d.latch is not None else 'FB'
        L.append((t, u[0], u[1], w.x[3], w.x[1], w.x[2], o.x - w.front() if o else 0, o.y if o else 0, w.min_clear, st))
        w.step(u)
        if w.end: break
    logs[kind] = (L, w.end)
    print(kind, 'end', w.end)
for kind in kinds:
    L, end = logs[kind]
    print('---', kind, end)
    for r in L:
        if t0 <= r[0] <= t1 and int(round(r[0] * 1000)) % 25 == 0:
            print('  t=%.3f d=%+.3f a=%+5.1f v=%5.2f ey=%+.2f epsi=%+.3f | child dx=%5.2f y=%+.2f clear=%.2f %s' % r)
