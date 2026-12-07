"""The vehicles' control stacks, all driven by the same network ("the AI").

    normal      the AI every 100 ms; its command is applied when it is ready and held.
    brake-latch normal + a 1 kHz emergency-brake rule: full braking on a predicted conflict
                with a detected object (and, with stab, on a yaw/side-slip anomaly), held
                until standstill or until the conflict has been gone for 0.3 s.
    brake-hand  the same rule, but braking ends when the AI's first command made after the
                trigger arrives (the AI takes over).
    foresight   the AI every 100 ms publishes its command and a table of prepared responses;
                a 1 kHz loop matches live data against the table and applies the match in the
                same tick; no match: full braking. With full=True the loop also follows the
                AI's predicted nominal trajectory with its affine laws at 1 kHz.
    oracle      the AI evaluated every 1 ms on live data (an upper bound, not a demo vehicle).

All vehicles share the same watchdog and controlled stop when the AI is silent.
"""
import math

import numpy as np

from .core import (FRONT, G, HALF_W, I, NO_PARK, NOBS, NOM, PED_R, ROAD_LEFT, deriv, ego_to_obs,
                   inner_law, obs_to_ego, step)
from .world import track_sigma

PED, OBJ, ANOM, KNOWN = 1, 2, 3, 4
TAU = np.array([0.0, 0.04, 0.08, 0.12])      # continuation points of a prepared response
EXT = 2.5                                    # box multiple a latched response may drift
HORIZON = 35.5                               # m: objects farther ahead are the AI's business


class Cfg:
    def __init__(self, **kw):
        self.P = 0.1          # AI period
        self.L = 0.02         # AI: observation to command
        self.LF = 0.06        # AI: observation to table (the imagination takes longer)
        self.T_VALID = 1.0    # a table is valid this long after its observation
        self.WATCHDOG = 0.25  # no command for this long: controlled stop
        self.stall_slots = True   # build the table slots used only when the AI stalls
        self.pdx_step = 0.5       # imagination grid: distance step of a pedestrian stepping out
        self.pvy_n = 4            # and how many speeds (from PVY_GRID, evenly thinned)
        for k, v in kw.items():
            setattr(self, k, v)


def controlled_stop(o):
    x = obs_to_ego(o)
    d, a = inner_law(x, o[I['kappa']], o[I['mu']], o[I['vref']], 0.0, -4.0)
    return np.array([float(d), -4.0])


class Anomaly:
    """Residual of the measured yaw rate and side-slip against the nominal model, integrated
    with a slow correction (tau). Works on scalars (the 1 kHz loop) and on arrays (imagination)."""

    def __init__(self, thr_r=0.05, thr_vy=0.12, n=3, tau=0.1):
        self.thr_r, self.thr_vy, self.n, self.tau = thr_r, thr_vy, n, tau
        self.rh = self.vh = None
        self.count = 0

    def update(self, o, u, dt=0.001):
        x = obs_to_ego(o)
        dx, _ = deriv(x, u, o[..., I['mu']], o[..., I['mu']], o[..., I['kappa']], 0.0, 0.0, NOM)
        r, vy = o[..., I['r']], o[..., I['vy']]
        if self.rh is None:
            self.rh, self.vh = np.array(r, float), np.array(vy, float)
        self.rh = self.rh + dt * dx[..., 5] + dt * (r - self.rh) / self.tau
        self.vh = self.vh + dt * dx[..., 4] + dt * (vy - self.vh) / self.tau
        er, ev = r - self.rh, vy - self.vh
        fire = (np.abs(er) > self.thr_r + 0.05 * np.abs(r)) | (np.abs(ev) > self.thr_vy + 0.05 * np.abs(vy))
        self.count = np.where(fire, self.count + 1, 0)
        return self.count >= self.n, er, ev


def aeb_conflict(o):
    """Predicted conflict with the detected object (constant velocities, straight ego path)
    within the time needed to stop plus one second."""
    if o[I['ped']] < 0.5:
        return False
    v = max(o[I['v']], 0.1)
    t = np.arange(0.0, 3.0, 0.02)
    rel = o[I['pdx']] + (o[I['pvx']] - v) * t
    lat = np.abs(o[I['py']] + o[I['pvy']] * t - o[I['ey']])
    hit = (rel <= 0.3) & (rel >= -(FRONT + 2.4)) & (lat <= HALF_W + PED_R + 0.2)
    if not hit.any():
        return False
    tc = t[np.argmax(hit)]
    return tc <= v / (0.9 * o[I['mu']] * G) + 1.0


def relevant(o):
    """Is a detected object on the road, or moving toward it from beside it?"""
    py, pvy, dx = o[I['py']], o[I['pvy']], o[I['pdx']]
    if dx > HORIZON or dx < -1.0:
        return False
    lo = o[I['ypark']] - 0.5 if o[I['ypark']] > NO_PARK + 0.1 else -2.6
    if lo <= py <= ROAD_LEFT:
        return True
    return (py < lo and pvy > 0.5) or (py > ROAD_LEFT and pvy < -0.5)


def affine(u0, K, c, o):
    u = u0 + K @ (o - c)
    return np.array([np.clip(u[0], -0.5, 0.5), np.clip(u[1], -10.0, 2.0)])


# ------------------------------------------------------------------------------ imagination

W_EGO = {'v': 0.8, 'vy': 0.2, 'r': 0.06, 'ey': 0.25, 'epsi': 0.04, 'delta': 0.05, 'a': 2.5,
         'kappa': 0.003, 'mu': 0.05, 'vref': 0.6, 'ypark': 0.2, 'odx': 8.0, 'ov': 2.0}
W_PED = dict(W_EGO, ped=0.5, pdx=0.3, py=0.45, pvx=0.8, pvy=0.45)
W_OBJ = dict(W_EGO, ped=0.5, pdx=0.55, py=0.55, pvx=0.4, pvy=0.4)
W_ANOM = dict(W_EGO, vy=0.3, r=0.1, ey=0.3, epsi=0.06, delta=0.06,
              ped=0.5, pdx=3.0, py=0.5, pvx=0.8, pvy=0.8)
PDX_GRID = np.arange(1.0, 35.01, 0.5)
PVY_GRID = np.array([0.8, 1.6, 2.4, 3.2])
OBJ_DX = np.arange(5.0, 35.01, 1.0)
OBJ_Y = np.array([-1.0, 0.0, 1.0])
KNOWN_VY = np.array([-2.0, -1.0, 0.0, 1.0, 2.0, 3.0])
KNOWN_VX = np.array([-1.0, 0.0, 1.0])
SLIP = [(m, ln) for m in (0.12, 0.25, 0.4) for ln in (6.0, 20.0)]
GUST = [-2500.0, -1200.0, 1200.0, 2500.0]


def wvec(d):
    w = np.full(NOBS, np.inf)
    for k, v in d.items():
        w[I[k]] = v
    return w


class Table:
    pass


def _objs_at(o0, x, tau):
    """Observations of states x (..., 8) at time tau after o0, objects at constant velocity."""
    o = np.broadcast_to(o0, x.shape[:-1] + (NOBS,)).copy()
    ego_to_obs(x, o)
    if o0[I['ped']] > 0.5:
        o[..., I['pdx']] = o0[I['pdx']] + o0[I['pvx']] * tau - x[..., 0]
        o[..., I['py']] = o0[I['py']] + o0[I['pvy']] * tau
    if o0[I['odx']] < 99:
        o[..., I['odx']] = o0[I['odx']] - o0[I['ov']] * tau - x[..., 0]
    return o


def imagine(net, t_obs, o0, cfg, stats=None):
    """One AI cycle of imagination: the nominal prediction, then situations the next second
    may bring, the AI run on each, and a table of prepared responses (affine laws)."""
    kappa, mu = o0[I['kappa']], o0[I['mu']]
    T = Table()
    T.t_obs = t_obs
    # 1) nominal prediction: the AI's own closed loop, policy every 10 ms, 5 ms steps
    x = obs_to_ego(o0)
    nom_x, nom_o = [], []
    for i in range(120):
        o = _objs_at(o0, x, i * 0.01)
        u = net(o)
        nom_x.append(x.copy())
        nom_o.append(o)
        x, _ = step(x, u, 0.01, mu, mu, kappa)
    nom_x, nom_o = np.array(nom_x), np.array(nom_o)
    T.nom_t = t_obs + 0.01 * np.arange(len(nom_o))
    T.nom_c = nom_o
    T.nom_u, T.nom_K = net.jac(nom_o)
    T.w_nom = wvec(W_EGO)
    # 2) objects: a pedestrian stepping out of the parked row, an object appearing in the lane,
    #    the object the AI already sees changing what it does (stops, turns back, speeds up)
    starts, kinds, P, wl, lo, hi = [], [], [], [], [], []

    def add(j, kind, prm, w, a, b):
        starts.append(j); kinds.append(kind); P.append(prm); wl.append(w); lo.append(a); hi.append(b)

    slots = [(t_obs + cfg.LF, t_obs + cfg.LF + 0.25)]
    if cfg.stall_slots:
        slots += [(t_obs + 0.3, t_obs + 0.7), (t_obs + 0.65, t_obs + 1.15)]
    ypark = o0[I['ypark']]
    py_peds = (ypark - 0.7, ypark - 0.1) if ypark > NO_PARK + 0.1 else (-2.9,)
    wped, wobj = wvec(W_PED), wvec(W_OBJ)
    if cfg.pdx_step != 0.5 or cfg.pvy_n != 4:      # a thinner grid gets proportionally wider boxes
        pvys = np.linspace(PVY_GRID[0], PVY_GRID[-1], int(cfg.pvy_n)) if cfg.pvy_n > 1 else PVY_GRID[1:2]
        wped = wvec(dict(W_PED, pdx=0.6 * cfg.pdx_step,
                         pvy=0.56 * (PVY_GRID[-1] - PVY_GRID[0]) / max(cfg.pvy_n - 1, 1)))
    else:
        pvys = PVY_GRID
    known = o0[I['ped']] > 0.5 and 0.0 < o0[I['pdx']] < 40.0
    for (a, b) in slots:
        j = min(int(round((0.5 * (a + b) - t_obs) / 0.01)), len(nom_o) - 1)
        for dx in np.arange(1.0, 35.01, cfg.pdx_step):
            for py in py_peds:
                for vy in pvys:
                    add(j, PED, (dx, py, 0.0, vy), wped, a, b)
        for dx in OBJ_DX:
            for y in OBJ_Y:
                add(j, OBJ, (dx, y, 0.0, 0.0), wobj, a, b)
        if known:
            for frac in (1 / 6, 1 / 2, 5 / 6):
                ts = a + frac * (b - a) - t_obs
                jj = min(int(round(ts / 0.01)), len(nom_o) - 1)
                pdx_s = o0[I['pdx']] + o0[I['pvx']] * ts - nom_x[jj, 0]
                py_s = o0[I['py']] + o0[I['pvy']] * ts
                wk = wvec(dict(W_EGO, ped=0.5, pdx=0.5 * nom_x[jj, 3] * (b - a) / 3 + 0.3,
                               py=0.5 * abs(o0[I['pvy']]) * (b - a) / 3 + 0.3, pvx=0.55, pvy=0.55))
                for vy in KNOWN_VY:
                    for vx in KNOWN_VX:
                        add(jj, KNOWN, (pdx_s, py_s, vx, vy), wk, a, b)
    starts, P = np.array(starts), np.array(P)
    E = len(starts)
    X = nom_x[starts].copy()
    X[:, 0] = 0.0                    # object positions are relative to the ego at that moment
    base = nom_o[starts].copy()
    cs, us, Ks = [], [], []
    tau, oj, uj, Kj = 0.0, None, None, None
    for jj, tj in enumerate(TAU):
        while tau < tj - 1e-9:       # carry on with the previous affine law, 4 ms steps
            o = _ped_obs(base, X, P, tau)
            u = uj + np.einsum('eij,ej->ei', Kj, o - oj)
            X, _ = step(X, u, 0.004, mu, mu, kappa)
            tau += 0.004
        oj = _ped_obs(base, X, P, tj)
        uj, Kj = net.jac(oj)
        cs.append(oj); us.append(uj); Ks.append(Kj)
    c_obj = np.stack(cs, 1); u_obj = np.stack(us, 1); K_obj = np.stack(Ks, 1)
    w_obj = np.array(wl)
    # 3) anomalies: a low-friction patch or a gust starting at a few moments of the next second
    onsets = np.array([cfg.LF + 0.02, 0.15, 0.35, 0.55, 0.75])
    situ = [('slip',) + s for s in SLIP] + [('gust', f) for f in GUST]
    N = len(onsets) * len(situ)
    oi = np.repeat(np.arange(len(onsets)), len(situ))
    si = np.tile(np.arange(len(situ)), len(onsets))
    j0 = np.minimum(np.round(onsets[oi] / 0.01).astype(int), len(nom_o) - 1)
    X = nom_x[j0].copy()
    pstart = X[:, 0] + NOM.lf
    mup = np.array([situ[k][1] if situ[k][0] == 'slip' else mu for k in si])
    plen = np.array([situ[k][2] if situ[k][0] == 'slip' else 0.0 for k in si])
    Fg = np.array([situ[k][1] if situ[k][0] == 'gust' else 0.0 for k in si])
    t_on = onsets[oi]
    det = Anomaly()
    det_t = np.full(N, np.nan)
    det_x = X.copy()
    u = net(_objs_at(o0, X, t_on))
    dt = 0.003
    for k in range(100):
        tt = t_on + k * dt
        o = _objs_at(o0, X, tt)
        if k % 5 == 0:
            u = net(o)
        fired, _, _ = det.update(o, u, dt)
        new = fired & np.isnan(det_t)
        det_t[new] = k * dt
        det_x[new] = X[new]
        if not np.isnan(det_t).any():
            break
        muf = np.where((X[:, 0] + NOM.lf >= pstart) & (X[:, 0] + NOM.lf <= pstart + plen), mup, mu)
        mur = np.where((X[:, 0] - NOM.lr >= pstart) & (X[:, 0] - NOM.lr <= pstart + plen), mup, mu)
        X, _ = step(X, u, dt, muf, mur, kappa, Fg, 0.3 * Fg)
    ok = ~np.isnan(det_t)
    X = det_x[ok]
    tdet = (t_on + det_t)[ok]
    mup, plen, Fg, pstart = mup[ok], plen[ok], Fg[ok], pstart[ok]
    cs, us, Ks = [], [], []
    tau = 0.0
    for jj, tj in enumerate(TAU):
        while tau < tj - 1e-9:
            o = _objs_at(o0, X, tdet + tau)
            u = uj + np.einsum('eij,ej->ei', Kj, o - oj)
            muf = np.where((X[:, 0] + NOM.lf >= pstart) & (X[:, 0] + NOM.lf <= pstart + plen), mup, mu)
            mur = np.where((X[:, 0] - NOM.lr >= pstart) & (X[:, 0] - NOM.lr <= pstart + plen), mup, mu)
            X, _ = step(X, u, dt, muf, mur, kappa, Fg, 0.3 * Fg)
            tau += dt
        oj = _objs_at(o0, X, tdet + tj)
        uj, Kj = net.jac(oj)
        cs.append(oj); us.append(uj); Ks.append(Kj)
    na = int(ok.sum())
    T.c = np.concatenate([c_obj, np.stack(cs, 1)]) if na else c_obj
    T.u = np.concatenate([u_obj, np.stack(us, 1)]) if na else u_obj
    T.K = np.concatenate([K_obj, np.stack(Ks, 1)]) if na else K_obj
    T.w = np.concatenate([w_obj, np.tile(wvec(W_ANOM), (na, 1))])
    T.kind = np.array(kinds + [ANOM] * na)
    T.t_lo = np.concatenate([lo, t_obs + onsets[oi][ok] - 0.1])
    T.t_hi = np.concatenate([hi, t_obs + onsets[oi][ok] + 0.45])
    T.anom_info = [situ[k] for k in si[ok]]
    if stats is not None:
        stats.append((E, na, N))
    return T


def _ped_obs(base, X, P, tau):
    o = base.copy()
    ego_to_obs(X, o)
    o[:, I['ped']] = 1.0
    o[:, I['pdx']] = P[:, 0] + P[:, 2] * tau - X[:, 0]
    o[:, I['py']] = P[:, 1] + P[:, 3] * tau
    o[:, I['pvx']] = P[:, 2]
    o[:, I['pvy']] = P[:, 3]
    return o


# ------------------------------------------------------------------------------ vehicles

class Driver:
    name = 'base'

    def __init__(self, net, scn, cfg):
        self.net, self.cfg = net, cfg
        self.next_cycle = scn['phase']
        self.cmd = np.array(scn.get('u0', (scn.get('delta0', 0.0), 0.0)), float)
        self.cmd_obs_t = -1.0
        self.cmd_meas = None
        self.last_out_t = 0.0
        self.pending = []
        k = scn.get('kill')
        self.t_kill, self.t_restart = (k['t_kill'], k['t_restart']) if k else (math.inf, math.inf)
        self.killed = False
        self.log = {}
        self.u_prev = self.cmd.copy()

    def alive(self, t):
        return not (self.t_kill <= t < self.t_restart)

    def tick(self, t, m):
        if t >= self.t_kill and not self.killed:
            self.pending.clear()
            self.killed = True
        while t >= self.next_cycle - 1e-9:
            if self.alive(self.next_cycle):
                self.cycle(self.next_cycle, m)
            self.next_cycle += self.cfg.P
        while self.pending and self.pending[0][0] <= t + 1e-9:
            _, kind, payload = self.pending.pop(0)
            self.on_output(t, kind, payload)
        u = self.fast(t, m)
        self.u_prev = u
        return u

    def cycle(self, t, m):
        self.pending.append((t + self.cfg.L, 'cmd', (t, self.net(m.obs), m)))
        self.pending.sort(key=lambda e: e[0])

    def on_output(self, t, kind, payload):
        if kind == 'cmd':
            self.cmd_obs_t, self.cmd, self.cmd_meas = payload
            self.last_out_t = t

    def silent(self, t):
        return t - self.last_out_t > self.cfg.WATCHDOG

    def fast(self, t, m):
        if self.silent(t):
            return controlled_stop(m.obs)
        return self.cmd


class Normal(Driver):
    name = 'normal'


class BrakeRule(Driver):
    def __init__(self, net, scn, cfg, variant='latch', stab=True):
        super().__init__(net, scn, cfg)
        self.variant, self.stab = variant, stab
        self.name = 'brake-' + variant + ('' if stab else '-nostab')
        self.det = Anomaly(thr_r=0.08, thr_vy=0.2, n=5)
        self.t_trig = None
        self.t_last = -1.0
        self.disarm_until = -1.0

    def fast(self, t, m):
        u = np.array(super().fast(t, m), float)
        anom, _, _ = self.det.update(m.obs, self.u_prev)
        trig = aeb_conflict(m.obs) or (self.stab and bool(anom))
        if trig:
            self.t_last = t
        if trig and self.t_trig is None and t >= self.disarm_until:
            self.t_trig = t
            self.log.setdefault('trig', t)
        if self.t_trig is not None:
            if self.variant == 'hand' and self.cmd_obs_t >= self.t_trig:
                self.t_trig = None
                self.disarm_until = t + 1.0
            elif self.variant == 'latch' and (m.obs[I['v']] < 0.1 or t - self.t_last > 0.3):
                self.t_trig = None
            else:
                u[1] = -10.0
        return u


class Oracle(Driver):
    name = 'oracle'

    def tick(self, t, m):
        return self.net(m.obs)


class Foresight(Driver):
    def __init__(self, net, scn, cfg, full=False):
        super().__init__(net, scn, cfg)
        self.full = full
        self.name = 'foresight-full' if full else 'foresight'
        self.table = None
        self.det = Anomaly()
        self.anom_prev, self.anom_off_t = False, -math.inf
        self.event = None
        self.latch = None
        self.events = []
        self.istats = []
        self.log['events'] = self.events

    def cycle(self, t, m):
        super().cycle(t, m)
        tab = imagine(self.net, t, m.obs, self.cfg, self.istats)
        self.pending.append((t + self.cfg.LF, 'table', tab))
        self.pending.sort(key=lambda e: e[0])

    def on_output(self, t, kind, payload):
        if kind == 'table':
            self.table = payload
        else:
            super().on_output(t, kind, payload)

    def match(self, t, o, tab, kinds, j):
        sel = np.isin(tab.kind, kinds) & (tab.t_lo <= t) & (t <= tab.t_hi)
        if not sel.any():
            return None, math.inf
        idx = np.nonzero(sel)[0]
        d = np.max(np.abs(o - tab.c[idx, j]) / tab.w[idx], axis=1)
        k = int(d.argmin())
        return (int(idx[k]), float(d[k])) if d[k] <= 1.0 else (None, float(d[k]))

    def nominal(self, t, o, tab):
        j = int(round((t - tab.t_obs) / 0.01))
        if j < 0 or j >= len(tab.nom_t):
            return None
        if np.max(np.abs(o - tab.nom_c[j]) / tab.w_nom) > EXT:
            return None
        return affine(tab.nom_u[j], tab.nom_K[j], tab.nom_c[j], o)

    def fast(self, t, m):
        o = m.obs
        anom, er, ev = self.det.update(o, self.u_prev)
        anom = bool(anom)
        # an anomaly is an event when the detector turns on after 50 ms of quiet
        anom_edge = anom and not self.anom_prev and t - self.anom_off_t >= 0.05
        if self.anom_prev and not anom:
            self.anom_off_t = t
        self.anom_prev = anom
        ped_ev = False
        if o[I['ped']] > 0.5 and relevant(o):
            cm = self.cmd_meas
            if cm is None or cm.ped_id != m.ped_id or cm.obs[I['ped']] < 0.5:
                ped_ev = True            # an object the AI has not seen
            else:                        # one it has seen, now moving differently
                dv = math.hypot(o[I['pvx']] - cm.obs[I['pvx']], o[I['pvy']] - cm.obs[I['pvy']])
                thr = 1.0 + 2.0 * (track_sigma(cm.t - m.ped_tdet) + track_sigma(t - m.ped_tdet))
                ped_ev = dv > thr
        if self.event is None and (ped_ev or anom_edge):
            self.event = dict(kind=PED if ped_ev else ANOM, t_on=t, t_match=None, entry=None,
                              dist=None, fallback=0, latched=0, lost=None, err_d=[], err_a=[],
                              rematch=0)
            self.events.append(self.event)
            self.latch = None
        if self.event is not None and self.cmd_obs_t >= self.event['t_on']:
            self.event['t_release'] = t
            self.event = None
            self.latch = None
        tab = self.table
        expired = tab is None or t > tab.t_obs + self.cfg.T_VALID
        stall = t - self.last_out_t > self.cfg.P + 0.05
        if self.event is not None:
            return self.on_event(t, o, tab, expired)
        if stall:
            if expired:
                return controlled_stop(o)
            un = self.nominal(t, o, tab)
            return un if un is not None else controlled_stop(o)
        if self.full and tab is not None:
            un = self.nominal(t, o, tab)
            if un is not None:
                return un
        return self.cmd

    def on_event(self, t, o, tab, expired):
        ev = self.event
        if tab is None or expired:
            ev['fallback'] += 1
            return np.array([self.cmd[0], -10.0])
        kinds = (PED, OBJ, KNOWN) if ev['kind'] == PED else (ANOM,)
        if self.latch is not None:
            e, t0 = self.latch
            j = int(np.searchsorted(TAU, t - t0 + 1e-9, 'right') - 1)
            if np.max(np.abs(o - tab.c[e, j]) / tab.w[e]) <= EXT:
                return self._apply(ev, tab, e, j, o)
            e2, _ = self.match(t, o, tab, kinds, j)
            if e2 is not None:
                ev['rematch'] += 1
                self.latch = (e2, t0)
                return self._apply(ev, tab, e2, j, o)
            self.latch = None
            ev['lost'] = t
        if ev['lost'] is None:
            e, d = self.match(t, o, tab, kinds, 0)
            if ev['dist'] is None:
                ev['dist'] = d
            if e is not None:
                self.latch = (e, t)
                ev['t_match'], ev['entry'], ev['dist'] = t, e, d
                ev['entry_kind'] = int(tab.kind[e])
                return self._apply(ev, tab, e, 0, o)
        ev['fallback'] += 1
        return np.array([self.cmd[0], -10.0])

    def _apply(self, ev, tab, e, j, o):
        u = affine(tab.u[e, j], tab.K[e, j], tab.c[e, j], o)
        ev['latched'] += 1
        if ev['latched'] <= 150:
            ua = self.net(o)
            ev['err_d'].append(abs(u[0] - ua[0]))
            ev['err_a'].append(abs(u[1] - ua[1]))
        return u


def make(kind, net, scn, cfg):
    if kind == 'normal':
        return Normal(net, scn, cfg)
    if kind == 'brake-latch':
        return BrakeRule(net, scn, cfg, 'latch')
    if kind == 'brake-hand':
        return BrakeRule(net, scn, cfg, 'hand')
    if kind == 'brake-latch-nostab':
        return BrakeRule(net, scn, cfg, 'latch', stab=False)
    if kind == 'foresight':
        return Foresight(net, scn, cfg, full=False)
    if kind == 'foresight-full':
        return Foresight(net, scn, cfg, full=True)
    if kind == 'oracle':
        return Oracle(net, scn, cfg)
    raise ValueError(kind)
