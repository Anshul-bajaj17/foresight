"""The simulated world at 1 kHz ("reality"): road, parked cars, pedestrians and other objects,
an oncoming car, low-friction patches, gusts, and the sensors the vehicles read.

Reality uses its own vehicle parameters (the scenario's model error) and its own object
behaviour (objects may stop, run at an angle, appear from places the AI does not imagine).
"""
import math
from collections import deque

import numpy as np

from .core import (ABSENT, CORNERS, FRONT, HALF_W, I, NO_ONC, NO_PARK, NOBS, REAR, ROAD_LEFT,
                   Params, ego_to_obs, step)
from .fast import RMAX, ZN, ZONE_LAT, cast_boxes, cast_circles, radial, sensor_pose

DT = 0.001
SENSOR_LAT = 5          # object detections are 5 ms old when they arrive
RANGE = 60.0
TRACK_E0 = 0.6          # m/s: initial velocity error of a new track (per axis, standard deviation)
TRACK_TAU = 0.04        # s: how fast that error decays


def track_sigma(age):
    """The tracker's own statement of its velocity uncertainty for a track of this age."""
    return TRACK_E0 * math.exp(-max(age, 0.0) / TRACK_TAU) + 0.1


def seg_hits_box(ax, ay, bx, by, x0, x1, y0, y1):
    """Liang-Barsky: does the segment a-b cross the box [x0,x1] x [y0,y1]?"""
    dx, dy = bx - ax, by - ay
    t0, t1 = 0.0, 1.0
    for p, q in ((-dx, ax - x0), (dx, x1 - ax), (-dy, ay - y0), (dy, y1 - ay)):
        if p == 0.0:
            if q < 0.0:
                return False
        else:
            t = q / p
            if p < 0.0:
                if t > t1:
                    return False
                t0 = max(t0, t)
            else:
                if t < t0:
                    return False
                t1 = min(t1, t)
    return True


def scene_boxes(scn):
    """What a range sensor can hit on a city street: the parked cars, and the building fronts
    behind the sidewalks (2.5 m behind the parked row on the right, 2.5 m beyond the road's left
    edge). Open roads (no parked cars) have none."""
    cars = scn.get('cars') or []
    if not cars:
        return np.zeros((0, 4))
    yin = scn['yin']
    x0, x1 = cars[0][0] - 20.0, cars[-1][1] + 20.0
    b = [[a, c, yin - 1.8, yin] for a, c in cars]
    b.append([x0, x1, yin - 1.8 - 3.0, yin - 1.8 - 2.5])
    b.append([x0, x1, ROAD_LEFT + 2.5, ROAD_LEFT + 3.0])
    return np.array(b)


class Obj:
    """A pedestrian, an animal, or a static object that appears (falling load)."""

    def __init__(self, oid, x, y, theta=0.0, vmax=0.0, acc=0.0, v0=0.0, trig_dx=None,
                 trig_t=None, travel=None, radius=0.25, appear=False):
        self.id, self.x, self.y, self.r = oid, x, y, radius
        self.ux, self.uy = math.sin(theta), math.cos(theta)   # theta from +y; >0 leans to +x
        self.vmax, self.acc, self.v0 = vmax, acc, v0
        self.trig_dx, self.trig_t, self.travel = trig_dx, trig_t, travel
        self.appear = appear            # does not exist before its trigger
        self.started, self.speed, self.gone = False, 0.0, 0.0
        self.t_start = None
        self.e0 = (0.0, 0.0)
        self.hist = deque(maxlen=SENSOR_LAT + 1)
        self.t_det = None               # first time the sensor reported it

    @property
    def exists(self):
        return self.started or not self.appear

    def update(self, t, ego_front, dt):
        if not self.started:
            go = (self.trig_t is not None and t >= self.trig_t) or \
                 (self.trig_dx is not None and ego_front >= self.x - self.trig_dx)
            if go:
                self.started, self.speed, self.t_start = True, self.v0, t
        if self.started and self.vmax > 0:
            if self.travel is not None and self.travel - self.gone <= self.speed ** 2 / 8.0:
                self.speed = max(self.speed - 4.0 * dt, 0.0)
            else:
                self.speed = min(self.speed + self.acc * dt, self.vmax)
            self.x += self.speed * self.ux * dt
            self.y += self.speed * self.uy * dt
            self.gone += self.speed * dt


class Meas:
    __slots__ = ('obs', 'ay', 's', 'ped_id', 'ped_tdet', 't', 'fast')


class Fast:
    """The fast signals of one tick (see fs/fast.py)."""
    __slots__ = ('zr', 'zv', 'vw', 'r', 'ay', 'delta')


class World:
    def __init__(self, scn):
        self.scn = scn
        self.p = Params(**scn.get('params', {}))
        self.kappa = scn.get('kappa', 0.0)
        self.mu_road = scn['mu']
        self.patch = scn.get('patch')
        self.vref = scn['vref']
        v = scn['vref']
        k = self.kappa
        self.x = np.array([0.0, 0.0, 0.0, v, 0.0, v * k, scn.get('delta0', 0.0), 0.0])
        self.yin = scn.get('yin')
        self.cars = [(a, b, self.yin - 1.8, self.yin) for a, b in scn.get('cars', [])]
        self.objs = [Obj(**o) for o in scn.get('objs', [])]
        onc = scn.get('onc')
        self.onc = dict(onc) if onc else None
        self.gust = scn.get('gust')
        self.rng = np.random.default_rng(scn['seed'] * 7919 + 13)
        self.t = 0.0
        self.ay = 0.0
        self.end = None                # (kind, t, impact speed)
        self.min_clear = 99.0
        self.max_ey = 0.0
        self.max_beta = 0.0
        self.t_onset = None            # physical onset of a patch or gust
        self.t_det = None              # first detection of the main object
        self.boxes = scene_boxes(scn)
        self.zhist = deque(maxlen=ZONE_LAT + 1)
        self.t_zone = None             # first tick the main object showed in a range zone

    # ---------------------------------------------------------------- truth
    def mu_at(self, s):
        pt = self.patch
        if pt and pt[0] <= s <= pt[0] + pt[1]:
            return pt[2]
        return self.mu_road

    def gust_at(self, t):
        g = self.gust
        if not g or t < g['t0'] or t > g['t0'] + g['dur']:
            return 0.0, 0.0
        ramp = min(1.0, (t - g['t0']) / g['rise'], (g['t0'] + g['dur'] - t) / g['rise'])
        return g['F'] * ramp, g['F'] * g['arm'] * ramp

    def front(self):
        return self.x[0] + FRONT * math.cos(self.x[2])

    def step(self, u):
        s = self.x[0]
        muf, mur = self.mu_at(s + self.p.lf), self.mu_at(s - self.p.lr)
        Fg, Mg = self.gust_at(self.t)
        if self.t_onset is None and (muf != self.mu_road or mur != self.mu_road or Fg != 0.0):
            self.t_onset = self.t
        self.x, ay = step(self.x, np.asarray(u, float), DT, muf, mur, self.kappa, Fg, Mg, self.p)
        self.ay = float(ay)
        self.t += DT
        fr = self.front()
        for o in self.objs:
            o.update(self.t, fr, DT)
        if self.onc:
            self.onc['front'] -= self.onc['v'] * DT
        self._check()

    def _corners(self):
        s, ey, ep = self.x[0], self.x[1], self.x[2]
        c, si = math.cos(ep), math.sin(ep)
        return [(s + bx * c - by * si, ey + bx * si + by * c) for bx, by in CORNERS]

    def _in_ego(self, px, py):
        s, ey, ep = self.x[0], self.x[1], self.x[2]
        c, si = math.cos(ep), math.sin(ep)
        dx, dy = px - s, py - ey
        bx, by = dx * c + dy * si, -dx * si + dy * c
        return -REAR <= bx <= FRONT and -HALF_W <= by <= HALF_W

    def _check(self):
        x = self.x
        v = float(x[3])
        self.max_ey = max(self.max_ey, abs(float(x[1])))
        beta = math.atan2(float(x[4]), max(v, 1.0))
        self.max_beta = max(self.max_beta, abs(beta))
        if self.end:
            return
        s, ey, ep = float(x[0]), float(x[1]), float(x[2])
        c, si = math.cos(ep), math.sin(ep)
        for k, o in enumerate(self.objs):
            if not o.exists:
                continue
            dx, dy = o.x - s, o.y - ey
            bx, by = dx * c + dy * si, -dx * si + dy * c
            ddx = max(-REAR - bx, bx - FRONT, 0.0)
            ddy = max(-HALF_W - by, by - HALF_W, 0.0)
            d = math.hypot(ddx, ddy) - o.r
            if k == 0:
                self.min_clear = min(self.min_clear, d)
            if d <= 0.0:
                self.end = ('object', self.t, v)
                return
        corners = self._corners()
        for (a, b, y0, y1) in self.cars:
            if a > s + 6 or b < s - 6:
                continue
            if any(a <= cx <= b and y0 <= cy <= y1 for cx, cy in corners) or \
               any(self._in_ego(px, py) for px in (a, b) for py in (y0, y1)):
                self.end = ('parked', self.t, v)
                return
        if self.onc:
            f = self.onc['front']
            box = (f, f + 4.5, 3.5 - 0.9, 3.5 + 0.9)
            if any(box[0] <= cx <= box[1] and box[2] <= cy <= box[3] for cx, cy in corners) or \
               any(self._in_ego(px, py) for px in box[:2] for py in box[2:]):
                self.end = ('oncoming', self.t, v + self.onc['v'])
                return
        ys = [cy for _, cy in corners]
        right_edge = self.yin if (self.cars and self.yin is not None) else NO_PARK
        if max(ys) > ROAD_LEFT or (not self.cars and min(ys) < right_edge):
            self.end = ('road', self.t, v)
            return
        if abs(beta) > 0.35 or abs(ep) > 0.6:
            self.end = ('spin', self.t, v)

    # ---------------------------------------------------------------- sensors
    def _visible(self, o, sx, sy):
        tx, ty = o.x, o.y + 0.7 * o.r * (1 if o.y < sy else -1)
        if tx - sx > RANGE or tx < sx - 1.0:
            return False
        lo, hi = min(sx, tx), max(sx, tx)
        for (a, b, y0, y1) in self.cars:
            if b < lo or a > hi:
                continue
            if seg_hits_box(sx, sy, tx, ty, a, b, y0, y1):
                return False
        return True

    def sense(self):
        rng, x = self.rng, self.x
        o = np.zeros(NOBS)
        ego_to_obs(x, o)
        o[[I['v'], I['vy'], I['r'], I['ey'], I['epsi'], I['delta'], I['a']]] += rng.normal(
            0.0, (0.05, 0.03, 0.003, 0.02, 0.003, 0.002, 0.1))
        o[I['kappa']], o[I['mu']], o[I['vref']] = self.kappa, self.mu_road, self.vref
        o[I['ypark']] = self.yin if self.cars else NO_PARK
        for k, v in ABSENT.items():
            o[I[k]] = v
        m = Meas()
        m.t, m.s, m.ped_id, m.ped_tdet = self.t, float(x[0]), None, None
        fr = self.front()
        sx, sy = fr, float(x[1]) + FRONT * math.sin(float(x[2]))
        best = None
        for ob in self.objs:
            if not ob.exists:
                ob.hist.append(None)
                continue
            vis = self._visible(ob, sx, sy)
            vx, vy = (ob.speed * ob.ux, ob.speed * ob.uy) if ob.started else (0.0, 0.0)
            ob.hist.append((vis, ob.x, ob.y, vx, vy))
            if len(ob.hist) <= SENSOR_LAT or ob.hist[0] is None or not ob.hist[0][0]:
                continue
            _, ox, oy, ovx, ovy = ob.hist[0]
            dx = ox - fr
            if dx < -(FRONT + REAR) or dx > RANGE:
                continue
            if ob.t_det is None:
                ob.t_det = self.t
                ob.e0 = rng.normal(0.0, TRACK_E0, 2)
                if ob is self.objs[0]:
                    self.t_det = self.t
            if best is None or dx < best[0]:
                best = (dx, ob, ox, oy, ovx, ovy)
        if best:
            # A tracker's output: position with small white noise; velocity with an error that
            # starts at e0 (drawn when the track is born) and decays as the track matures.
            dx, ob, ox, oy, ovx, ovy = best
            dec = math.exp(-(self.t - ob.t_det) / TRACK_TAU)
            o[I['ped']] = 1.0
            o[I['pdx']] = dx + rng.normal(0, 0.05)
            o[I['py']] = oy + rng.normal(0, 0.05)
            o[I['pvx']] = ovx + ob.e0[0] * dec + rng.normal(0, 0.1)
            o[I['pvy']] = ovy + ob.e0[1] * dec + rng.normal(0, 0.1)
            m.ped_id = ob.id
            m.ped_tdet = ob.t_det
        if self.onc:
            odx = self.onc['front'] - fr
            if -5.0 < odx < 100.0:
                o[I['odx']], o[I['ov']] = odx, self.onc['v'] + rng.normal(0, 0.2)
            else:
                o[I['odx']], o[I['ov']] = NO_ONC
        else:
            o[I['odx']], o[I['ov']] = NO_ONC
        m.obs = o
        m.ay = self.ay + rng.normal(0, 0.05)
        m.fast = self._fast(rng)
        return m

    def _zones(self):
        """Noise-free range and radial velocity per zone, and whether object 0 is the return."""
        x = self.x
        if self.kappa != 0.0 or (not self.cars and not self.objs and not self.onc):
            return np.full(ZN, RMAX), np.zeros(ZN), False
        sx, sy, ps = sensor_pose(float(x[0]), float(x[1]), float(x[2]))
        vxw = float(x[3]) * math.cos(ps) - float(x[4]) * math.sin(ps)
        vyw = float(x[3]) * math.sin(ps) + float(x[4]) * math.cos(ps)
        S, Y, P = np.array([sx]), np.array([sy]), np.array([ps])
        bx = self.boxes
        if len(bx):
            bx = bx[(bx[:, 0] < sx + RMAX + 5) & (bx[:, 1] > sx - 1)]
        onc = None
        if self.onc:
            f = self.onc['front']
            if sx - 6 < f < sx + RMAX + 5:
                onc = len(bx)
                bx = np.vstack([bx, [[f, f + 4.5, 3.5 - 0.9, 3.5 + 0.9]]]) if len(bx) else \
                    np.array([[f, f + 4.5, 3.5 - 0.9, 3.5 + 0.9]])
        rr, which = cast_boxes(S, Y, P, bx)
        rr, which = rr[0], which[0]
        zv = radial(P, np.array([vxw]), np.array([vyw]))[0]
        if onc is not None:
            zo = radial(P, np.array([vxw]), np.array([vyw]), -self.onc['v'], 0.0)[0]
            zv = np.where(which == onc, zo, zv)
        main = False
        live = [o for o in self.objs if o.exists]
        if live:
            cx = np.array([[o.x for o in live]])
            cy = np.array([[o.y for o in live]])
            cr = np.array([[o.r for o in live]])
            rc, ic = cast_circles(S, Y, P, cx, cy, cr)
            rc, ic = rc[0], ic[0]
            near = rc < rr
            if near.any():
                ovx = np.array([o.speed * o.ux if o.started else 0.0 for o in live])
                ovy = np.array([o.speed * o.uy if o.started else 0.0 for o in live])
                zc = radial(P, np.array([vxw]), np.array([vyw]), ovx[ic][None, :], ovy[ic][None, :])[0]
                rr = np.where(near, rc, rr)
                zv = np.where(near, zc, zv)
                main = bool(np.any(near & (ic == 0) & (live[0] is self.objs[0]) & (rc < RMAX)))
        zv = np.where(rr >= RMAX, 0.0, zv)
        return rr, zv, main

    def _fast(self, rng):
        rr, zv, main = self._zones()
        if main and self.t_zone is None:
            self.t_zone = self.t
        self.zhist.append((rr, zv))
        rr, zv = self.zhist[0]
        f = Fast()
        f.zr = np.where(rr >= RMAX, RMAX, rr + rng.normal(0, 0.03, ZN))
        f.zv = np.where(rr >= RMAX, 0.0, zv + rng.normal(0, 0.1, ZN))
        x = self.x
        f.vw = float(x[3]) + rng.normal(0, 0.02)
        f.r = float(x[5]) + rng.normal(0, 0.003)
        f.ay = self.ay + rng.normal(0, 0.05)
        f.delta = float(x[6]) + rng.normal(0, 0.002)
        return f
