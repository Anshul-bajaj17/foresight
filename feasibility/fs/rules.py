"""The time-to-collision brake rules (v2), from fast signals only.

The rules of the second design (brake-latch, brake-hand, fs/foresight2.py) already brake on a
time to collision from range and range rate, but only for a return inside a corridor straight
ahead of the vehicle now. These rules differ in two ways.

The lane, not the heading. The corridor runs along the lane at the vehicle's present lateral
position, not along its heading: in development (benign class) the straight corridor put the
parked row ahead inside it whenever the AI steered back into its lane after giving a pedestrian
room (heading 0.02 to 0.09 rad to the right), and 73 of 200 benign scenarios ended with full
braking for parked cars. The heading relative to the lane and the lateral position come from the
AI's last observation (its state estimate, as the old rules take the road's friction from it),
carried forward to the present tick with the IMU's yaw rate and the wheel speed.

Lateral motion (brake-ttc, brake-ttc-hand). A zone's radial velocity cannot separate a return's
sideways motion from its motion along the road (an oncoming car would look like a child running
toward the path), so the rule tracks each return's inner edge (the edge nearer the vehicle's path)
across the 1-degree zones. The moment an edge crosses from one zone into the next it is exactly on
the boundary between them, at a known bearing and range: those crossings are exact positions, and
the slope (in the lane frame) through the crossings of the last 300 ms is the return's lateral
speed. A parked car's corner crosses zones too as the vehicle approaches (parallax), always at the
same lateral position, so it gets no speed. Until a return has two crossings in the same
direction at least 40 ms apart its speed is unknown and only its present position counts.

Trigger: some return is in the corridor (half width + 0.3 m) now, or (with lateral motion) its
predicted lateral position (inner edge plus lateral speed times the time to collision, over a
0.2 s window either side) overlaps it, with a time to collision (range over closing speed) within
the stopping time plus 0.5 s; for 3 ticks. Release: brake-ttc brakes while the trigger holds and
0.3 s after, or until standstill; brake-ttc-hand and brake-lane brake until the AI's first command
made after the trigger arrives, then the AI drives (disarmed for 1 s). brake-lane is brake-ttc-hand
without the lateral motion: the old rule in the lane frame.
"""
import math

import numpy as np

from .core import FRONT, G, HALF_W, I
from .fast import RMAX, Z_CEN, Z_EDGES, ZN
from .foresight2 import Normal2

W_PATH = HALF_W + 0.3
SEG_DR = 0.8            # m: neighbouring zones whose ranges differ less belong to one return
SEG_DY = 0.15           # m: ... or whose lateral positions differ less (a face at a grazing angle)
GATE_X, GATE_Y = 1.5, 0.8
X_MAX = 35.5            # m: returns farther than this are ignored
HIST = 0.3              # s: crossings used for the lateral speed
VLAT_MAX = 4.0
VLAT_MIN = 0.3          # m/s: slower counts as standing
WIN = 0.2               # s: the predicted position is checked this long either side of the TTC
N_TICKS = 3
SIN_E, COS_E = np.sin(Z_EDGES), np.cos(Z_EDGES)
COS_C, SIN_C = np.cos(Z_CEN), np.sin(Z_CEN)


def segments(zr):
    """Runs of neighbouring zones with a return (closer than X_MAX) on the same surface: ranges
    within SEG_DR, or lateral positions within SEG_DY (a face seen at a grazing angle)."""
    ret = zr < X_MAX
    y = zr * SIN_C
    out = []
    i = 0
    while i < ZN:
        if not ret[i]:
            i += 1
            continue
        j = i
        while j + 1 < ZN and ret[j + 1] and (abs(zr[j + 1] - zr[j]) < SEG_DR or abs(y[j + 1] - y[j]) < SEG_DY):
            j += 1
        out.append((i, j))
        i = j + 1
    return out


class Track:
    __slots__ = ('x', 'y', 'side', 'edge', 'cross', 'i0', 'i1', 'far')


class SegTracker:
    """Returns as segments of zones, followed from tick to tick by their inner edge (the edge
    nearer the vehicle's path); lateral speed from that edge's zone crossings."""

    def __init__(self):
        self.tracks = []

    def update(self, t, f, psi=0.0, ey=0.0):
        """psi, ey: the vehicle's heading relative to the lane and lateral position in it (the
        crossings are stored as lateral positions in the lane)."""
        zr = f.zr
        y0 = ey + FRONT * math.sin(psi)
        new = []
        used = set()
        for (i0, i1) in segments(zr):
            if i1 < ZN // 2:                 # right of the path: the inner edge is the upper one
                side, edge = -1, i1
                ye = zr[i1] * SIN_E[i1 + 1]
            elif i0 >= ZN // 2:              # left of it: the lower edge
                side, edge = 1, i0
                ye = zr[i0] * SIN_E[i0]
            else:                            # across the middle: in the path now
                side, edge, ye = 0, -1, 0.0
            xe = zr[edge] * COS_C[edge] if side else float(zr[i0:i1 + 1].min())
            best, bd = None, None
            for n, tr in enumerate(self.tracks):
                if n in used or tr.side != side:
                    continue
                dx, dy = abs(tr.x - xe), abs(tr.y - ye)
                if dx < GATE_X + 0.02 * xe and dy < GATE_Y and (bd is None or dx + dy < bd):
                    best, bd = n, dx + dy
            if best is not None:
                tr = self.tracks[best]
                used.add(best)
                if side != 0 and abs(edge - tr.edge) == 1:
                    # the inner edge crossed the boundary between its old and new zone: at this
                    # moment it is on that boundary, an exact lateral position
                    b = max(edge, tr.edge)
                    tr.cross.append((t, float(y0 + zr[edge] * math.sin(Z_EDGES[b] + psi)), edge - tr.edge))
                    tr.cross = [c for c in tr.cross if t - c[0] <= HIST]
            else:
                tr = Track()
                tr.cross = []
            tr.x, tr.y, tr.side, tr.edge, tr.i0, tr.i1 = float(xe), float(ye), side, edge, i0, i1
            tr.far = bool(side != 0 and zr[edge] > X_MAX - 1.5)     # the edge is the range limit
            new.append(tr)
        self.tracks = new
        return new

    @staticmethod
    def vlat(tr, t):
        """Lateral speed in the lane (m/s, + = to the left) from the last two or more zone
        crossings of the inner edge in the same direction, at least 40 ms apart; None if unknown."""
        if tr.far or tr.side == 0:
            return None
        c = [p for p in tr.cross if t - p[0] <= HIST]
        if len(c) < 2:
            return None
        d = c[-1][2]
        k = len(c) - 1
        while k > 0 and c[k - 1][2] == d:
            k -= 1
        c = c[k:]
        if len(c) < 2 or c[-1][0] - c[0][0] < 0.04:
            return None
        sl = (c[-1][1] - c[0][1]) / (c[-1][0] - c[0][0])
        if abs(sl) < VLAT_MIN:
            return 0.0
        return float(np.clip(sl, -VLAT_MAX, VLAT_MAX))


def ttc_trigger(trk, t, f, mu, psi=0.0, predict=True):
    """Does a return threaten the vehicle's path within the stopping time + 0.5 s? The path runs
    along the lane at the vehicle's present lateral position (psi: heading relative to the lane).
    Each zone is checked: in the corridor now, or (predict) for a return whose lateral speed is
    known, predicted to be in it around the time the vehicle reaches it."""
    v = max(f.vw, 0.0)
    t_stop = v / (0.9 * mu * G) + 0.5
    zr, zv = f.zr, f.zv
    yf = FRONT * math.sin(psi)
    for tr in trk.tracks:
        vl = None
        got = False
        for i in range(tr.i0, tr.i1 + 1):
            close = -zv[i]
            if close <= 0.3:
                continue
            th = Z_CEN[i] + psi
            if zr[i] * math.cos(th) <= 0.0:
                continue
            ttc = zr[i] / close
            if ttc > t_stop:
                continue
            y = yf + zr[i] * math.sin(th)
            if abs(y) <= W_PATH:
                return True
            if not predict:
                continue
            if not got:
                vl, got = SegTracker.vlat(tr, t), True
            if vl:
                y1, y2 = y + vl * max(ttc - WIN, 0.0), y + vl * (ttc + WIN)
                if min(y1, y2) <= W_PATH and max(y1, y2) >= -W_PATH:
                    return True
    return False


class BrakeTTC(Normal2):
    def __init__(self, net, scn, cfg, variant='ttc'):
        super().__init__(net, scn, cfg)
        self.variant = variant
        self.name = 'brake-' + variant
        self.predict = variant != 'lane'
        self.hand = variant in ('ttc-hand', 'lane')
        self.trk = SegTracker()
        self.cnt = 0
        self.t_trig, self.t_last, self.disarm = None, -1.0, -1.0
        self.yaw = 0.0                     # integrated yaw rate, wheel-speed travel and its
        self.dist = 0.0                    # components along the integrated heading
        self.C = self.S = 0.0
        self.log_yaw, self.log_dist, self.log_C, self.log_S = [], [], [], []

    def lane_pose(self):
        """Heading relative to the lane and lateral position: the AI's last observation, carried
        forward with the yaw rate and the wheel speed."""
        if self.cmd_meas is None:
            return 0.0, 0.0
        o = self.cmd_meas.obs
        k = min(max(int(round(self.cmd_obs_t / 0.001)), 0), len(self.log_yaw) - 1)
        kappa = float(o[I['kappa']])
        dy = self.yaw - self.log_yaw[k]
        ds = self.dist - self.log_dist[k]
        psi = float(o[I['epsi']]) + dy - kappa * ds
        a = float(o[I['epsi']]) - self.log_yaw[k]
        dC, dS = self.C - self.log_C[k], self.S - self.log_S[k]
        ey = float(o[I['ey']]) + math.cos(a) * dS + math.sin(a) * dC
        return psi, ey

    def fast(self, t, m):
        u = np.array(super().fast(t, m), float)
        f = m.fast
        self.yaw += f.r * 0.001
        self.dist += f.vw * 0.001
        self.C += f.vw * math.cos(self.yaw) * 0.001
        self.S += f.vw * math.sin(self.yaw) * 0.001
        self.log_yaw.append(self.yaw)
        self.log_dist.append(self.dist)
        self.log_C.append(self.C)
        self.log_S.append(self.S)
        psi, ey = self.lane_pose()
        self.trk.update(t, f, psi, ey)
        hit = ttc_trigger(self.trk, t, f, self.road()[1], psi, self.predict)
        self.cnt = self.cnt + 1 if hit else 0
        trig = self.cnt >= N_TICKS
        if trig:
            self.t_last = t
        if trig and self.t_trig is None and t >= self.disarm:
            self.t_trig = t
            self.log.setdefault('trig', t)
        if self.t_trig is not None:
            if self.hand and self.cmd_obs_t >= self.t_trig:
                self.t_trig, self.disarm = None, t + 1.0
            elif not self.hand and (f.vw < 0.1 or t - self.t_last > 0.3):
                self.t_trig = None
            else:
                u[1] = -10.0
        return u
