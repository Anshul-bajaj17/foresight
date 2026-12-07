"""Foresight on fast signals (the brief's addendum 2).

Every 100 ms the AI (perception, the network) builds a table:
  - its prediction of its own drive for 1.2 s ("track"), with its own command timing: the speed,
    yaw rate, lateral acceleration and heading the fast signals should show; and a second track
    for the case that the AI stops answering: the controlled stop the loop would then make;
  - along each track, the range it expects in each of the 60 zones (parked cars, building
    fronts, the oncoming car, objects it already sees), turned into a threshold: a return closer
    than the threshold is a trigger;
  - imagined situations (a child stepping out of each gap of the parked row at several depths,
    speeds and moments; an object appearing in the lane; a low-friction patch or a gust), each
    simulated until it would cause a trigger in the fast signals. What the trigger looks like
    (zone, range, the return's own radial speed; or the yaw-rate and lateral-acceleration
    residual) is its cell. The network is run on the imagined situation and followed for
    120 ms: that is the prepared answer. A range answer also carries where the imagined object's
    return should be while the answer runs, so the loop can see when reality does not follow.
  - answers that share a cell are reduced to one; if they disagree, the safer one is kept (the
    one that brakes harder at once, then the one that steers less).
The 1 kHz loop reads only fast signals (fs/fast.py). It never runs the network.
"""
import math

import numpy as np

from .core import (FRONT, G, HALF_W, I, NO_PARK, NOBS, NOM, PED_R, REAR, ROAD_LEFT, ego_to_obs,
                   obs_to_ego, step, deriv)
from .fast import (K_US, RMAX, Z_CEN, Z_EDGES, ZN, YawCheck, cast_boxes, cast_circles, sensor_pose)

TAU = np.array([0.0, 0.04, 0.08, 0.12])
RANGE, IMU = 1, 2
THR_R, THR_AY, THR_N = 0.05, 0.8, 4          # IMU residual trigger: rad/s, m/s^2, ticks
THR_REL = 0.1                                # ... plus this share of the predicted value
DEV_N = 3                                    # ticks a range deviation must last
SIG_Y, SIG_PSI = 0.02, 0.003                 # the AI's own pose uncertainty (1 sigma)
PERT = [(dy, dp) for dy in (-3 * SIG_Y, 0.0, 3 * SIG_Y) for dp in (-3 * SIG_PSI, 0.0, 3 * SIG_PSI)]
ZONE_NB = 0                                  # also take the min over this many neighbour zones
DEV_RMAX = 35.5                              # returns farther than this never trigger
DV_OK, DPSI_OK = 1.0, 0.04                   # conditions on the vehicle's own state
HOLD_AFTER = 0.2                             # s an answer's last command is held after its profile
FOLLOW_TOL, FOLLOW_N = 0.5, 3                # a range answer's object must stay within this (m, +5%)
I_V, I_R = I['v'], I['r']
OBJ_R = 0.3
BRAKE = -1                                   # a cell whose prepared answer is plain braking
HOLD = -2                                    # ... or keeping the AI's command (an IMU cell)
EVAL_T_IMU = 0.6                             # s of the imagination that picks an IMU cell's answer
ROBUST = True                                # choose the safer answer of a cell by imagination
STOP_TWINS = (0.4, 1.0)                      # ... also against children who stop after this (m)
EVAL_T, EVAL_DT = 1.2, 0.01                  # length and step of that imagination
CLEAR_CAP = 1.0                              # clearances beyond this count as equally safe


def slot_edges(LF):
    return np.array([LF, LF + 0.25, LF + 0.6, 1.15])


class FastTable:
    pass


class Track:
    pass


def imu_thr(rh, ah):
    return THR_R + THR_REL * abs(rh), THR_AY + THR_REL * abs(ah)


def _thresholds(rlo):
    """A return closer than this is a trigger. rlo: the smallest expected range of each zone
    over the AI's pose uncertainty (3 sigma in lateral position and heading); then the smallest
    over the 10 ms steps before and after (timing), less a margin. Where nothing is expected
    nearby, RMAX - 1; returns farther than DEV_RMAX never trigger."""
    lo = rlo.copy()
    for _ in range(ZONE_NB):
        l2 = lo.copy()
        l2[:, 1:] = np.minimum(l2[:, 1:], lo[:, :-1])
        l2[:, :-1] = np.minimum(l2[:, :-1], lo[:, 1:])
        lo = l2
    lt = lo.copy()
    lt[1:] = np.minimum(lt[1:], lo[:-1])
    lt[:-1] = np.minimum(lt[:-1], lo[1:])
    thr = np.where(lt >= RMAX - 1e-6, RMAX - 1.0, lt - (0.3 + 0.04 * lt))
    return np.minimum(thr, DEV_RMAX)


def side_slip(o0, ay_meas, mu, kappa):
    """The AI's side-slip estimate: the observed value corrected so that the nominal model's
    lateral acceleration matches the IMU's (one Newton step, at most 0.15 m/s)."""
    x = obs_to_ego(o0)[None].repeat(2, 0)
    x[1, 4] += 0.01
    _, ay = deriv(x, np.zeros((2, 2)), mu, mu, kappa, 0.0, 0.0, NOM)
    g = (ay[1] - ay[0]) / 0.01
    if abs(g) < 1e-3:
        return float(o0[I['vy']])
    return float(o0[I['vy']] + np.clip((ay_meas - ay[0]) / g, -0.15, 0.15))


def nominal(net, o0, sched, P, L, mu, kappa, n=120, sub=5):
    """The AI's prediction of its own drive: every P it observes the (predicted) state and its
    command takes effect L later and is held; sched holds the commands already decided
    (time relative to the observation, command). Steps of 10 ms, integrated in 2 ms steps."""
    x = obs_to_ego(o0)
    cmds = sorted(sched, key=lambda c: c[0])
    nxt = P
    nx, no, nu = [], [], []
    for i in range(n):
        tau = i * 0.01
        o = _at(o0, x, tau)
        if tau >= nxt - 1e-9:
            cmds.append((nxt + L, net(o)))
            nxt += P
        u = cmds[0][1]
        for (tc, uc) in cmds:
            if tc <= tau + 1e-9:
                u = uc
        nx.append(x.copy())
        no.append(o)
        nu.append(np.asarray(u, float))
        for _ in range(sub):
            x, _ = step(x, u, 0.01 / sub, mu, mu, kappa)
    return np.array(nx), np.array(no), np.array(nu)


def cstop_law(v, r, kappa):
    """The controlled stop, from fast signals only: -4 m/s^2, steering that holds the road's
    curvature with a little yaw damping. Used by the loop and, identically, by the imagination."""
    v = max(v, 0.0)
    d = (NOM.L + K_US * v * v) * kappa - 0.1 * (r - v * kappa)
    return np.array([float(np.clip(d, -0.5, 0.5)), -4.0])


def stop_track(o0, nx, nu, js, mu, kappa, sub=5):
    """The drive if the AI stops answering: its own commands until step js, then the
    controlled stop."""
    X, U = list(nx[:js]), list(nu[:js])
    x = nx[js].copy()
    for i in range(js, len(nx)):
        u = cstop_law(x[3], x[5], kappa)
        X.append(x.copy())
        U.append(u)
        for _ in range(sub):
            x, _ = step(x, u, 0.01 / sub, mu, mu, kappa)
    X, U = np.array(X), np.array(U)
    no = np.array([_at(o0, X[i], i * 0.01) for i in range(len(X))])
    return X, no, U


def _track(o0, nx, no, nu, s_abs, boxes, mu, kappa):
    """A predicted drive and what the fast signals should show along it."""
    tr = Track()
    tr.nx, tr.no, tr.nu = nx, no, nu
    _, nay = deriv(nx, nu, mu, mu, kappa, 0.0, 0.0, NOM)
    tr.v, tr.r, tr.ay = nx[:, 3], nx[:, 5], nay
    tr.psi = (nx[:, 2] - nx[0, 2]) + kappa * (nx[:, 0] - nx[0, 0])
    n = len(nx)
    sx, sy, ps = sensor_pose(s_abs + nx[:, 0], nx[:, 1], nx[:, 2])
    tr.sx, tr.sy, tr.ps = sx, sy, ps
    NP = len(PERT)
    dyp = np.array([q[0] for q in PERT])
    dpp = np.array([q[1] for q in PERT])
    SX = np.repeat(sx, NP)
    SY = (sy[:, None] + dyp[None, :] * np.cos(ps)[:, None]).ravel()
    PS = (ps[:, None] + dpp[None, :]).ravel()
    bx = boxes
    if len(bx):
        bx = bx[(bx[:, 0] < sx.max() + RMAX + 5) & (bx[:, 1] > sx.min() - 1)]
    r9 = cast_boxes(SX, SY, PS, bx)[0] if len(bx) else np.full((n * NP, ZN), RMAX)
    r9 = r9.reshape(n, NP, ZN)
    if o0[I['odx']] < 99:
        f0 = s_abs + FRONT + o0[I['odx']]
        fr = f0 - o0[I['ov']] * 0.01 * np.arange(n)
        ro = np.stack([cast_boxes(SX[j * NP:(j + 1) * NP], SY[j * NP:(j + 1) * NP], PS[j * NP:(j + 1) * NP],
                                  np.array([[fr[j], fr[j] + 4.5, 2.6, 4.4]]))[0] for j in range(n)])
        r9 = np.minimum(r9, ro)
    if o0[I['ped']] > 0.5:
        tt = np.repeat(0.01 * np.arange(n), NP)
        cx = (s_abs + FRONT + o0[I['pdx']] + o0[I['pvx']] * tt)[:, None]
        cy = (o0[I['py']] + o0[I['pvy']] * tt)[:, None]
        rk, _ = cast_circles(SX, SY, PS, cx, cy, np.full_like(cx, PED_R))
        r9 = np.minimum(r9, np.minimum(rk, RMAX).reshape(n, NP, ZN))
    tr.rhat = r9[:, NP // 2]                     # the unperturbed pose
    tr.thr = _thresholds(r9.min(1))
    return tr


def imagine2(net, t_obs, o0, s_abs, boxes, cfg, stats=None, ay_meas=None, sched=None, answers=True):
    kappa, mu = float(o0[I['kappa']]), float(o0[I['mu']])
    if ay_meas is not None:
        o0 = o0.copy()
        o0[I['vy']] = side_slip(o0, ay_meas, mu, kappa)
    T = FastTable()
    T.t_obs, T.kappa, T.mu = t_obs, kappa, mu
    T.knows = bool(o0[I['ped']] > 0.5)
    LF = cfg.LF
    edges = slot_edges(LF)
    nslot = 3 if cfg.stall_slots else 1
    # 1) the tracks: the AI's own drive (with its command timing); the controlled stop
    if sched is None:
        sched = [(0.0, net(o0))]
    nx, no, nu = nominal(net, o0, sched, cfg.P, cfg.L, mu, kappa)
    T.tracks = [_track(o0, nx, no, nu, s_abs, boxes, mu, kappa)]
    T.js = min(int(round((cfg.L + cfg.P + 0.05) / 0.01)), 119)
    if nslot > 1:
        sxs, sos, sus = stop_track(o0, nx, nu, T.js, mu, kappa)
        T.tracks.append(_track(o0, sxs, sos, sus, s_abs, boxes, mu, kappa))
    # 2) imagined situations -> triggers -> answers; slot 0 on the AI's track, the stall slots
    #    (1, 2) on the stop track
    ent = dict(kind=[], slot=[], key=[], j=[], obs=[], x=[], info=[], v0=[], psi0=[])
    ypark = float(o0[I['ypark']])
    parts = [(T.tracks[0], 0, 1)] + ([(T.tracks[1], 1, nslot)] if nslot > 1 else [])
    for tr, k0, k1 in (parts if answers else []):     # foresight-brake: the same triggers, no answers
        if len(boxes) and ypark > NO_PARK + 0.1:
            _ped_hyps(tr, ent, boxes, ypark, k0, k1, edges)
            _obj_hyps(tr, ent, k0, k1, edges)
        elif ypark <= NO_PARK + 0.1 and kappa == 0.0:
            _obj_hyps(tr, ent, k0, k1, edges)
        _imu_hyps(tr, ent, o0, k0, k1, edges, mu, kappa)
    _answers(net, T, ent, mu, kappa)
    _cells(T, o0, mu, kappa, getattr(cfg, 'hold_range', 0.0) > 0.5)
    if stats is not None:
        stats.append(dict(hyp=len(ent['kind']), cells=len(T.cells), conflicts=T.n_conflict,
                          brake_cells=T.n_brake, evals=len(ent['kind']) * len(TAU) + 12))
    return T


def _at(o0, x, tau):
    o = np.broadcast_to(o0, x.shape[:-1] + (NOBS,)).copy()
    ego_to_obs(x, o)
    if o0[I['ped']] > 0.5:
        o[..., I['pdx']] = o0[I['pdx']] + o0[I['pvx']] * tau - x[..., 0]
        o[..., I['py']] = o0[I['py']] + o0[I['pvy']] * tau
    if o0[I['odx']] < 99:
        o[..., I['odx']] = o0[I['odx']] - o0[I['ov']] * tau - x[..., 0]
    return o


def _slot_of(j, edges, k0, k1):
    t = j * 0.01
    for k in range(k0, k1):
        if edges[k] <= t < edges[k + 1]:
            return k
    return -1


def _first_trigger(tr, rng_child, w_child, jlo, jhi):
    """rng_child: (H, J, ZN) range of the imagined object in each zone (inf where it is not);
    returns per hypothesis the first step j (or -1), the zone, the range and its own radial speed."""
    thr = tr.thr[jlo:jhi][None]
    vis = rng_child < tr.rhat[jlo:jhi][None]
    trig = vis & (rng_child < thr)
    anyz = trig.any(-1)
    first = np.where(anyz.any(1), anyz.argmax(1), -1)
    H = rng_child.shape[0]
    zone = np.full(H, -1)
    rr = np.full(H, np.nan)
    ww = np.full(H, np.nan)
    ok = first >= 0
    if ok.any():
        h = np.nonzero(ok)[0]
        rj = np.where(trig[h, first[h]], rng_child[h, first[h]], np.inf)
        zone[h] = rj.argmin(-1)
        rr[h] = rj.min(-1)
        ww[h] = w_child[h, first[h], zone[h]]
        first[h] += jlo
    return first, zone, rr, ww


def _ped_hyps(tr, ent, boxes, ypark, k0, k1, edges):
    """A child stepping out of each gap of the parked row."""
    sx, sy, ps, nx, no = tr.sx, tr.sy, tr.ps, tr.nx, tr.no
    jlo, jhi = int(round(edges[k0] / 0.01)), min(int(round(edges[k1] / 0.01)), 119)
    b = boxes[np.abs(boxes[:, 3] - ypark) < 1e-6]
    b = b[np.argsort(b[:, 0])]
    gaps = [(b[k, 1], b[k + 1, 0]) for k in range(len(b) - 1) if b[k + 1, 0] - b[k, 1] > 0.3]
    lo_x, hi_x = sx[jlo] + 1.0, sx[jlo] + 36.0 + nx[jlo, 3] * (edges[k1] - edges[k0])
    gaps = [g for g in gaps if lo_x <= 0.5 * (g[0] + g[1]) <= hi_x]
    if not gaps:
        return
    t_starts = np.arange(edges[k0] - 0.7, edges[k1] + 1e-9, 0.1)
    G_ = []
    for (g0, g1) in gaps:
        xc = 0.5 * (g0 + g1)
        for depth in (0.3, 0.8):
            for vc in (1.0, 2.0, 3.0):
                for ts in t_starts:
                    G_.append((xc, ypark - depth - PED_R, vc, ts))
    G_ = np.array(G_)
    H = len(G_)
    J = jhi - jlo
    tt = 0.01 * np.arange(jlo, jhi)
    cy = G_[:, 1:2] + G_[:, 2:3] * np.maximum(tt[None, :] - G_[:, 3:4], 0.0)      # (H, J)
    cx = np.broadcast_to(G_[:, 0:1], (H, J))
    rngs = np.full((H, J, ZN), np.inf)
    w = np.zeros((H, J, ZN))
    for j in range(J):
        jj = jlo + j
        rc, _ = cast_circles(np.full(H, sx[jj]), np.full(H, sy[jj]), np.full(H, ps[jj]),
                             cx[:, j:j + 1], cy[:, j:j + 1], np.full((H, 1), PED_R))
        rngs[:, j] = rc
        moving = (tt[j] >= G_[:, 3])
        w[:, j] = np.where(moving[:, None], G_[:, 2:3] * np.sin(ps[jj] + Z_CEN)[None, :], 0.0)
    first, zone, rr, ww = _first_trigger(tr, rngs, w, jlo, jhi)
    for h in np.nonzero(first >= 0)[0]:
        j = int(first[h])
        k = _slot_of(j, edges, k0, k1)
        if k < 0:
            continue
        xc, y0, vc, ts = G_[h]
        o = no[j].copy()
        o[I['ped']] = 1.0
        o[I['pdx']] = xc - sx[j]
        o[I['py']] = y0 + vc * max(j * 0.01 - ts, 0.0)
        o[I['pvx']] = 0.0
        o[I['pvy']] = vc if j * 0.01 >= ts else 0.0
        _add(tr, ent, RANGE, k, (int(zone[h]), int(rr[h]), int(np.clip(round(ww[h]), -3, 3))), j, o, nx[j],
             ('ped', float(xc), float(vc), float(ts)))


def _obj_hyps(tr, ent, k0, k1, edges):
    """An object appearing in the lane ahead."""
    sx, sy, ps, nx, no = tr.sx, tr.sy, tr.ps, tr.nx, tr.no
    for k in range(k0, k1):
        j = int(round(0.5 * (edges[k] + edges[k + 1]) / 0.01))
        j = min(j, 118)
        P = [(dx, y) for dx in np.arange(5.0, 35.01, 1.0) for y in (-1.2, -0.6, 0.0, 0.6, 1.2)]
        P = np.array(P)
        H = len(P)
        cx = (sx[j] + P[:, 0])[:, None]
        cy = P[:, 1:2]
        rc, _ = cast_circles(np.full(H, sx[j]), np.full(H, sy[j]), np.full(H, ps[j]), cx, cy,
                             np.full((H, 1), OBJ_R))
        rngs = rc[:, None, :]
        first, zone, rr, ww = _first_trigger(tr, rngs, np.zeros_like(rngs), j, j + 1)
        for h in np.nonzero(first >= 0)[0]:
            o = no[j].copy()
            o[I['ped']] = 1.0
            o[I['pdx']] = P[h, 0]
            o[I['py']] = P[h, 1]
            o[I['pvx']] = o[I['pvy']] = 0.0
            _add(tr, ent, RANGE, k, (int(zone[h]), int(rr[h]), 0), j, o, nx[j], ('obj', float(P[h, 0]), float(P[h, 1])))


def _imu_hyps(tr, ent, o0, k0, k1, edges, mu, kappa):
    """A low-friction patch or a gust, simulated until the IMU residual would trigger."""
    onsets = [edges[0] + 0.02, edges[0] + 0.15] if k0 == 0 else [0.5, 0.85]
    situ = [('slip', m_, ln) for m_ in (0.12, 0.25, 0.4) for ln in (6.0, 20.0)] + \
           [('gust', f) for f in (-2500.0, -1200.0, 1200.0, 2500.0)]
    rows = [(t_, s_) for t_ in onsets for s_ in situ]
    N = len(rows)
    t_on = np.array([r[0] for r in rows])
    j0 = np.minimum(np.round(t_on / 0.01).astype(int), 119)
    X = tr.nx[j0].copy()
    pst = X[:, 0] + NOM.lf
    mup = np.array([r[1][1] if r[1][0] == 'slip' else mu for r in rows])
    pln = np.array([r[1][2] if r[1][0] == 'slip' else 0.0 for r in rows])
    Fg = np.array([r[1][1] if r[1][0] == 'gust' else 0.0 for r in rows])
    dt = 0.002
    cnt = np.zeros(N, int)
    det = np.full(N, -1.0)
    dx_ = X.copy()
    der = np.zeros(N)
    deay = np.zeros(N)
    for k in range(150):
        tt = t_on + k * dt
        jj = np.minimum((tt / 0.01).astype(int), 119)
        u = tr.nu[jj]                    # until it is detected, the vehicle drives on the track's commands
        muf = np.where((X[:, 0] + NOM.lf >= pst) & (X[:, 0] + NOM.lf <= pst + pln), mup, mu)
        mur = np.where((X[:, 0] - NOM.lr >= pst) & (X[:, 0] - NOM.lr <= pst + pln), mup, mu)
        _, ay = deriv(X, u, muf, mur, kappa, Fg, 0.3 * Fg, NOM)
        er = X[:, 5] - tr.r[jj]
        ea = ay - tr.ay[jj]
        tr_r = THR_R + THR_REL * np.abs(tr.r[jj])
        tr_a = THR_AY + THR_REL * np.abs(tr.ay[jj])
        fire = (np.abs(er) > tr_r) | (np.abs(ea) > tr_a)
        cnt = np.where(fire, cnt + 1, 0)
        new = (cnt >= THR_N // 2) & (det < 0)
        det[new] = tt[new]
        dx_[new] = X[new]
        der[new], deay[new] = er[new], ea[new]
        if (det >= 0).all():
            break
        X, _ = step(X, u, dt, muf, mur, kappa, Fg, 0.3 * Fg)
    for n in np.nonzero(det >= 0)[0]:
        j = int(min(round(det[n] / 0.01), 119))
        k = _slot_of(j, edges, k0, k1)
        if k < 0:
            continue
        o = _at(o0, dx_[n:n + 1], det[n])[0]
        key = ('imu', int(round(der[n] / 0.04)), int(round(deay[n] / 0.5)))
        _add(tr, ent, IMU, k, key, j, o, dx_[n], rows[n][1], dist=(mup[n], pln[n], Fg[n], pst[n]))


def _add(tr, ent, kind, slot, key, j, o, x, info, dist=None):
    ent['kind'].append(kind)
    ent['slot'].append(slot)
    ent['key'].append((slot,) + tuple(key))
    ent['j'].append(j)
    ent['obs'].append(o)
    ent['x'].append(x)
    ent['info'].append((info, dist))
    ent['v0'].append(float(tr.v[j]))
    ent['psi0'].append(float(tr.psi[j]))
    ent.setdefault('hold', []).append(np.asarray(tr.nu[j], float))


def _answers(net, T, ent, mu, kappa):
    """The network on each imagined situation, followed for 120 ms. For a range answer, also
    where the imagined object's return should be while the answer runs (zone, range)."""
    n = len(ent['kind'])
    T.n = n
    T.kind = np.array(ent['kind'], int)
    T.slot = np.array(ent['slot'], int)
    T.key = ent['key']
    T.j = np.array(ent['j'], int)
    T.info = ent['info']
    T.v0 = np.array(ent['v0'])
    T.psi0 = np.array(ent['psi0'])
    T.x0 = np.array(ent['x']).reshape(n, 8) if n else np.zeros((0, 8))
    T.hold_u = np.array(ent.get('hold', [])).reshape(n, 2) if n else np.zeros((0, 2))
    T.obs0 = np.array(ent['obs']).reshape(n, NOBS) if n else np.zeros((0, NOBS))
    if n == 0:
        T.u = np.zeros((0, len(TAU), 2))
        T.vref = T.rref = np.zeros((0, len(TAU)))
        T.Kf = np.zeros((0, len(TAU), 2, 2))
        T.pz = T.pr = np.zeros((0, len(TAU)))
        return
    O = np.array(ent['obs'])
    X = np.array(ent['x']).copy()
    X[:, 0] = 0.0
    base = O.copy()
    ped = O[:, I['ped']] > 0.5
    pdx0, py0 = O[:, I['pdx']].copy(), O[:, I['py']].copy()
    pvx, pvy = O[:, I['pvx']], O[:, I['pvy']]
    rad = np.array([OBJ_R if (inf[0] and inf[0][0] == 'obj') else PED_R for inf in ent['info']])
    dist = [d for (_, d) in ent['info']]
    mup = np.array([d[0] if d else mu for d in dist])
    pln = np.array([d[1] if d else 0.0 for d in dist])
    Fg = np.array([d[2] if d else 0.0 for d in dist])
    pst = np.array([d[3] - x[0] if d else 0.0 for d, x in zip(dist, ent['x'])])

    def obs(X, tau):
        o = base.copy()
        ego_to_obs(X, o)
        o[:, I['pdx']] = np.where(ped, pdx0 + pvx * tau - X[:, 0], o[:, I['pdx']])
        o[:, I['py']] = np.where(ped, py0 + pvy * tau, o[:, I['py']])
        return o

    us, vr, rr, Ks, pz, pr = [], [], [], [], [], []
    tau, oj, uj, Kj = 0.0, None, None, None
    for tj in TAU:
        while tau < tj - 1e-9:
            o = obs(X, tau)
            u = uj + np.einsum('eij,ej->ei', Kj, o - oj)
            muf = np.where((X[:, 0] + NOM.lf >= pst) & (X[:, 0] + NOM.lf <= pst + pln), mup, mu)
            mur = np.where((X[:, 0] - NOM.lr >= pst) & (X[:, 0] - NOM.lr <= pst + pln), mup, mu)
            X, _ = step(X, u, 0.004, muf, mur, kappa, Fg, 0.3 * Fg)
            tau += 0.004
        oj = obs(X, tj)
        uj, Kj = net.jac(oj)
        us.append(uj)
        vr.append(X[:, 3].copy())
        rr.append(X[:, 5].copy())
        Ks.append(Kj[:, :, [I_V, I_R]])
        dxo = pdx0 + pvx * tj - X[:, 0]
        dyo = py0 + pvy * tj - (X[:, 1] + FRONT * np.sin(X[:, 2]))
        pz.append((np.arctan2(dyo, dxo) - X[:, 2] - Z_EDGES[0]) / (Z_EDGES[1] - Z_EDGES[0]))
        pr.append(np.hypot(dxo, dyo) - rad)
    T.u = np.stack(us, 1)
    T.vref = np.stack(vr, 1)
    T.rref = np.stack(rr, 1)
    T.Kf = np.stack(Ks, 1)
    T.pz = np.stack(pz, 1)
    T.pr = np.stack(pr, 1)


def _cells(T, o0=None, mu=None, kappa=0.0, hold_range=False):
    """One answer per cell; if the answers of a cell disagree, the safer one. For a range cell
    the safer one is found by imagination (_robust); plain braking is one of the candidates."""
    T.cells = {}
    T.n_conflict = 0
    T.n_brake = 0
    groups = {}
    for e, key in enumerate(T.key):
        groups.setdefault(key, []).append(e)
    T.conflict = np.zeros(T.n, bool)
    rng_groups, imu_groups = {}, {}
    for key, es in groups.items():
        if len(es) > 1:
            u0 = T.u[es, 0]
            dis = (np.ptp(u0[:, 0]) > 0.05) or (np.ptp(u0[:, 1]) > 2.0)
            if dis:
                T.n_conflict += 1
                T.conflict[es] = True
        if ROBUST and o0 is not None and T.kind[es[0]] == RANGE:
            rng_groups[key] = es
        elif ROBUST and o0 is not None:
            imu_groups[key] = es
        else:
            T.cells[key] = safer(T, es)
    if rng_groups:
        T.cells.update(_robust(T, rng_groups, o0, mu, kappa, hold_range))
    if imu_groups:
        T.cells.update(_robust_imu(T, imu_groups, mu, kappa))
    T.n_brake = sum(1 for v in T.cells.values() if v in (BRAKE, HOLD))


def _robust_imu(T, groups, mu, kappa):
    """The safer answer of each IMU cell, by imagination. Candidates: the answers of the cell's
    imagined patches and gusts, keeping the AI's command, and braking. Each is run against every
    situation of the cell for EVAL_T_IMU s (the answer's own 120 ms, then its last command held).
    Score: minus the largest lateral deviation from where the vehicle was at the trigger, and
    minus 10 for a spin or leaving the road. The best worst case is kept; keeping the AI's
    command wins ties."""
    A, H, G = [], [], []
    keys = list(groups)
    for gi, key in enumerate(keys):
        es = groups[key]
        for a in list(es) + [HOLD, BRAKE]:
            for h in es:
                A.append(a)
                H.append(h)
                G.append(gi)
    n = len(A)
    A, he, G = np.array(A), np.array(H), np.array(G)
    X = T.x0[he].copy()
    X[:, 0] = 0.0
    ey0 = X[:, 1].copy()
    dist = [T.info[e][1] for e in he]
    mup = np.array([d[0] for d in dist])
    pln = np.array([d[1] for d in dist])
    Fg = np.array([d[2] for d in dist])
    pst = np.array([d[3] - T.x0[e][0] for d, e in zip(dist, he)])
    spec = A < 0
    ae = np.where(spec, 0, A)
    U, KF, VR, RR = T.u[ae], T.Kf[ae], T.vref[ae], T.rref[ae]
    hold = T.hold_u[he]
    worst_dev = np.zeros(n)
    bad = np.zeros(n, bool)
    steps = int(round(EVAL_T_IMU / EVAL_DT))
    last = None
    for k in range(steps):
        tau = k * EVAL_DT
        if tau <= TAU[-1]:
            jj = min(int(np.searchsorted(TAU, tau + 1e-9, 'right') - 1), len(TAU) - 1)
            ua = U[:, jj] + np.einsum('nij,nj->ni', KF[:, jj],
                                       np.stack([X[:, 3] - VR[:, jj], X[:, 5] - RR[:, jj]], 1))
            ua = np.stack([np.clip(ua[:, 0], -0.5, 0.5), np.clip(ua[:, 1], -10.0, 2.0)], 1)
            last = ua
        else:
            ua = last
        u = np.where((A == HOLD)[:, None], hold, ua)
        u = np.where((A == BRAKE)[:, None], np.stack([hold[:, 0], np.full(n, -4.0)], 1), u)
        muf = np.where((X[:, 0] + NOM.lf >= pst) & (X[:, 0] + NOM.lf <= pst + pln), mup, mu)
        mur = np.where((X[:, 0] - NOM.lr >= pst) & (X[:, 0] - NOM.lr <= pst + pln), mup, mu)
        X, _ = step(X, u, EVAL_DT, muf, mur, kappa, Fg, 0.3 * Fg)
        beta = np.arctan2(X[:, 4], np.maximum(X[:, 3], 1.0))
        bad |= (np.abs(beta) > 0.35) | (np.abs(X[:, 2]) > 0.6) | (X[:, 1] > ROAD_LEFT - HALF_W) | (X[:, 1] < NO_PARK + HALF_W)
        worst_dev = np.maximum(worst_dev, np.abs(X[:, 1] - ey0))
    score = np.where(bad, -10.0, -worst_dev)
    worst = {}
    for i in range(n):
        key = (G[i], A[i])
        worst[key] = min(worst.get(key, math.inf), score[i])
    out = {}
    for gi, key in enumerate(keys):
        cands = [(worst[(gi, a)], a) for a in list(groups[key]) + [HOLD, BRAKE]]
        top = max(w for w, _ in cands)
        good = [a for w, a in cands if w >= top - 0.02]
        if HOLD in good:
            out[key] = HOLD
        else:
            out[key] = min(good, key=lambda e: (0 if e == BRAKE else abs(T.u[e, 0, 0] - T.hold_u[e][0]), e))
    return out


def _robust(T, groups, o0, mu, kappa, hold_range=False):
    """The safer answer of each range cell, by imagination. Candidates: the answers of the
    cell's imagined situations and plain braking (steering held). Each candidate is run against
    every situation of the cell, and against children who stop after a little more travel, for
    EVAL_T s: the answer's own 120 ms, its last command held for 200 ms, then full braking with
    the steering held (by then the AI has seen the situation). Score: the smallest clearance to
    the imagined object (capped), or minus the speed at contact; leaving the space between the
    parked row and the oncoming car (or the road edge) counts as contact. The candidate with the
    best worst case is kept; braking wins ties.
    hold_range=True (not used in the final run): keeping the AI's command is a further candidate
    and wins ties. Tried on 600 development scenarios: 14 false matches against 12 helped, and
    two more failures in the kill class, against 5 and 9 with braking winning ties."""
    yr = float(o0[I['ypark']]) if o0[I['ypark']] > NO_PARK + 0.1 else NO_PARK
    yl = 2.6 if o0[I['odx']] < 99 else ROAD_LEFT
    # hypotheses: (entry, extra travel before stopping or inf)
    A, H, G = [], [], []                          # candidate (entry or BRAKE), hypothesis, group
    keys = list(groups)
    for gi, key in enumerate(keys):
        es = groups[key]
        hyps = []
        for e in es:
            hyps.append((e, math.inf))
            if T.info[e][0][0] == 'ped':
                hyps += [(e, d) for d in STOP_TWINS]
        for a in list(es) + ([BRAKE, HOLD] if hold_range else [BRAKE]):
            for h in hyps:
                A.append(a)
                H.append(h)
                G.append(gi)
    n = len(A)
    A = np.array(A)
    he = np.array([h[0] for h in H])
    hstop = np.array([h[1] for h in H])
    G = np.array(G)
    X = np.array([T.x0[e] for e in he]).copy()
    X[:, 0] = 0.0
    O = T.obs0[he]
    pdx, py0, pvx, pvy = O[:, I['pdx']], O[:, I['py']], O[:, I['pvx']], O[:, I['pvy']]
    rad = np.array([OBJ_R if T.info[e][0][0] == 'obj' else PED_R for e in he])
    # a child not yet moving at its trigger starts at its imagined start time
    t0m = np.array([max(T.info[e][0][3] - T.j[e] * 0.01, 0.0) if (T.info[e][0][0] == 'ped' and pvy_ == 0.0) else 0.0
                    for e, pvy_ in zip(he, pvy)])
    vc = np.array([T.info[e][0][2] if T.info[e][0][0] == 'ped' else 0.0 for e in he])
    xo0 = FRONT * np.cos(X[:, 2]) + pdx
    isb = A == BRAKE
    ish = A == HOLD
    ae = np.where(A < 0, 0, A)
    U, KF, VR, RR = T.u[ae], T.Kf[ae], T.vref[ae], T.rref[ae]
    d_hold = X[:, 6].copy()
    hold = T.hold_u[he]
    best = np.full(n, CLEAR_CAP)
    hit = np.zeros(n, bool)
    steps = int(round(EVAL_T / EVAL_DT))
    for k in range(steps):
        tau = k * EVAL_DT
        # the object
        mv = np.maximum(tau - t0m, 0.0)
        dy = np.where(pvy != 0.0, pvy * tau, vc * mv)
        dy = np.minimum(dy, hstop)
        xo, yo = xo0 + pvx * tau, py0 + dy
        # clearance from the vehicle's box
        c, si = np.cos(X[:, 2]), np.sin(X[:, 2])
        ddx, ddy = xo - X[:, 0], yo - X[:, 1]
        bx, by = ddx * c + ddy * si, -ddx * si + ddy * c
        gx = np.maximum(np.maximum(-REAR - bx, bx - FRONT), 0.0)
        gy = np.maximum(np.maximum(-HALF_W - by, by - HALF_W), 0.0)
        dist = np.hypot(gx, gy) - rad
        ymax = X[:, 1] + FRONT * np.abs(si) + HALF_W * c
        ymin = X[:, 1] - FRONT * np.abs(si) - HALF_W * c
        out = (ymax > yl) | (ymin < yr)
        newhit = ~hit & ((dist <= 0.0) | out)
        best = np.where(newhit, -X[:, 3] - 1.0, best)
        hit |= newhit
        best = np.where(hit, best, np.minimum(best, dist))
        # the command
        if tau <= TAU[-1] + HOLD_AFTER:
            jj = min(int(np.searchsorted(TAU, tau + 1e-9, 'right') - 1), len(TAU) - 1)
            ua = U[:, jj] + np.einsum('nij,nj->ni', KF[:, jj],
                                       np.stack([X[:, 3] - VR[:, jj], X[:, 5] - RR[:, jj]], 1))
            ua = np.stack([np.clip(ua[:, 0], -0.5, 0.5), np.clip(ua[:, 1], -10.0, 2.0)], 1)
            last_d = np.where(isb, d_hold, np.where(ish, hold[:, 0], ua[:, 0]))
            u = np.where(isb[:, None], np.stack([d_hold, np.full(n, -10.0)], 1), ua)
            u = np.where(ish[:, None], hold, u)
        else:
            u = np.stack([last_d, np.full(n, -10.0)], 1)
        X, _ = step(X, u, EVAL_DT, mu, mu, kappa)
    worst = {}
    for i in range(n):
        key = (G[i], A[i])
        worst[key] = min(worst.get(key, math.inf), best[i])
    out_cells = {}
    for gi, key in enumerate(keys):
        cands = [(worst[(gi, a)], a) for a in list(groups[key]) + ([BRAKE, HOLD] if hold_range else [BRAKE])]
        top = max(w for w, _ in cands)
        good = [a for w, a in cands if w >= top - 0.05]
        if HOLD in good:                 # least intervention: act only when acting now is safer
            out_cells[key] = HOLD
        elif BRAKE in good:
            out_cells[key] = BRAKE
        else:
            out_cells[key] = min(good, key=lambda e: (round(T.u[e, 0, 1], 3), abs(T.u[e, 0, 0])))
    return out_cells


def safer(T, es):
    return min(es, key=lambda e: (round(T.u[e, 0, 1], 3), abs(T.u[e, 0, 0])))


# ------------------------------------------------------------------------------ vehicles

from .drivers import Driver                       # noqa: E402


def cstop(f, kappa):
    """Controlled stop from fast signals only."""
    return cstop_law(f.vw, f.r, kappa)


class Normal2(Driver):
    """The AI every 100 ms; its command held. Watchdog: controlled stop from fast signals."""
    name = 'normal'

    def __init__(self, net, scn, cfg):
        super().__init__(net, scn, cfg)
        self.k0, self.mu0 = scn.get('kappa', 0.0), scn['mu']

    def road(self):
        if self.cmd_meas is not None:
            return float(self.cmd_meas.obs[I['kappa']]), float(self.cmd_meas.obs[I['mu']])
        return self.k0, self.mu0

    def fast(self, t, m):
        if self.silent(t):
            return cstop(m.fast, self.road()[0])
        return self.cmd


def aeb_fast(f, mu):
    """The brake rule's trigger from range zones: a closing return inside the vehicle's own
    corridor with a time to collision within the stopping time plus 0.5 s."""
    sel = f.zr < RMAX - 1.0
    if not sel.any():
        return False
    lat = f.zr * np.sin(Z_CEN)
    close = -f.zv
    inpath = sel & (np.abs(lat) <= HALF_W + 0.3) & (close > 0.3)
    if not inpath.any():
        return False
    ttc = (f.zr[inpath] / close[inpath]).min()
    return ttc <= f.vw / (0.9 * mu * G) + 0.5


class BrakeRule2(Normal2):
    def __init__(self, net, scn, cfg, variant='latch'):
        super().__init__(net, scn, cfg)
        self.variant = variant
        self.name = 'brake-' + variant
        self.yaw = YawCheck()
        self.t_trig, self.t_last, self.disarm = None, -1.0, -1.0

    def fast(self, t, m):
        u = np.array(super().fast(t, m), float)
        f = m.fast
        trig = aeb_fast(f, self.road()[1]) or self.yaw.update(f.vw, f.delta, f.r)
        if trig:
            self.t_last = t
        if trig and self.t_trig is None and t >= self.disarm:
            self.t_trig = t
            self.log.setdefault('trig', t)
        if self.t_trig is not None:
            if self.variant == 'hand' and self.cmd_obs_t >= self.t_trig:
                self.t_trig, self.disarm = None, t + 1.0
            elif self.variant == 'latch' and (f.vw < 0.1 or t - self.t_last > 0.3):
                self.t_trig = None
            else:
                u[1] = -10.0
        return u


class Foresight2(Normal2):
    def __init__(self, net, scn, cfg, answers=True):
        super().__init__(net, scn, cfg)
        self.answers = answers
        self.name = 'foresight' if answers else 'foresight-brake'
        from .world import scene_boxes
        self.boxes = scene_boxes(scn)          # the AI's map of the street
        self.table = None
        self.event = None
        self.latch = None
        self.events = []
        self.istats = []
        self.log['events'] = self.events
        self.psi = 0.0
        self.psi_log = []
        self.cnt = 0
        self.anom_prev, self.anom_off = False, -math.inf
        self.dev_prev, self.dev_off = False, -math.inf
        self.max_lookups = 0
        self.dev = np.zeros(0, int)
        self.devcnt = np.zeros(ZN, int)
        self.er = self.ea = 0.0
        self.div = 0
        self.modes = bytearray()               # per tick: what the loop applied (MODES)
        self.cur_mode = 0

    def cycle(self, t, m):
        super().cycle(t, m)
        sched = [(0.0, self.cmd.copy())] + [(ta - t, p[1]) for (ta, kind, p) in self.pending if kind == 'cmd']
        tab = imagine2(self.net, t, m.obs, m.s, self.boxes, self.cfg, self.istats, m.ay, sched, self.answers)
        self.pending.append((t + self.cfg.LF, 'table', tab))
        self.pending.sort(key=lambda e: e[0])

    def on_output(self, t, kind, payload):
        if kind == 'table':
            self.table = payload
        else:
            super().on_output(t, kind, payload)

    def psi_at(self, t):
        k = int(round(t / 0.001))
        return self.psi_log[k] if 0 <= k < len(self.psi_log) else self.psi

    def fast(self, t, m):
        self.cur_mode = 0
        u = self._fast(t, m)
        self.modes.append(self.cur_mode)
        return u

    def _fast(self, t, m):
        f = m.fast
        self.psi += f.r * 0.001
        self.psi_log.append(self.psi)
        tab = self.table
        stall = t - self.last_out_t > self.cfg.P + 0.05          # the AI is late or dead
        valid = False
        if tab is not None:
            jf = (t - tab.t_obs) / 0.01
            j = int(jf)
            valid = 0 <= j < 119 and t <= tab.t_obs + self.cfg.T_VALID
        anom = False
        dev_on = False
        if valid:
            tr = tab.tracks[1] if (stall and len(tab.tracks) > 1) else tab.tracks[0]
            a_ = jf - j
            rh = tr.r[j] * (1 - a_) + tr.r[j + 1] * a_
            ah = tr.ay[j] * (1 - a_) + tr.ay[j + 1] * a_
            self.er, self.ea = f.r - rh, f.ay - ah
            thr_r, thr_a = imu_thr(rh, ah)
            fire = abs(self.er) > thr_r or abs(self.ea) > thr_a
            self.cnt = self.cnt + 1 if fire else 0
            anom = self.cnt >= THR_N
            below = f.zr < tr.thr[j]
            self.devcnt = np.where(below, self.devcnt + 1, 0)
            self.dev = np.nonzero(self.devcnt >= DEV_N)[0]
            dev_on = len(self.dev) > 0
        anom_edge = anom and not self.anom_prev and t - self.anom_off >= 0.05
        if self.anom_prev and not anom:
            self.anom_off = t
        self.anom_prev = anom
        dev_edge = dev_on and not self.dev_prev and t - self.dev_off >= 0.05
        if self.dev_prev and not dev_on:
            self.dev_off = t
        self.dev_prev = dev_on
        if self.event is None and (dev_edge or anom_edge):
            self.event = dict(kind=RANGE if dev_edge else IMU, t_on=t, t_match=None, entry=None,
                              fallback=0, latched=0, conflict=None, what=None, err_d=[], err_a=[],
                              zones=int(len(self.dev)), diverged=None, stall=bool(stall))
            self.events.append(self.event)
            self.latch = None
        if self.event is not None and self.cmd_obs_t >= self.event['t_on']:
            self.event['t_release'] = t
            self.event = None
            self.latch = None
        if self.event is not None:
            return self.on_event(t, m, tab, valid)
        if stall:                                   # the AI is late: controlled stop at once
            self.cur_mode = 5
            return cstop(f, self.road()[0])
        return self.cmd

    def keep(self, t, f):
        """The prepared answer 'keep the AI's command': its command, or the controlled stop if the
        AI is late (that is what the vehicle does without an event)."""
        if t - self.last_out_t > self.cfg.P + 0.05:
            return cstop(f, self.road()[0])
        return self.cmd

    def brake(self):
        """No match (or no answers): brake, steering held. Full braking for a range trigger; for an
        IMU trigger (the vehicle may be sliding) 4 m/s^2, so the tyres keep some side grip."""
        if self.event is not None and self.event['kind'] == IMU:
            return np.array([self.cmd[0], -4.0])
        return np.array([self.cmd[0], -10.0])

    def follows(self, tab, e, tau, f):
        """Does the imagined object's return still show where the answer expects it?"""
        if tab.kind[e] != RANGE:
            return True
        if tau <= TAU[-1]:
            jj = min(int(np.searchsorted(TAU, tau, 'right') - 1), len(TAU) - 2)
            a_ = (tau - TAU[jj]) / (TAU[jj + 1] - TAU[jj])
        else:
            jj, a_ = len(TAU) - 2, (tau - TAU[-2]) / (TAU[-1] - TAU[-2])
        pz = tab.pz[e, jj] * (1 - a_) + tab.pz[e, jj + 1] * a_
        pr = tab.pr[e, jj] * (1 - a_) + tab.pr[e, jj + 1] * a_
        if not (0.0 <= pz < ZN) or pr > RMAX - 1.0:
            return True
        i0 = int(pz)
        tol = FOLLOW_TOL + 0.05 * pr
        for i in range(max(0, i0 - 1), min(ZN, i0 + 2)):
            if abs(f.zr[i] - pr) <= tol:
                return True
        return False

    def on_event(self, t, m, tab, valid):
        ev = self.event
        f = m.fast
        if ev.get('prepared_brake'):
            ev['latched'] += 1
            self.cur_mode = 2
            return self.brake()
        if ev.get('prepared_hold'):
            ev['latched'] += 1
            self.cur_mode = 3
            return self.keep(t, f)
        self.cur_mode = 4
        if not self.answers or not valid or ev['diverged'] is not None:
            ev['fallback'] += 1
            return self.brake()
        if self.latch is not None:
            tab, e, t0 = self.latch            # the answer keeps the table it came from
            tau = t - t0
            if tau <= TAU[-1] + HOLD_AFTER:
                self.div = 0 if self.follows(tab, e, tau, f) else self.div + 1
                if self.div >= FOLLOW_N:        # reality does not follow the imagined situation: brake
                    ev['diverged'] = t
                    self.latch = None
                    ev['fallback'] += 1
                    return self.brake()
                jj = int(np.searchsorted(TAU, tau + 1e-9, 'right') - 1)
                u = tab.u[e, jj] + tab.Kf[e, jj] @ np.array([f.vw - tab.vref[e, jj], f.r - tab.rref[e, jj]])
                u = np.array([np.clip(u[0], -0.5, 0.5), np.clip(u[1], -10.0, 2.0)])
                ev['latched'] += 1
                self.cur_mode = 1
                if ev['latched'] <= 150:
                    ua = self.net(m.obs)
                    ev['err_d'].append(abs(u[0] - ua[0]))
                    ev['err_a'].append(abs(u[1] - ua[1]))
                return u
            ev['fallback'] += 1
            return self.brake()
        e = self.match(t, f, tab, ev['kind'])
        if e == HOLD:                           # the prepared answer is to keep the AI's command
            ev['t_match'], ev['entry'], ev['what'], ev['conflict'] = t, HOLD, 'hold', False
            ev['prepared_hold'] = True
            ev['latched'] += 1
            self.cur_mode = 3
            return self.keep(t, f)
        if e == BRAKE:                          # the prepared answer is to brake
            ev['t_match'], ev['entry'], ev['what'], ev['conflict'] = t, BRAKE, 'brake', False
            ev['prepared_brake'] = True
            ev['latched'] += 1
            self.cur_mode = 2
            return self.brake()
        if e is not None:
            self.latch = (tab, e, t)
            self.div = 0
            ev['t_match'], ev['entry'] = t, int(e)
            ev['conflict'] = bool(tab.conflict[e])
            ev['what'] = str(tab.info[e][0][0])
            return self.on_event(t, m, tab, valid)
        ev['fallback'] += 1
        return self.brake()

    def match(self, t, f, tab, kind):
        """Fixed worst case: at most ZN deviating zones x 9 cell reads, or 9 for the IMU."""
        rel = t - tab.t_obs
        edges = slot_edges(self.cfg.LF)
        k = -1
        for s_ in range(3):
            if edges[s_] <= rel < edges[s_ + 1]:
                k = s_
        if k < 0:
            return None
        psi_rel = self.psi - self.psi_at(tab.t_obs)
        reads = 0

        def ok(e, want):
            if e == BRAKE or e == HOLD:
                return True
            return (tab.kind[e] == want and abs(f.vw - tab.v0[e]) <= DV_OK
                    and abs(psi_rel - tab.psi0[e]) <= DPSI_OK
                    and (want == IMU or not self.anom_prev))

        cands = []
        if kind == RANGE:
            keys = []
            for i in self.dev:
                rb = int(f.zr[i])
                c = int(np.clip(round(f.zv[i] + f.vw * math.cos(Z_CEN[i])), -3, 3))
                keys.append((i, rb, c))
            for (i, rb, c) in keys:
                reads += 1
                e = tab.cells.get((k, i, rb, c))
                if e is not None and ok(e, RANGE):
                    cands.append(e)
            if not cands:
                for (i, rb, c) in keys:
                    for di in (-1, 0, 1):
                        for dr in (-1, 0, 1):
                            if di == 0 and dr == 0:
                                continue
                            reads += 1
                            e = tab.cells.get((k, i + di, rb + dr, c))
                            if e is not None and ok(e, RANGE):
                                cands.append(e)
        else:
            b1, b2 = int(round(self.er / 0.04)), int(round(self.ea / 0.5))
            for d1 in (0, -1, 1):
                for d2 in (0, -1, 1):
                    reads += 1
                    e = tab.cells.get((k, 'imu', b1 + d1, b2 + d2))
                    if e is not None and ok(e, IMU):
                        cands.append(e)
                if cands:
                    break
        self.max_lookups = max(self.max_lookups, reads)
        if not cands:
            return None
        if kind == RANGE and BRAKE in cands:    # the safer of several: braking, if one of them says so
            return BRAKE
        if kind == IMU and HOLD in cands:       # ... or for a slide, keeping the AI's command
            return HOLD
        real = [c for c in cands if c >= 0]
        if not real:
            return cands[0]                     # HOLD (range) or BRAKE (IMU)
        return safer(tab, real)


def make2(kind, net, scn, cfg):
    from .drivers import Oracle
    if kind == 'normal':
        return Normal2(net, scn, cfg)
    if kind == 'brake-latch':
        return BrakeRule2(net, scn, cfg, 'latch')
    if kind == 'brake-hand':
        return BrakeRule2(net, scn, cfg, 'hand')
    if kind in ('brake-ttc', 'brake-ttc-hand', 'brake-lane'):
        from .rules import BrakeTTC
        return BrakeTTC(net, scn, cfg, kind[len('brake-'):])
    if kind in ('foresight', 'foresight-brake'):          # v2: the reflex (fs/reflex.py)
        from .reflex import Foresight3
        return Foresight3(net, scn, cfg, kind == 'foresight')
    if kind == 'foresight2':                               # the second design (the table)
        return Foresight2(net, scn, cfg, True)
    if kind == 'foresight2-brake':
        return Foresight2(net, scn, cfg, False)
    if kind == 'oracle':
        return Oracle(net, scn, cfg)
    raise ValueError(kind)
