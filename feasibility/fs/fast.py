"""Fast signals (the brief's addendum 2): what the 1 kHz loop may read, and the geometry shared
by the simulator (reality) and the AI (what it expects to read).

The 1 kHz loop reads, every tick (1 ms):
    zr[60], zv[60]  range (m) and radial velocity (m/s, negative = closing) of the nearest return
                    in each of 60 zones of 1 degree from -30 to +30 degrees, sensor at the front
                    bumper, maximum range 40 m (40 = no return); 2 ms old; noise 0.03 m, 0.1 m/s
    vw              wheel speed (m/s); noise 0.02 m/s
    r, ay           IMU yaw rate (rad/s) and lateral acceleration (m/s^2); noise 0.003, 0.05
    delta           measured steering angle (rad); noise 0.002
It does not read the network, object tracks, lane position or side-slip.
"""
import numpy as np

from .core import FRONT, G, NOM

ZN = 60
Z_EDGES = np.radians(np.linspace(-30.0, 30.0, ZN + 1))
Z_CEN = 0.5 * (Z_EDGES[:-1] + Z_EDGES[1:])
RAYS = np.concatenate([Z_CEN - np.radians(0.25), Z_CEN + np.radians(0.25)])   # two per zone
RMAX = 40.0
ZONE_LAT = 2                 # ticks of sensor latency
K_US = 0.0032                # understeer gradient of the nominal model (rad per m/s^2)


def sensor_pose(s, ey, epsi):
    """Front-bumper sensor position and heading in road coordinates (straight road)."""
    return s + FRONT * np.cos(epsi), ey + FRONT * np.sin(epsi), epsi


def cast_boxes(sx, sy, psi, boxes):
    """Ranges per zone to axis-aligned boxes. sx, sy, psi: (T,); boxes: (B, 4) x0 x1 y0 y1.
    Returns (T, ZN) range (RMAX if nothing) and (T, ZN) index of the box hit (-1 if none)."""
    T = len(sx)
    if len(boxes) == 0:
        return np.full((T, ZN), RMAX), np.full((T, ZN), -1)
    th = psi[:, None] + RAYS[None, :]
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
    d = np.where(hit, np.maximum(tmin, 0.0), np.inf)
    dmin = d.min(-1)
    arg = d.argmin(-1)
    a, b2 = dmin[:, :ZN], dmin[:, ZN:]
    rng = np.minimum(a, b2)
    which = np.where(a <= b2, arg[:, :ZN], arg[:, ZN:])
    which = np.where(np.isfinite(rng) & (rng < RMAX), which, -1)
    return np.minimum(rng, RMAX), which


def cast_circles(sx, sy, psi, cx, cy, cr):
    """Ranges per zone to circles. sx, sy, psi: (T,); cx, cy, cr: (T, K).
    Returns (T, ZN) range (inf if none) and (T, ZN) index of the circle."""
    dx = cx - sx[:, None]
    dy = cy - sy[:, None]
    d = np.hypot(dx, dy)
    beta = np.arctan2(dy, dx) - psi[:, None]
    alpha = np.arcsin(np.clip(cr / np.maximum(d, 1e-6), 0.0, 1.0))
    cov = (Z_EDGES[None, None, :-1] < (beta + alpha)[..., None]) & \
          (Z_EDGES[None, None, 1:] > (beta - alpha)[..., None]) & (dx[..., None] > 0)
    rng = np.where(cov, (d - cr)[..., None], np.inf)
    return rng.min(1), rng.argmin(1)


def radial(psi, vx_w, vy_w, ox_w=0.0, oy_w=0.0):
    """Radial velocity seen in each zone of a return moving at (ox, oy) from an ego moving at
    (vx, vy), all in road coordinates; shapes broadcast to (T, ZN)."""
    th = psi[:, None] + Z_CEN[None, :]
    return (ox_w - vx_w[:, None]) * np.cos(th) + (oy_w - vy_w[:, None]) * np.sin(th)


def own_radial(zv, vw, psi_rel=0.0):
    """The return's own radial speed: measured radial velocity plus the ego's closing speed."""
    return zv + vw * np.cos(Z_CEN + psi_rel)


def steady_yaw(v, delta, p=NOM):
    """Steady-state yaw rate of the nominal model for a steering angle (the brake rule's model)."""
    return v * delta / (p.L + K_US * v * v)


class YawCheck:
    """The brake rule's loss-of-grip test from fast signals only: yaw rate against the
    steady-state yaw rate of the measured steering, through a 0.15 s lag."""

    def __init__(self, thr=0.12, n=5):
        self.ref, self.bias, self.thr, self.n, self.count = None, 0.0, thr, n, 0

    def update(self, vw, delta, r, dt=0.001):
        rs = steady_yaw(vw, delta)
        self.ref = rs if self.ref is None else self.ref + dt * (rs - self.ref) / 0.15
        e = r - self.ref
        self.bias += dt * (e - self.bias) / 1.0          # the model's slow error, removed
        self.count = self.count + 1 if abs(e - self.bias) > self.thr else 0
        return self.count >= self.n
