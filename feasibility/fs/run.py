"""Run one scenario with one vehicle, at 1 kHz, and measure it."""
import numpy as np

from . import drivers, foresight2
from .world import DT, World


def _longest(b):
    """Length in ms (ticks) of the longest run of True."""
    if not b.any():
        return 0
    d = np.diff(np.concatenate([[0], b.astype(np.int8), [0]]))
    return int((np.nonzero(d == -1)[0] - np.nonzero(d == 1)[0]).max())


def run(scn, kind, net, cfg, record_every=0, keep=False):
    """keep=True also returns the applied command of every tick and, for foresight, what the
    loop applied (fs.foresight2 modes), for the paired comparison in evaluate.py."""
    # The table's slots for a stalled AI are consulted only when the AI stops publishing,
    # which in these scenarios happens only in class kill; elsewhere they are left out to
    # save host time (behaviour is the same). Their size is reported from the kill class.
    cfg.stall_slots = scn.get('kill') is not None
    w = World(scn)
    d = foresight2.make2(kind, net, scn, cfg)
    n = int(round(scn['T'] / DT))
    us = np.zeros((n, 2))
    ss = np.zeros(n)
    vs = np.zeros(n)
    rec = []
    k = 0
    for k in range(n):
        t = k * DT
        m = w.sense()
        if record_every and k % record_every == 0:
            rec.append(m.obs.copy())
        u = d.tick(t, m)
        us[k], ss[k], vs[k] = u, w.x[0], w.x[3]
        w.step(u)
        if w.end:
            break
    n = k + 1
    out = dict(cls=scn['cls'], seed=scn['seed'], vehicle=d.name,
               end=w.end[0] if w.end else 'ok', t_end=w.end[1] if w.end else n * DT,
               impact=w.end[2] if w.end else 0.0, min_clear=w.min_clear, max_ey=w.max_ey,
               max_beta=w.max_beta, t_det=w.t_det, t_zone=w.t_zone, t_onset=w.t_onset,
               v_end=float(w.x[3]), surface=scn.get('surface'), detail=scn.get('detail'))
    # hard braking (phantom braking in class benign): the longest run of ticks with an applied
    # acceleration demand at or below -5 m/s^2 (and -3 m/s^2), and the lowest speed
    out['hard_ms'] = _longest(us[:n, 1] <= -5.0)
    out['brake3_ms'] = _longest(us[:n, 1] <= -3.0)
    out['v_min'] = float(vs[:n].min()) if n else float(w.x[3])
    out['vref'] = scn['vref']
    if scn.get('kill'):
        out['t_kill'] = scn['kill']['t_kill']
        out['t_restart'] = scn['kill']['t_restart']
    # reaction: from the first moment any sensor showed the hazard to the first command change
    cand = [x for x in (w.t_det, w.t_zone) if x is not None]
    t0 = min(cand) if cand else w.t_onset
    if t0 is not None and w.t_onset is not None:
        t0 = min(t0, w.t_onset)
    if t0 is not None:
        k0 = int(round(t0 / DT))
        if 0 < k0 < n:
            ref = us[k0 - 1]
            ch = np.nonzero((np.abs(us[k0:n, 0] - ref[0]) > 0.01) | (us[k0:n, 1] - ref[1] < -1.0))[0]
            out['react'] = float(ch[0] * DT) if len(ch) else None
            chb = np.nonzero(us[k0:n, 1] - ref[1] < -1.0)[0]
            out['react_brake'] = float(chb[0] * DT) if len(chb) else None
            chs = np.nonzero(np.abs(us[k0:n, 0] - ref[0]) > 0.02)[0]
            out['react_steer'] = float(chs[0] * DT) if len(chs) else None
            st = np.nonzero(vs[k0:n] < 0.05)[0]
            out['stop_dist'] = float(ss[k0 + st[0]] - ss[k0]) if len(st) else None
    # the hazard: the first moment it could be sensed (a zone return, a track, a patch or gust)
    t_hz = t0
    out['t_hz'] = t_hz
    k_hz = n - 1 if t_hz is None else min(n - 1, int(round(t_hz / DT)))
    out['dist_pre'] = float(ss[k_hz] - ss[0]) if n else 0.0
    out['dist'] = float(ss[n - 1] - ss[0]) if n else 0.0
    if isinstance(d, foresight2.BrakeRule2) or d.name.startswith('brake-ttc'):
        out['trig'] = d.log.get('trig')
    if isinstance(d, foresight2.Foresight2):
        evs = []
        for e in d.events:
            evs.append(dict(kind=e['kind'], t_on=e['t_on'], t_match=e['t_match'], what=e['what'],
                            conflict=e['conflict'], fallback=e['fallback'], latched=e['latched'],
                            zones=e['zones'], t_release=e.get('t_release'),
                            diverged=e.get('diverged'), stall=e.get('stall'),
                            err_d=float(np.mean(e['err_d'])) if e['err_d'] else None,
                            err_a=float(np.mean(e['err_a'])) if e['err_a'] else None))
        out['events'] = evs
        out['max_lookups'] = d.max_lookups
        if d.istats:
            out['hyp'] = float(np.mean([s['hyp'] for s in d.istats]))
            out['cells'] = float(np.mean([s['cells'] for s in d.istats]))
            out['conflicts'] = float(np.mean([s['conflicts'] for s in d.istats]))
            out['brake_cells'] = float(np.mean([s.get('brake_cells', 0) for s in d.istats]))
            out['evals'] = float(np.mean([s['evals'] for s in d.istats]))
    from .reflex import Foresight3
    if isinstance(d, Foresight3):
        out['events'] = [dict(t_on=e['t_on'], t_off=e['t_off'], first=e['first'], reflex=e['reflex'],
                              brake=e['brake'], stall=e['stall'], x0=e['x0'], ylo0=e['ylo0'], yhi0=e['yhi0'], left=e['left'], hold=e.get('hold', 0), inpath0=e.get('inpath0'),
                              err_d=float(np.mean(e['err_d'])) if e['err_d'] else None,
                              err_a=float(np.mean(e['err_a'])) if e['err_a'] else None,
                              n_err=len(e['err_d']))
                         for e in d.events]
        out['out_env'] = d.out_env
        out['max_hist'], out['max_nz'] = d.max_hist, d.max_nz
        if d.istats:
            out['futures'] = float(np.mean([s['futures'] for s in d.istats]))
            out['samples'] = float(np.mean([s['samples'] for s in d.istats]))
            out['rmse_d'] = float(np.mean([s['rmse_d'] for s in d.istats]))
            out['rmse_a'] = float(np.mean([s['rmse_a'] for s in d.istats]))
    if record_every:
        return out, np.array(rec)
    if keep:
        modes = bytes(d.modes) if isinstance(d, (foresight2.Foresight2, Foresight3)) else None
        return out, us[:n].copy(), modes
    return out
