"""Foresight v2: the reflex (notes/brief.md, "Foresight v2"; feasibility/CRITERIA-3.md).

The table of the second design failed because a trigger cannot tell a child who keeps walking
from one who stops (feasibility/RESULTS.md). Here, instead of a table, every 100 ms the AI fits a
reflex: a small function of fixed size, trained on its imagined futures, that the 1 kHz loop
evaluates on the fast signals and their last 50 ms of history, every tick, and whose output is the
command. It expires like a table entry.

What the AI does every 100 ms (fit_reflex):
  1. Its own drive (as in the second design: with its own command timing), 1.2 s ahead in class
     kill and 0.5 s elsewhere: only there can the AI fall silent, so only there is a reflex used
     longer than 0.2 s after its observation (the rows past that are never read elsewhere).
  2. What the range zones should show along that drive from the street it knows: the parked cars,
     the building fronts and the oncoming car. Not the pedestrians and objects it tracks: those
     are what the reflex is for. As in the second design, a zone's threshold is the smallest
     expected range over the AI's pose uncertainty and 10 ms of timing, less 0.3 m and 4%, and
     never beyond 35.5 m. The thresholds of the street are indexed by how far the vehicle has
     gone (so braking does not make parked cars look closer than expected), those of the
     oncoming car by time; both are shifted by how far the vehicle's heading has turned away
     from the predicted one (so a swerve does not make the building fronts look closer). The 60
     zones are extended to 72 for that shift.
  3. Imagined futures (straight roads): a child stepping out of each gap of the parked row
     (depths, speeds, angles, from standing or at speed, start times; walking on, or stopping
     0.5 m or 1.4 m beyond the line of the parked cars), an object appearing in the lane, and, for
     what it already tracks, that object's possible futures (keeps its velocity, faster, slower,
     turns, stops; a standing pedestrian beside the road who starts to walk toward it). Each
     future runs from the moment its hazard would first show in the zones (or from now, for a
     tracked one) to 0.27 s after the observation, with the network driving every 10 ms on the
     true imagined situation: what the AI would do if it saw at once.
  4. At every 10 ms step of every future from the reflex's publication on, the features the
     1 kHz loop would compute (below), with the sensor noise the loop would see, and the target:
     the network's command minus the AI's held command at that moment.
  5. The fit: a fixed random layer of 64 tanh units on the standardised features, then ridge
     least squares for the two outputs (plus a linear and a constant term). The reflex is the
     weights, the standardisation, the thresholds and its envelope.

Features (the hazard: the hazard return nearest the vehicle and the hazard zones next to it within
1 m of its range): its distance ahead, the lateral positions of its outer zone edges, its own
radial speed (measured radial velocity plus the vehicle's speed along the zone) now and averaged
over the last 50 ms, how its lateral extent and distance changed over the last 50 ms, and its
number of zones. Nothing about the vehicle's own motion: with the vehicle's yaw rate, steering and
speed as inputs the fit learnt that steering predicts more steering, and in closed loop the reflex
steered itself off the road.

Envelope: the training box of the hazard's distance, lateral extent and radial speeds (now and
over 50 ms), widened by the larger of one standard deviation plus a quarter of its width and
2 m, 0.4 m, 1.0 m/s and 0.8 m/s. The other inputs are clipped to their training box widened by one
standard deviation plus a quarter of its width, and the outputs to the training targets' range
widened by 10% of it either side.

What the 1 kHz loop does (Foresight3), every tick: a hazard return is a zone closer than its
threshold for 3 ticks (until 10 ticks above it), or a zone whose return moves on its own (radial
speed smoothed over 5 ticks at least 0.3 m/s, not closing at 60% of the oncoming car's speed or
more) for 3 ticks (until 10 ticks without). No hazard return: the AI's command. A hazard inside
the envelope: the AI's command plus the reflex's output; the reflex steers, and brakes harder than
the AI's command only for a hazard in the path (the corridor of half the vehicle's width plus
0.3 m along the lane, the hazard's extent taken from its outer zones' centres); it never brakes
less. Outside the envelope (or after leaving it, until 20 ticks back inside): a hazard in the path
that the AI does not track gets full braking (steering held); one not in the path, or the object
the AI tracks (within 2 m and 1 m of where the AI predicts it), gets the AI's own command (made for
it). The AI late (no command for 150 ms after its last one): the controlled stop at once, and full
braking for a hazard in the path while the last reflex's thresholds are valid; the reflex itself
is not used (it was fitted along the AI's own drive). No valid reflex: the controlled stop (the AI
late), or before the first reflex of a run the AI's command.

The reflex has no answer of its own for an IMU anomaly (slip, gust): in the second design's
imagination, keeping the AI's command was the safer answer to almost every imagined slip and gust,
and the oracle (the network every millisecond) gains little there (feasibility/RESULTS.md). The
IMU is not one of its inputs.
"""
import math

import numpy as np

from .core import FRONT, HALF_W, I, NO_PARK, NOBS, NOM, PED_R, ego_to_obs, step
from .fast import RMAX, Z_CEN, Z_EDGES, ZN, radial, sensor_pose
from .foresight2 import (DEV_N, DEV_RMAX, OBJ_R, PERT, Normal2, _at, cstop, nominal, side_slip)

DZ = float(Z_EDGES[1] - Z_EDGES[0])        # one zone, 1 degree
NEXT = 6                                   # extra zones each side, for the heading shift
ZE = ZN + 2 * NEXT
ZE_CEN = Z_CEN[0] + DZ * (np.arange(ZE) - NEXT)
RAYS_E = np.concatenate([ZE_CEN - np.radians(0.25), ZE_CEN + np.radians(0.25)])
COS_C, SIN_C = np.cos(Z_CEN), np.sin(Z_CEN)
SIN_E = np.sin(Z_EDGES)

CL_DR = 1.0                                # m: zones next to the nearest within this are the hazard
CL_W = 12                                  # at most this many zones either side
HIST_T = 0.05                              # s of history the features use
AGE_CAP = 0.3
STEP = 0.01                                # s: the imagination's step
HORIZON = 0.27                             # s after the observation that a reflex is trained for
NH = 64                                    # hidden units
RIDGE = 1.0
ENV_MARGIN = 1.0                           # envelope: the training box, widened by this (in
ENV_FRAC = 0.25                            # standard deviations) and this share of its width
STOP_LINES = (0.5, 1.4)                    # m beyond the parked line where imagined children stop
FEAT = ('x', 'ylo', 'yhi', 'rho', 'rho50', 'dylo', 'dyhi', 'dx', 'nz')
MOV_THR = 0.3                              # m/s: a return moving on its own (radial speed) is a hazard
MOV_K = 1.0 - math.exp(-1.0 / 5.0)         # ... its radial speed smoothed over 5 ticks
MOV_N = 3                                  # ... for this many ticks
MOV_ONC = 0.6                              # returns closing at this share of the oncoming car's speed are it
DEV_OFF = 10                               # ticks above its threshold before a zone stops deviating
ENV_BACK = 20                              # ticks inside the envelope before the reflex is used again
OUT_MARGIN = 0.1                           # outputs clipped to the training targets' range +- this share
JUMP_X, JUMP_Y = 1.5, 0.8                  # m: a hazard whose nearest point or edge jumps more is a new one
GAP_T = 0.05                               # s: a hazard unseen this long is a new one when it shows again
NF = len(FEAT)
ENV_IDX = np.array([FEAT.index(k) for k in ('x', 'ylo', 'yhi', 'rho', 'rho50')])   # what the envelope checks
ENV_ABS = np.zeros(len(FEAT))              # ... and its smallest widening, in the features' own units
for _k, _v in dict(x=2.0, ylo=0.4, yhi=0.4, rho=1.0, rho50=0.8).items():
    ENV_ABS[FEAT.index(_k)] = _v
KNOWN_GX, KNOWN_GY = 2.0, 1.0              # m: a hazard this close to the tracked object's prediction is it
W_PATH = HALF_W + 0.3                      # m: the corridor along the lane in which a hazard is in the path
_RNG = np.random.default_rng(20261130)
A_ELM = _RNG.normal(0.0, 1.0 / math.sqrt(NF), (NF, NH))
B_ELM = _RNG.uniform(-1.0, 1.0, NH)


# --------------------------------------------------------------------------- geometry

def cast_boxes_e(sx, sy, psi, boxes):
    """Ranges in the 72 extended zones to axis-aligned boxes (as fast.cast_boxes)."""
    T = len(sx)
    if len(boxes) == 0:
        return np.full((T, ZE), RMAX)
    th = psi[:, None] + RAYS_E[None, :]
    with np.errstate(divide='ignore', invalid='ignore'):
        ix = 1.0 / np.cos(th)
        iy = 1.0 / np.sin(th)
        b = boxes[None, None, :, :]
        tx1 = (b[..., 0] - sx[:, None, None]) * ix[..., None]
        tx2 = (b[..., 1] - sx[:, None, None]) * ix[..., None]
        ty1 = (b[..., 2] - sy[:, None, None]) * iy[..., None]
        ty2 = (b[..., 3] - sy[:, None, None]) * iy[..., None]
        tmin = np.maximum(np.minimum(tx1, tx2), np.minimum(ty1, ty2))
        tmax = np.minimum(np.maximum(tx1, tx2), np.maximum(ty1, ty2))
        hit = tmax >= np.maximum(tmin, 0.0)
    d = np.where(hit, np.maximum(tmin, 0.0), np.inf).min(-1)
    return np.minimum(np.minimum(d[:, :ZE], d[:, ZE:]), RMAX)


def thresholds_e(rlo):
    """As foresight2._thresholds, for the extended zones: rlo (n, ZE) -> thresholds (n, ZE)."""
    lt = rlo.copy()
    lt[1:] = np.minimum(lt[1:], rlo[:-1])
    lt[:-1] = np.minimum(lt[:-1], rlo[1:])
    thr = np.where(lt >= RMAX - 1e-6, RMAX - 1.0, lt - (0.3 + 0.04 * lt))
    return np.minimum(thr, DEV_RMAX)


def shift_index(dpsi):
    """Extended-zone indices (lower, upper) that each of the 60 zones looks at when the heading is
    dpsi (rad, (N,)) to the left of the predicted one. Returns two (N, ZN) int arrays."""
    pos = np.round((Z_CEN[None, :] + np.asarray(dpsi, float)[:, None] - ZE_CEN[0]) / DZ, 6)
    lo = np.clip(np.floor(pos).astype(int), 0, ZE - 1)
    return lo, np.clip(np.ceil(pos).astype(int), 0, ZE - 1)


def lookup(tab_s, tab_o, s_plan, s, j_t, dpsi, by_time=False):
    """Per-zone values for N vehicles at distance s (relative, (N,)), time index j_t ((N,)) and
    heading offset dpsi ((N,)): the street's table by distance, the oncoming car's by time, both
    shifted by the heading offset, the smaller of the two neighbouring extended zones."""
    lo, hi = shift_index(dpsi)
    if by_time:                                   # one table, indexed by time
        jt = np.clip(j_t, 0, len(tab_s) - 1)
        return np.minimum(tab_s[jt[:, None], lo], tab_s[jt[:, None], hi])
    js = np.clip(np.searchsorted(s_plan, s, 'right') - 1, 0, len(s_plan) - 1)
    rs = np.minimum(tab_s[js[:, None], lo], tab_s[js[:, None], hi])
    if tab_o is None:
        return rs
    jt = np.clip(j_t, 0, len(tab_o) - 1)
    ro = np.minimum(tab_o[jt[:, None], lo], tab_o[jt[:, None], hi])
    return np.minimum(rs, ro)


# --------------------------------------------------------------------------- features

def cluster(zr, dev):
    """The hazard: the nearest deviating zone and its neighbours (deviating, within CL_DR of its
    range). zr, dev: (N, ZN). Returns (has, i_near, i_lo, i_hi, r_near, nz)."""
    N = zr.shape[0]
    has = dev.any(1)
    zd = np.where(dev, zr, np.inf)
    i0 = zd.argmin(1)
    r0 = zd[np.arange(N), i0]
    ok = dev & (np.abs(zr - r0[:, None]) < CL_DR)
    lo, hi = i0.copy(), i0.copy()
    go_l, go_r = has.copy(), has.copy()
    for k in range(1, CL_W + 1):
        il, ir = i0 - k, i0 + k
        vl = go_l & (il >= 0)
        vl &= ok[np.arange(N), np.clip(il, 0, ZN - 1)]
        lo = np.where(vl, il, lo)
        go_l = vl
        vr = go_r & (ir < ZN)
        vr &= ok[np.arange(N), np.clip(ir, 0, ZN - 1)]
        hi = np.where(vr, ir, hi)
        go_r = vr
    return has, i0, lo, hi, r0, hi - lo + 1


def snap(zr, zv, vw, dev):
    """The hazard's instantaneous features: x, ylo, yhi, rho, nz (N rows; nan where none)."""
    has, i0, lo, hi, r0, nz = cluster(zr, dev)
    x = r0 * COS_C[i0]
    ylo = r0 * SIN_E[lo]
    yhi = r0 * SIN_E[np.minimum(hi + 1, ZN)]
    rho_z = zv + vw[:, None] * COS_C[None, :]
    idx = np.arange(ZN)[None, :]
    m = (idx >= lo[:, None]) & (idx <= hi[:, None])
    rho = (rho_z * m).sum(1) / np.maximum(m.sum(1), 1)
    nan = np.where(has, 1.0, np.nan)
    return has, x * nan, ylo * nan, yhi * nan, rho * nan, nz.astype(float) * nan


class History:
    """The last HIST_T of a hazard's snapshots (for the loop: one vehicle, every tick). A hazard
    unseen for GAP_T, or whose nearest point or edge jumps (another return), starts over."""

    def __init__(self):
        self.buf = []
        self.last = None                 # (t, x, ylo) of the last tick with a hazard

    def new_segment(self, t, x, ylo):
        L = self.last
        return L is None or t - L[0] >= GAP_T - 1e-9 or abs(x - L[1]) > JUMP_X or abs(ylo - L[2]) > JUMP_Y

    def push(self, t, has, x, ylo, yhi, rho):
        if has:
            if self.new_segment(t, x, ylo):
                self.buf = []
            self.last = (t, x, ylo)
        self.buf.append((t, has, x, ylo, yhi, rho))
        while self.buf and t - self.buf[0][0] > HIST_T + 1e-9:
            self.buf.pop(0)

    def feats(self, t, x, ylo, yhi, rho, t_first):
        """rho50, dylo, dyhi, dx, age."""
        old = [b for b in self.buf if b[1]]
        if old:
            o = old[0]
            dylo, dyhi, dx = ylo - o[3], yhi - o[4], x - o[2]
            rho50 = float(np.mean([b[5] for b in old]))
        else:
            dylo = dyhi = dx = 0.0
            rho50 = rho
        return rho50, dylo, dyhi, dx, min(t - t_first, AGE_CAP)


# --------------------------------------------------------------------------- the reflex

class Reflex:
    """What the AI publishes every 100 ms."""

    def eval(self, z):
        zs = np.clip((z - self.mu) / self.sd, self.lo, self.hi)      # no extrapolation in any input
        h = np.tanh(zs @ A_ELM + B_ELM)
        return np.clip(np.concatenate([h, zs, [1.0]]) @ self.W, self.ylo, self.yhi)

    def inside(self, z):
        zs = ((z - self.mu) / self.sd)[ENV_IDX]
        return bool(np.all(zs >= self.lo[ENV_IDX]) and np.all(zs <= self.hi[ENV_IDX]))

    def is_known(self, s, tau, x, ylo, yhi):
        """Is the hazard the object the AI tracks (near where the AI predicts it)?"""
        if self.known is None:
            return False
        j = min(int(round(tau / STEP)), len(self.known) - 1)
        xe = self.known[j, 0] + (self.s_plan[j] - s)          # the vehicle may be behind its plan
        ye = self.known[j, 1]
        return abs(x - xe) < KNOWN_GX + 0.1 * abs(xe) and ylo - KNOWN_GY <= ye <= yhi + KNOWN_GY

    def thr(self, s, tau, dpsi):
        j_t = int(round(tau / STEP))
        return lookup(self.thr_s, self.thr_o, self.s_plan, np.array([s]), np.array([j_t]),
                      np.array([dpsi]))[0]


class Hz:
    """Imagined hazards, one per future (arrays): position, direction, speed law, size."""

    def __init__(self, x, y, ux, uy, v, vmax, acc, t_start, travel, t_dec, t_exist, rad, kind):
        self.twin = np.arange(len(np.atleast_1d(x)))
        self.x, self.y = np.asarray(x, float).copy(), np.asarray(y, float).copy()
        self.ux, self.uy = np.asarray(ux, float), np.asarray(uy, float)
        self.v = np.asarray(v, float).copy()
        self.vmax, self.acc = np.asarray(vmax, float), np.asarray(acc, float)
        self.t_start = np.asarray(t_start, float)
        self.left = np.asarray(travel, float).copy()       # travel left before it stops (inf)
        self.t_dec = np.asarray(t_dec, float)              # it slows to a stop from then (inf)
        self.t_exist = np.asarray(t_exist, float)          # it exists from then (appearing object)
        self.rad = np.asarray(rad, float)
        self.kind = np.asarray(kind)
        self.v0 = np.zeros(len(self.x))
        self.started = np.zeros(len(self.x), bool)

    def __len__(self):
        return len(self.x)

    def take(self, idx):
        h = Hz.__new__(Hz)
        for k, v in self.__dict__.items():
            setattr(h, k, v[idx].copy())
        return h

    def step(self, tau, dt):
        go = tau >= self.t_start
        if True:
            first = go & (self.v0 > 0.0) & ~self.started
            self.v = np.where(first, self.v0, self.v)
            self.started = self.started | go
        dec = (tau >= self.t_dec) | (self.left <= self.v ** 2 / 8.0)
        v = np.where(dec, np.maximum(self.v - 4.0 * dt, 0.0), np.minimum(self.v + self.acc * dt, self.vmax))
        self.v = np.where(go, v, self.v)
        mv = np.where(go, self.v * dt, 0.0)
        self.x += mv * self.ux
        self.y += mv * self.uy
        self.left -= mv

    def vel(self, tau):
        go = tau >= self.t_start
        s = np.where(go, self.v, 0.0)
        return s * self.ux, s * self.uy


def _gaps(boxes, ypark):
    b = boxes[np.abs(boxes[:, 3] - ypark) < 1e-6]
    b = b[np.argsort(b[:, 0])]
    return [(b[k, 1], b[k + 1, 0]) for k in range(len(b) - 1) if b[k + 1, 0] - b[k, 1] > 0.3]


def _unknown_children(sx0, v0, ypark, boxes, W_END):
    """Children stepping out of the gaps ahead: depth, speed, angle, start time, stop line."""
    gaps = [g for g in _gaps(boxes, ypark) if sx0 + 1.0 <= 0.5 * (g[0] + g[1]) <= sx0 + 36.0 + v0 * W_END]
    rows = []
    for (g0, g1) in gaps:
        xc = 0.5 * (g0 + g1)
        for depth in (0.3, 0.8):
            for vc in (1.0, 2.0, 3.0):
                for ang in (-30.0, 0.0, 30.0):
                    for run in (0.0, 1.0):          # from standing (4 m/s^2), or already at speed
                        for ts in np.arange(-0.8, W_END + 1e-9, 0.1):
                            for stop in (math.inf,) + STOP_LINES:
                                rows.append((xc, ypark - depth - PED_R, math.radians(ang), vc, ts, stop, run))
    if not rows:
        return None
    R = np.array(rows)
    th = R[:, 2]
    ux, uy = np.sin(th), np.cos(th)
    lat = np.where(np.isfinite(R[:, 5]), ypark + R[:, 5] - (R[:, 1] + PED_R), np.inf)
    travel = np.where(np.isfinite(lat), lat / np.maximum(uy, 0.3), np.inf)
    n = len(R)
    h = Hz(R[:, 0], R[:, 1], ux, uy, np.zeros(n), R[:, 3], np.full(n, 4.0), R[:, 4], travel,
           np.full(n, np.inf), np.full(n, -np.inf), np.full(n, PED_R), np.full(n, 'child'))
    h.v0 = R[:, 3] * R[:, 6]                    # at its start it is at this speed
    ns = 1 + len(STOP_LINES)                    # the stop variants follow their walking twin
    h.twin = np.arange(n) - np.arange(n) % ns
    return h


def _objects(sx0, W_END):
    rows = [(sx0 + dx, y, ta) for dx in np.arange(6.0, 36.01, 2.5) for y in (-1.2, -0.6, 0.0, 0.6, 1.2)
            for ta in np.arange(0.0, W_END + 1e-9, 0.08)]
    R = np.array(rows)
    n = len(R)
    z = np.zeros(n)
    return Hz(R[:, 0], R[:, 1], z, np.ones(n), z, z, z, np.full(n, np.inf), np.full(n, np.inf),
              np.full(n, np.inf), R[:, 2], np.full(n, OBJ_R), np.full(n, 'object'))


def _known(o0, s_abs):
    """The futures of what the AI tracks now."""
    x0 = s_abs + FRONT + o0[I['pdx']]          # (the front bumper's x at the observation, approx.)
    y0, vx, vy = o0[I['py']], o0[I['pvx']], o0[I['pvy']]
    sp = math.hypot(vx, vy)
    rows = []
    if sp < 0.3:
        rows.append((x0, y0, 0.0, 1.0, 0.0, 0.0, math.inf, math.inf))      # stays
        if abs(y0) > 1.5:                       # beside the road: may start to walk toward it
            toward = 1.0 if y0 < 0 else -1.0
            for vc in (1.0, 2.0, 3.0):
                for ang in (-20.0, 0.0, 20.0):
                    for ts in (0.0, 0.1, 0.2):
                        for dec in (math.inf, 0.35):
                            a = math.radians(ang)
                            rows.append((x0, y0, math.sin(a), toward * math.cos(a), 0.0, vc, ts, ts + dec))
    else:
        ux, uy = vx / sp, vy / sp
        for f in (0.7, 1.0, 1.3):
            for turn in (-15.0, 0.0, 15.0):
                c, s = math.cos(math.radians(turn)), math.sin(math.radians(turn))
                tx, ty = ux * c - uy * s, ux * s + uy * c
                for dec in (math.inf, 0.0, 0.1, 0.2):
                    rows.append((x0, y0, tx, ty, sp * f, sp * f, -1.0, dec))
    R = np.array(rows)
    n = len(R)
    kind = 'object' if (sp < 0.3 and abs(y0) <= 1.5) else 'known'
    return Hz(R[:, 0], R[:, 1], R[:, 2], R[:, 3], R[:, 4], R[:, 5], np.full(n, 4.0), R[:, 6],
              np.full(n, np.inf), R[:, 7], np.full(n, -np.inf), np.full(n, PED_R), np.full(n, kind))


def radial_f(ps, vx, vy, ox, oy):
    """As fast.radial, with the zone bearings' cosines and sines precomputed: (N,) -> (N, ZN)."""
    c, s_ = np.cos(ps)[:, None], np.sin(ps)[:, None]
    ct = c * COS_C[None, :] - s_ * SIN_C[None, :]
    st = s_ * COS_C[None, :] + c * SIN_C[None, :]
    return (np.asarray(ox, float) - vx)[:, None] * ct + (np.asarray(oy, float) - vy)[:, None] * st


def cast1(sx, sy, ps, cx, cy, cr):
    """As fast.cast_circles for one circle per row: (N,) each -> (N, ZN) range (inf where none)."""
    dx = cx - sx
    dy = cy - sy
    d = np.hypot(dx, dy)
    beta = np.arctan2(dy, dx) - ps
    alpha = np.arcsin(np.clip(cr / np.maximum(d, 1e-6), 0.0, 1.0))
    cov = (Z_EDGES[None, :-1] < (beta + alpha)[:, None]) & (Z_EDGES[None, 1:] > (beta - alpha)[:, None]) & \
          (dx > 0)[:, None]
    return np.where(cov, (d - cr)[:, None], np.inf)


def _zones_of(hz, tau, sx, sy, ps):
    """Range per zone of each future's hazard ((N, ZN), inf where it is not)."""
    rc = cast1(sx, sy, ps, hz.x, hz.y, hz.rad)
    return np.where((tau >= hz.t_exist)[:, None], rc, np.inf)


def fit_reflex(net, t_obs, o0, s_abs, boxes, cfg, sched=None, ay_meas=None, stats=None, model=True, rng=None):
    """The AI's work every 100 ms: its drive, the street's thresholds, imagined futures, the fit."""
    kappa, mu = float(o0[I['kappa']]), float(o0[I['mu']])
    if ay_meas is not None:
        o0 = o0.copy()
        o0[I['vy']] = side_slip(o0, ay_meas, mu, kappa)
    R = Reflex()
    R.t_obs, R.kappa, R.mu = t_obs, kappa, mu
    if sched is None:
        sched = [(0.0, net(o0))]
    stall_ok = getattr(cfg, 'stall_slots', True)
    nx, no, nu = nominal(net, o0, sched, cfg.P, cfg.L, mu, kappa, n=120 if stall_ok else 50, sub=2)
    n = len(nx)
    R.s_plan = nx[:, 0] - nx[0, 0]
    R.psi_plan = (nx[:, 2] - nx[0, 2]) + kappa * (nx[:, 0] - nx[0, 0])
    R.v_plan = nx[:, 3].copy()
    R.epsi_plan = nx[:, 2].copy()                # the predicted heading relative to the lane
    R.u_plan = nu
    # the street: by distance; the oncoming car: by time (both over the pose uncertainty)
    sx, sy, ps = sensor_pose(s_abs + nx[:, 0], nx[:, 1], nx[:, 2])
    # the AI publishes every 100 ms, so a reflex is used for at most HORIZON unless the AI stalls,
    # which in these scenarios happens only in class kill: elsewhere the street's thresholds past
    # 0.4 s are left out to save host time (behaviour is the same)
    nthr = n if stall_ok else min(n, 41)
    NP = len(PERT)
    dyp = np.array([q[0] for q in PERT])
    dpp = np.array([q[1] for q in PERT])
    sxt, syt, pst = sx[:nthr], sy[:nthr], ps[:nthr]
    SX = np.repeat(sxt, NP)
    SY = (syt[:, None] + dyp[None, :] * np.cos(pst)[:, None]).ravel()
    PS = (pst[:, None] + dpp[None, :]).ravel()
    bx = boxes
    if len(bx):
        bx = bx[(bx[:, 0] < sxt.max() + RMAX + 5) & (bx[:, 1] > sxt.min() - 1)]
    r9 = (cast_boxes_e(SX, SY, PS, bx) if len(bx) else np.full((nthr * NP, ZE), RMAX)).reshape(nthr, NP, ZE)
    R.thr_s = thresholds_e(r9.min(1))
    R.rhat_s = r9[:, NP // 2]
    if nthr < n:                                  # past 0.4 s: nothing ever deviates
        R.thr_s = np.vstack([R.thr_s, np.full((n - nthr, ZE), -1.0)])
        R.rhat_s = np.vstack([R.rhat_s, np.full((n - nthr, ZE), RMAX)])
    R.thr_o = R.rhat_o = None
    R.ov = float(o0[I['ov']]) if o0[I['odx']] < 99 else None
    if o0[I['odx']] < 99:
        f0 = s_abs + FRONT + o0[I['odx']]
        fr = f0 - o0[I['ov']] * STEP * np.arange(n)
        ob = np.array([[fr[j], fr[j] + 4.5, 2.6, 4.4] for j in range(nthr)])
        ro = _cast_moving_box(SX, SY, PS, ob, NP)
        R.thr_o = thresholds_e(ro.min(1))
        R.rhat_o = ro[:, NP // 2]
        if nthr < n:
            R.thr_o = np.vstack([R.thr_o, np.full((n - nthr, ZE), RMAX - 1.0)])
            R.rhat_o = np.vstack([R.rhat_o, np.full((n - nthr, ZE), RMAX)])
    # along the predicted drive itself (no heading shift): the 60 zones, for the trigger search
    lo0, hi0 = shift_index(np.zeros(1))
    sc = R.rhat_s if R.rhat_o is None else np.minimum(R.rhat_s, R.rhat_o)
    th = R.thr_s if R.thr_o is None else np.minimum(R.thr_s, R.thr_o)
    rhat60 = np.minimum(sc[:, lo0[0]], sc[:, hi0[0]])
    thr60 = np.minimum(th[:, lo0[0]], th[:, hi0[0]])
    R.has_model = False
    R.n_samples = 0
    R.n_futures = 0
    R.known = None
    if o0[I['ped']] > 0.5:
        tt = STEP * np.arange(n)
        cx = s_abs + FRONT + o0[I['pdx']] + o0[I['pvx']] * tt
        cy = o0[I['py']] + o0[I['pvy']] * tt
        dxw, dyw = cx - sx, cy - sy
        R.known = np.stack([dxw * np.cos(ps) + dyw * np.sin(ps), -dxw * np.sin(ps) + dyw * np.cos(ps)], 1)
    if not model:
        return R
    # imagined futures
    W_END = cfg.P + cfg.L + 0.05
    LF = cfg.LF
    J1 = min(int(round(HORIZON / STEP)) + 1, n - 1)
    ypark = float(o0[I['ypark']])
    parts = []
    if len(boxes) and ypark > NO_PARK + 0.1 and kappa == 0.0:
        h = _unknown_children(sx[0], nx[0, 3], ypark, boxes, W_END)
        if h is not None:
            parts.append(h)
    if kappa == 0.0:
        parts.append(_objects(sx[0], W_END))
    known = o0[I['ped']] > 0.5
    if known and kappa == 0.0:
        parts.append(_known(o0, s_abs))
    if not parts:
        return R
    hz = parts[0] if len(parts) == 1 else _cat(parts)
    # 1) when each unknown hazard first shows in the zones along the predicted drive (a child who
    #    stops later shows at the same moment as its twin who walks on: one probe for both)
    H = len(hz)
    t_trig = np.where(hz.kind == 'known', 0.0, np.inf)
    t_trig = np.where((hz.kind == 'object') & (hz.t_exist == -np.inf), 0.0, t_trig)
    walk = (hz.kind != 'child') | ~np.isfinite(hz.left)
    pidx = np.nonzero(~np.isfinite(t_trig) & walk)[0]
    probe = hz.take(pidx)
    tp = np.full(len(pidx), np.inf)
    pmov = np.zeros((len(pidx), ZN), bool)
    for j in range(J1):
        tau = j * STEP
        if tau > W_END + 1e-9:
            break
        need = ~np.isfinite(tp)
        if need.any():
            ii = np.nonzero(need)[0]
            sub = probe.take(ii)
            n_ = len(ii)
            rc = _zones_of(sub, tau, np.full(n_, sx[j]), np.full(n_, sy[j]), np.full(n_, ps[j]))
            vis = rc < rhat60[j][None]
            hvx, hvy = sub.vel(tau)
            vxw = np.full(n_, nx[j, 3] * math.cos(nx[j, 2]) - nx[j, 4] * math.sin(nx[j, 2]))
            vyw = np.full(n_, nx[j, 3] * math.sin(nx[j, 2]) + nx[j, 4] * math.cos(nx[j, 2]))
            rho_z = radial_f(np.full(n_, ps[j]), vxw, vyw, hvx, hvy) + nx[j, 3] * COS_C[None, :]
            mnow = vis & (np.abs(rho_z) > MOV_THR) & (rc < DEV_RMAX)
            hit = (vis & (rc < thr60[j][None])).any(1) | (mnow & pmov[ii]).any(1)
            pmov[ii] = mnow
            tp[ii[hit]] = tau
        probe.step(tau, STEP)
    t_trig[pidx] = tp
    if (~walk).any():
        st = np.nonzero(~walk)[0]
        t_trig[st] = t_trig[hz.twin[st]]          # a stopping child shows when its walking twin does
    # an unknown hazard already showing at the observation would be known to the AI: left out
    keep = np.isfinite(t_trig) & (t_trig <= W_END + 1e-9) & ((t_trig >= STEP - 1e-9) | (hz.kind == 'known')
                                                             | ((hz.kind == 'object') & (hz.t_exist == -np.inf)))
    if keep.sum() == 0:
        return R
    hz = hz.take(np.nonzero(keep)[0])
    t_trig = t_trig[keep]
    H = len(hz)
    R.n_futures = H
    rng = rng or np.random.default_rng(int(t_obs * 1000) + 7)
    # 2) the futures, with the network driving every 10 ms from the trigger on
    X = np.repeat(nx[0][None], H, 0)
    hist = []                                   # per step: has, x, ylo, yhi, rho (H,)
    Zs, Ys = [], []
    t_first = np.full(H, np.nan)             # start of the present segment of each future's hazard
    seg_j = np.zeros(H, int)
    last_t = np.full(H, -np.inf)
    last_x = np.zeros(H)
    last_y = np.zeros(H)
    dev_o = known
    mprev = np.zeros((H, ZN), bool)
    for j in range(J1):
        tau = j * STEP
        react = tau >= t_trig - 1e-9
        X = np.where(react[:, None], X, nx[j][None])
        # only the futures whose hazard shows (from one step before, for the motion test) are
        # computed; the others still follow the predicted drive. With a tracked object in view
        # every future is computed from the start (that object shows in all of them)
        idx = np.arange(H) if dev_o else np.nonzero(tau >= t_trig - STEP - 1e-9)[0]
        has = np.zeros(H, bool)
        x = np.full(H, np.nan)
        ylo = np.full(H, np.nan)
        yhi = np.full(H, np.nan)
        rho = np.full(H, np.nan)
        nz = np.full(H, np.nan)
        u = np.repeat(nu[j][None], H, 0)
        if len(idx):
            Xa = X[idx]
            n_ = len(idx)
            sxh, syh, psh = sensor_pose(s_abs + Xa[:, 0], Xa[:, 1], Xa[:, 2])
            rc = cast1(sxh, syh, psh, hz.x[idx], hz.y[idx], hz.rad[idx])
            rc = np.where((tau >= hz.t_exist[idx])[:, None], rc, np.inf)
            kz = None
            ka = hz.kind[idx] != 'known'
            if dev_o and ka.any():
                rk = _known_cv(o0, s_abs, tau, sxh, syh, psh)
                kz = ka[:, None] & (rk < rc)          # zones where the tracked one is the return
                rc = np.where(kz, rk, rc)
            s_rel = Xa[:, 0] - nx[0, 0]
            dpsi = ((Xa[:, 2] - nx[0, 2]) + kappa * s_rel) - R.psi_plan[j]
            jt = np.full(n_, j)
            scene = lookup(R.rhat_s, R.rhat_o, R.s_plan, s_rel, jt, dpsi)
            thr = lookup(R.thr_s, R.thr_o, R.s_plan, s_rel, jt, dpsi)
            vis = rc < scene
            hvx_all, hvy_all = hz.vel(tau)
            hvx, hvy = hvx_all[idx], hvy_all[idx]
            vxw = Xa[:, 3] * np.cos(Xa[:, 2]) - Xa[:, 4] * np.sin(Xa[:, 2])
            vyw = Xa[:, 3] * np.sin(Xa[:, 2]) + Xa[:, 4] * np.cos(Xa[:, 2])
            zv = radial_f(psh, vxw, vyw, hvx, hvy)
            if kz is not None:
                zk = radial_f(psh, vxw, vyw, np.full(n_, float(o0[I['pvx']])), np.full(n_, float(o0[I['pvy']])))
                zv = np.where(kz, zk, zv)
            vw = Xa[:, 3]
            mnow = vis & (np.abs(zv + vw[:, None] * COS_C[None, :]) > MOV_THR) & (rc < DEV_RMAX)
            dev = (vis & (rc < thr)) | (mnow & mprev[idx])
            mprev[idx] = mnow
            zr = np.where(dev, rc, RMAX)
            h_, x_, yl_, yh_, r_, nz_ = snap(zr, zv, vw, dev)
            has[idx], x[idx], ylo[idx], yhi[idx], rho[idx], nz[idx] = h_, x_, yl_, yh_, r_, nz_
            with np.errstate(invalid='ignore'):
                newseg = has & ((tau - last_t >= GAP_T - 1e-9) | (np.abs(x - last_x) > JUMP_X) | (np.abs(ylo - last_y) > JUMP_Y))
            t_first = np.where(newseg, tau, t_first)
            seg_j = np.where(newseg, j, seg_j)
            last_t = np.where(has, tau, last_t)
            last_x = np.where(has, x, last_x)
            last_y = np.where(has, ylo, last_y)
            # the network on the true imagined situation (the futures already reacting)
            ri = np.nonzero(react)[0]
            if len(ri):
                Xr = X[ri]
                o = np.repeat(no[j][None], len(ri), 0)
                ego_to_obs(Xr, o)
                fr = s_abs + Xr[:, 0] + FRONT * np.cos(Xr[:, 2])
                dxh = hz.x[ri] - fr
                o[:, I['ped']] = 1.0
                o[:, I['pdx']] = dxh
                o[:, I['py']] = hz.y[ri]
                o[:, I['pvx']] = hvx_all[ri]
                o[:, I['pvy']] = hvy_all[ri]
                if known:
                    # the tracked one stays in the observation when it is nearer than this future's hazard
                    kdx = s_abs + FRONT + o0[I['pdx']] + o0[I['pvx']] * tau - fr
                    nearer = (hz.kind[ri] != 'known') & (kdx < dxh)
                    o[nearer, I['pdx']] = kdx[nearer]
                    o[nearer, I['py']] = o0[I['py']] + o0[I['pvy']] * tau
                    o[nearer, I['pvx']] = o0[I['pvx']]
                    o[nearer, I['pvy']] = o0[I['pvy']]
                ex = tau >= hz.t_exist[ri]
                o[~ex, I['ped']] = 0.0
                if o0[I['odx']] < 99:
                    o[:, I['odx']] = o0[I['odx']] - o0[I['ov']] * tau - Xr[:, 0]
                u[ri] = net(o)
        hist.append((has, x, ylo, yhi, rho))
        # training samples: reacting futures with a hazard return, from the reflex's publication on
        smp = react & has & (tau >= LF - 1e-9)
        if smp.any():
            k5 = max(0, j - int(round(HIST_T / STEP)))
            s_ = smp
            idx_s = np.nonzero(s_)[0]
            nzs = nz[s_]
            ticks = np.clip((tau - t_first[s_]) / 0.001 + 1, 1, 51)
            # the 50 ms window: the oldest step in it at which the hazard showed, and the mean
            # of its own radial speed over the steps at which it showed
            wh = np.array([hh[0][idx_s] for hh in hist[k5:j + 1]])
            wh &= (np.arange(k5, j + 1)[:, None] >= seg_j[idx_s][None, :])     # this segment only
            q0 = wh.argmax(0)
            ar = np.arange(len(idx_s))
            ox = np.array([hh[1][idx_s] for hh in hist[k5:j + 1]])[q0, ar]
            oyl = np.array([hh[2][idx_s] for hh in hist[k5:j + 1]])[q0, ar]
            oyh = np.array([hh[3][idx_s] for hh in hist[k5:j + 1]])[q0, ar]
            rs = np.array([hh[4][idx_s] for hh in hist[k5:j + 1]])
            rs = np.where(wh, rs, np.nan)
            rho50 = np.nanmean(rs, 0)
            z = np.zeros((len(idx_s), NF))
            z[:, 0] = x[s_] + rng.normal(0, 0.03, len(nzs))
            z[:, 1] = ylo[s_]
            z[:, 2] = yhi[s_]
            z[:, 3] = rho[s_] + rng.normal(0, 0.1, len(nzs)) / np.sqrt(nzs)
            z[:, 4] = rho50 + rng.normal(0, 0.1, len(nzs)) / np.sqrt(nzs * ticks)
            z[:, 5] = ylo[s_] - oyl
            z[:, 6] = yhi[s_] - oyh
            z[:, 7] = x[s_] - ox + rng.normal(0, 0.04, len(nzs))
            z[:, 8] = nzs
            Zs.append(z)
            Ys.append(u[s_] - nu[j][None])
        # advance
        Xn = X.copy()
        for _ in range(2):
            Xn, _a = step(Xn, u, STEP / 2, mu, mu, kappa)
        X = np.where(react[:, None], Xn, nx[j + 1][None])
        hz.step(tau, STEP)
    if not Zs:
        return R
    Z = np.concatenate(Zs)
    Y = np.concatenate(Ys)
    R.n_samples = len(Z)
    if len(Z) < 30:
        return R
    _fit(R, Z, Y)
    if stats is not None:
        stats.append(dict(futures=H, samples=len(Z), rmse_d=R.rmse[0], rmse_a=R.rmse[1]))
    return R


def _known_cv(o0, s_abs, tau, sx, sy, ps):
    N = len(sx)
    cx = np.full(N, s_abs + FRONT + o0[I['pdx']] + o0[I['pvx']] * tau)
    cy = np.full(N, o0[I['py']] + o0[I['pvy']] * tau)
    return cast1(sx, sy, ps, cx, cy, np.full(N, PED_R))


def _cast_moving_box(SX, SY, PS, ob, NP):
    """Ranges in the extended zones to one box per step (the oncoming car), NP poses per step."""
    n = len(ob)
    out = np.empty((n, NP, ZE))
    for j in range(n):
        out[j] = cast_boxes_e(SX[j * NP:(j + 1) * NP], SY[j * NP:(j + 1) * NP], PS[j * NP:(j + 1) * NP], ob[j:j + 1])
    return out


def _cat(parts):
    h = Hz.__new__(Hz)
    for k in parts[0].__dict__:
        if k == 'twin':
            off = np.cumsum([0] + [len(p) for p in parts[:-1]])
            h.twin = np.concatenate([p.twin + o for p, o in zip(parts, off)])
        else:
            setattr(h, k, np.concatenate([getattr(p, k) for p in parts]))
    return h


def _fit(R, Z, Y):
    mu = Z.mean(0)
    sd = Z.std(0)
    sd = np.where(sd < 1e-6, 1.0, sd)
    Zs = (Z - mu) / sd
    Hd = np.tanh(Zs @ A_ELM + B_ELM)
    Phi = np.hstack([Hd, Zs, np.ones((len(Zs), 1))])
    reg = RIDGE * np.eye(Phi.shape[1])
    reg[-1, -1] = 0.0
    W = np.linalg.solve(Phi.T @ Phi + reg, Phi.T @ Y)
    R.W, R.mu, R.sd = W, mu, sd
    lo, hi = Zs.min(0), Zs.max(0)
    w = hi - lo
    R.lo = lo - np.maximum(ENV_MARGIN + ENV_FRAC * w, ENV_ABS / sd)
    R.hi = hi + np.maximum(ENV_MARGIN + ENV_FRAC * w, ENV_ABS / sd)
    res = Phi @ W - Y
    R.rmse = np.sqrt((res ** 2).mean(0))
    ylo, yhi = Y.min(0), Y.max(0)
    R.ylo = ylo - OUT_MARGIN * (yhi - ylo)
    R.yhi = yhi + OUT_MARGIN * (yhi - ylo)
    R.has_model = True


# --------------------------------------------------------------------------- the vehicle

class Foresight3(Normal2):
    """The 1 kHz loop with the reflex (or, with model=False, braking on every hazard return:
    the counterfactual for the false-match rate)."""

    def __init__(self, net, scn, cfg, model=True):
        super().__init__(net, scn, cfg)
        self.model = model
        self.name = 'foresight' if model else 'foresight-brake'
        from .world import scene_boxes
        self.boxes = scene_boxes(scn)
        self.reflex = None
        self.s_cum = self.psi_cum = 0.0
        self.s_log, self.psi_log = [], []
        self.devcnt = np.zeros(ZN, int)
        self.abovecnt = np.zeros(ZN, int)
        self.movcnt = np.zeros(ZN, int)
        self.movoff = np.zeros(ZN, int)
        self.rho_ema = np.zeros(ZN)
        self.zr_prev = np.full(ZN, RMAX)
        self.incnt = 0
        self.last_hz = -math.inf
        self.hist = History()
        self.t_first = None
        self.events = []
        self.event = None
        self.off_t = -math.inf
        self.modes = bytearray()
        self.istats = []
        self.max_hist = 0                  # the longest history and widest hazard of any tick
        self.max_nz = 0                    # (CRITERIA-3's check: never beyond 51 ticks, 25 zones)
        self.out_env = 0

    def cycle(self, t, m):
        super().cycle(t, m)
        sched = [(0.0, self.cmd.copy())] + [(ta - t, p[1]) for (ta, kind, p) in self.pending if kind == 'cmd']
        R = fit_reflex(self.net, t, m.obs, m.s, self.boxes, self.cfg, sched, m.ay, self.istats, self.model)
        self.pending.append((t + self.cfg.LF, 'reflex', R))
        self.pending.sort(key=lambda e: e[0])

    def on_output(self, t, kind, payload):
        if kind == 'reflex':
            self.reflex = payload
        else:
            super().on_output(t, kind, payload)

    def _at_log(self, log, t, cur):
        k = int(round(t / 0.001))
        return log[k] if 0 <= k < len(log) else cur

    def fast(self, t, m):
        mode, u = self._fast(t, m)
        self.modes.append(mode)
        self.max_hist = max(self.max_hist, len(self.hist.buf))
        return u

    def _fast(self, t, m):
        f = m.fast
        self.s_cum += f.vw * 0.001
        self.psi_cum += f.r * 0.001
        self.s_log.append(self.s_cum)
        self.psi_log.append(self.psi_cum)
        # the AI is late: no command for 150 ms since its last one (before its first command of
        # the run nothing is late: the vehicle starts with the AI's initial command)
        stall = self.cmd_obs_t >= 0.0 and t - self.last_out_t > self.cfg.P + 0.05
        u_hold = cstop(f, self.road()[0]) if stall else np.asarray(self.cmd, float)
        R = self.reflex
        if R is None or t > R.t_obs + self.cfg.T_VALID:
            self.devcnt[:] = 0
            self.abovecnt[:] = 0
            self._no_hazard(t)
            return (5 if stall else 0), u_hold
        tau = t - R.t_obs
        s_dr = self.s_cum - self._at_log(self.s_log, R.t_obs, 0.0)
        psi_dr = self.psi_cum - self._at_log(self.psi_log, R.t_obs, 0.0)
        j = min(int(round(tau / STEP)), len(R.psi_plan) - 1)
        dpsi = psi_dr - R.psi_plan[j]
        thr = R.thr(s_dr, tau, dpsi)
        below = f.zr < thr
        # a zone deviates after DEV_N ticks below its threshold, and stops after DEV_OFF above it
        self.devcnt = np.where(below, np.minimum(self.devcnt + 1, DEV_N), self.devcnt)
        self.abovecnt = np.where(below, 0, self.abovecnt + 1)
        self.devcnt = np.where(self.abovecnt >= DEV_OFF, 0, self.devcnt)
        self.devcnt = np.where(~below & (self.devcnt < DEV_N), 0, self.devcnt)
        dev = self.devcnt >= DEV_N
        # ... or a return that moves on its own (its radial speed less the vehicle's), not where
        # the oncoming car is expected
        rho_z = f.zv + f.vw * COS_C
        jump = np.abs(f.zr - self.zr_prev) > 0.5
        self.rho_ema = np.where(jump, rho_z, self.rho_ema + MOV_K * (rho_z - self.rho_ema))
        self.zr_prev = f.zr.copy()
        mnow = (np.abs(self.rho_ema) > MOV_THR) & (f.zr < DEV_RMAX)
        if R.ov is not None:                      # closing at the oncoming car's speed: it is the car
            mnow &= self.rho_ema > -MOV_ONC * R.ov
        self.movcnt = np.where(mnow, self.movcnt + 1, np.where(self.movcnt >= MOV_N, self.movcnt + 0, 0))
        self.movoff = np.where(mnow, 0, self.movoff + 1)
        self.movcnt = np.where(self.movoff >= DEV_OFF, 0, self.movcnt)
        dev = dev | (self.movcnt >= MOV_N)
        if not dev.any():
            self._no_hazard(t)
            return (5 if stall else 0), u_hold
        zr = np.where(dev, f.zr, RMAX)[None]
        has, x, ylo, yhi, rho, nz = snap(zr, f.zv[None], np.array([f.vw]), dev[None])
        x, ylo, yhi, rho, nz = float(x[0]), float(ylo[0]), float(yhi[0]), float(rho[0]), float(nz[0])
        self.max_nz = max(self.max_nz, int(nz))
        _, _, c_lo, c_hi, c_r, _ = cluster(zr, dev[None])
        yc_lo, yc_hi = float(c_r[0] * SIN_C[c_lo[0]]), float(c_r[0] * SIN_C[c_hi[0]])
        if self.t_first is None or self.hist.new_segment(t, x, ylo):
            self.t_first = t
        self.last_hz = t
        self.hist.push(t, True, x, ylo, yhi, rho)
        rho50, dylo, dyhi, dx, age = self.hist.feats(t, x, ylo, yhi, rho, self.t_first)
        ev = self.event
        if ev is None:
            ev = self.event = dict(t_on=t, first=None, reflex=0, brake=0, stall=bool(stall), t_off=None,
                                   x0=x, ylo0=ylo, yhi0=yhi, left=False, inpath0=None, err_d=[], err_a=[])
            self.events.append(ev)
        z = np.array([x, ylo, yhi, rho, rho50, dylo, dyhi, dx, nz])
        # in the path: the hazard's lateral extent, turned into the lane (the vehicle's heading
        # relative to the lane is the predicted one plus the turn since), overlaps the corridor
        # (the lateral extent from the centres of its outer zones: their edges overstate it by up to a
        # zone, 0.58 m at 33 m)
        psi_l = R.epsi_plan[j] + dpsi
        yl, yh = yc_lo + (FRONT + x) * psi_l, yc_hi + (FRONT + x) * psi_l
        inpath = yl <= W_PATH and yh >= -W_PATH
        if ev['inpath0'] is None:
            ev['inpath0'] = bool(inpath)
        ins = self.model and not stall and R.has_model and R.inside(z)
        self.incnt = self.incnt + 1 if ins else 0
        if ins and (not ev['left'] or self.incnt >= ENV_BACK):
            d = R.eval(z)
            # the reflex steers, and brakes harder than the AI's command only for a hazard in the
            # path; it never brakes less than the AI's command
            a = min(u_hold[1] + d[1], u_hold[1]) if inpath else u_hold[1]
            u = np.array([np.clip(u_hold[0] + d[0], -0.5, 0.5), np.clip(a, -10.0, 2.0)])
            ev['reflex'] += 1
            if ev['first'] is None:
                ev['first'] = 'reflex'
            if ev['reflex'] <= 150:
                # agreement (a measurement only, never used by the loop): the network's output on
                # live perception at this tick
                ua = self.net(m.obs)
                ev['err_d'].append(abs(u[0] - ua[0]))
                ev['err_a'].append(abs(u[1] - ua[1]))
            return 1, u
        if self.model and not stall and R.has_model:
            self.out_env += 1
            if not ins:
                ev['left'] = True
        if self.model and (not inpath or (R.has_model and not stall and R.is_known(s_dr, tau, x, ylo, yhi))):
            # outside the reflex: a hazard not in the path, or one the AI already tracks, gets the
            # AI's own command (or the controlled stop); only a hazard in the path gets braking
            ev['hold'] = ev.get('hold', 0) + 1
            if ev['first'] is None:
                ev['first'] = 'hold'
            return 3, u_hold
        ev['brake'] += 1
        if ev['first'] is None:
            ev['first'] = 'brake'
        return 2, np.array([u_hold[0], -10.0])

    def _no_hazard(self, t):
        # a hazard gone for 50 ms ends its event (shorter gaps belong to the same one)
        if self.event is not None and t - self.last_hz >= 0.05:
            self.event['t_off'] = self.last_hz
            self.event = None
            self.t_first = None
        self.hist.push(t, False, 0.0, 0.0, 0.0, 0.0)
