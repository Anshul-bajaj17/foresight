"""Shared core of the Foresight feasibility experiment (host only, Python and NumPy).

The vehicle model, the observation the network sees, the teacher it is trained to imitate
(a sampling planner over closed-loop manoeuvres), and the network itself.

Everything is vectorised: the same functions run one vehicle at 1 kHz (arrays of shape (8,))
and thousands of planner roll-outs at once (arrays of shape (B, M, 8)).
"""
import numpy as np

G = 9.81
FRONT, REAR, HALF_W = 2.1, 2.4, 0.9          # centre of gravity to bumpers, half width (m)
CORNERS = ((FRONT, HALF_W), (FRONT, -HALF_W), (-REAR, HALF_W), (-REAR, -HALF_W))
LANE_HALF = 1.75                              # ego lane is |y| <= 1.75; oncoming lane centre 3.5
ONC_Y = 3.5
ROAD_LEFT = 5.25                              # left edge of the road
NO_PARK = -3.6                                # "no parked cars": right edge of the road
PED_R = 0.25                                  # pedestrian radius the AI assumes


class Params:
    """Vehicle parameters. Scenarios scale some of them to model the AI's model error."""

    def __init__(self, **kw):
        self.m, self.Iz, self.lf, self.lr, self.h = 1500.0, 2500.0, 1.2, 1.5, 0.55
        self.Cf, self.Cr = 90000.0, 110000.0  # cornering stiffness per axle (N/rad)
        self.tau_d, self.ddot_max, self.dmax = 0.05, 0.7, 0.5   # steering actuator
        self.tau_a, self.amin, self.amax = 0.08, -10.0, 2.0     # brake/drive actuator
        self.brake_front = 0.65
        for k, v in kw.items():
            setattr(self, k, v)
        self.L = self.lf + self.lr


NOM = Params()


def deriv(x, u, mu_f, mu_r, kappa, Fg, Mg, p=NOM, vfloor=1.0):
    """Dynamic bicycle model in road (Frenet) coordinates with saturating tyres, a friction
    circle, load transfer and first-order actuators.

    x: (..., 8) = s, ey, epsi, vx, vy, r, delta, a   (a: the actuator's longitudinal demand)
    u: (..., 2) = delta_cmd, a_cmd
    mu_f, mu_r: friction under the front and rear axle; kappa: road curvature (1/m, left +)
    Fg, Mg: side force (N, body frame) and yaw moment (N m) of a gust
    Returns dx/dt and the lateral acceleration an IMU would measure.
    """
    s, ey, ep, vx, vy, r, d, a = np.moveaxis(x, -1, 0)
    dcmd, acmd = np.moveaxis(u, -1, 0)
    dd = np.clip((np.clip(dcmd, -p.dmax, p.dmax) - d) / p.tau_d, -p.ddot_max, p.ddot_max)
    da = (np.clip(acmd, p.amin, p.amax) - a) / p.tau_a
    mu_avg = 0.5 * (mu_f + mu_r)
    a_lt = np.maximum(a, -mu_avg * G)
    Fzf = p.m * (G * p.lr - a_lt * p.h) / p.L
    Fzr = p.m * (G * p.lf + a_lt * p.h) / p.L
    Fx = p.m * a
    Fxf = np.where(Fx < 0, p.brake_front * Fx, Fx)
    Fxr = np.where(Fx < 0, (1 - p.brake_front) * Fx, 0.0)
    lim_f, lim_r = mu_f * Fzf, mu_r * Fzr
    Fxf = np.clip(Fxf, -0.98 * lim_f, 0.98 * lim_f)       # ABS keeps just under the peak
    Fxr = np.clip(Fxr, -0.98 * lim_r, 0.98 * lim_r)
    Fyf_max = np.sqrt(np.maximum(lim_f ** 2 - Fxf ** 2, (0.2 * lim_f) ** 2))
    Fyr_max = np.sqrt(np.maximum(lim_r ** 2 - Fxr ** 2, (0.2 * lim_r) ** 2))
    vxe = np.maximum(vx, vfloor)
    af = d - np.arctan2(vy + p.lf * r, vxe)
    ar = -np.arctan2(vy - p.lr * r, vxe)
    Fyf = Fyf_max * np.tanh(p.Cf * af / Fyf_max)
    Fyr = Fyr_max * np.tanh(p.Cr * ar / Fyr_max)
    cd, sd = np.cos(d), np.sin(d)
    Fxb = Fxf * cd - Fyf * sd + Fxr
    Fyb = Fxf * sd + Fyf * cd + Fyr + Fg
    dvx = Fxb / p.m + vy * r
    dvy = Fyb / p.m - vx * r
    dr = (p.lf * (Fxf * sd + Fyf * cd) - p.lr * Fyr + Mg) / p.Iz
    # below 2 m/s blend toward a kinematic model (slip angles mean little there)
    w = np.clip(vx - 1.0, 0.0, 1.0)
    rk = vx * np.tan(d) / p.L
    dvy = w * dvy + (1 - w) * (p.lr * rk - vy) / 0.05
    dr = w * dr + (1 - w) * (rk - r) / 0.05
    ce, se = np.cos(ep), np.sin(ep)
    ds = (vx * ce - vy * se) / (1 - kappa * ey)
    dey = vx * se + vy * ce
    dep = r - kappa * ds
    return np.stack([ds, dey, dep, dvx, dvy, dr, dd, da], -1), Fyb / p.m


def step(x, u, dt, mu_f, mu_r, kappa, Fg=0.0, Mg=0.0, p=NOM, vfloor=1.0):
    """One explicit Euler step; a vehicle that brakes to a standstill stays there."""
    dx, ay = deriv(x, u, mu_f, mu_r, kappa, Fg, Mg, p, vfloor)
    x = x + dt * dx
    stop = (x[..., 3] < 0.05) & (x[..., 7] <= 0)
    x[..., 3] = np.maximum(x[..., 3], 0.0)
    x[..., 4] = np.where(stop, 0.0, x[..., 4])
    x[..., 5] = np.where(stop, 0.0, x[..., 5])
    return x, ay


# --------------------------------------------------------------------------- observation

OBS = ('v', 'vy', 'r', 'ey', 'epsi', 'delta', 'a', 'kappa', 'mu', 'vref',
       'ped', 'pdx', 'py', 'pvx', 'pvy', 'ypark', 'odx', 'ov')
I = {k: i for i, k in enumerate(OBS)}
NOBS = len(OBS)
EGO = [I[k] for k in ('v', 'vy', 'r', 'ey', 'epsi', 'delta', 'a')]
ABSENT = {'ped': 0.0, 'pdx': 60.0, 'py': -3.0, 'pvx': 0.0, 'pvy': 0.0}
NO_ONC = (100.0, 0.0)

# fixed input normalisation of the network, chosen by hand
IN_OFF = np.array([12, 0, 0, 0, 0, 0, -2, 0, 0.7, 12, 0.5, 20, -1, 0, 0, -2.5, 50, 8.0])
IN_SCL = np.array([6, 1, 0.5, 1.5, 0.2, 0.2, 4, 0.01, 0.25, 6, 0.5, 15, 2, 1.5, 2, 0.7, 30, 6.0])


def ego_to_obs(x, o):
    """Write a vehicle state (..., 8) into the ego part of observations o (..., NOBS)."""
    o[..., I['v']] = x[..., 3]
    o[..., I['vy']] = x[..., 4]
    o[..., I['r']] = x[..., 5]
    o[..., I['ey']] = x[..., 1]
    o[..., I['epsi']] = x[..., 2]
    o[..., I['delta']] = x[..., 6]
    o[..., I['a']] = x[..., 7]
    return o


def obs_to_ego(o):
    """Vehicle state (s = 0) from observations."""
    x = np.zeros(o.shape[:-1] + (8,))
    x[..., 1] = o[..., I['ey']]
    x[..., 2] = o[..., I['epsi']]
    x[..., 3] = o[..., I['v']]
    x[..., 4] = o[..., I['vy']]
    x[..., 5] = o[..., I['r']]
    x[..., 6] = o[..., I['delta']]
    x[..., 7] = o[..., I['a']]
    return x


# --------------------------------------------------------------------------- teacher

def inner_law(x, kappa, mu, vref, y_t, a_mode, p=NOM):
    """Closed-loop manoeuvre: reach lateral offset y_t; longitudinal a_mode (nan = keep vref).

    Lateral: a look-ahead on the course (direction of travel, not heading) gives a desired yaw
    rate; the front lateral force that produces it is turned into a slip angle by inverting the
    tyre model, and the steering angle is the front axle's velocity direction plus that slip
    angle. When the rear slides, this counter-steers by itself.
    """
    s, ey, ep, vx, vy, r, d, a = np.moveaxis(x, -1, 0)
    vxe = np.maximum(vx, 2.0)
    beta = np.arctan2(vy, vxe)
    ec = ep + beta
    Ld = np.clip(0.6 * vxe + 4, 6, 22) / (1 + 0.4 * np.abs(y_t))
    ela = (y_t - ey) - Ld * np.sin(ec)
    kd = kappa + 2 * ela / Ld ** 2
    rmax = 0.85 * mu * G / vxe
    rd = np.clip(vxe * kd, -rmax, rmax)
    acmd = np.where(np.isnan(a_mode), np.clip(0.8 * (vref - vx), -3.0, 1.5), a_mode)
    a_lt = np.maximum(a, -mu * G)
    Fzf = p.m * (G * p.lr - a_lt * p.h) / p.L
    Fxf = p.brake_front * p.m * np.maximum(np.minimum(acmd, 0.0), -mu * G)
    Fyf_max = np.sqrt(np.maximum((0.95 * mu * Fzf) ** 2 - Fxf ** 2, (0.2 * mu * Fzf) ** 2))
    Fyf_des = (p.lr * p.m * vxe * rd + p.Iz * 8.0 * (rd - r)) / p.L
    ratio = np.clip(Fyf_des / Fyf_max, -0.95, 0.95)
    alpha = (Fyf_max / p.Cf) * np.arctanh(ratio)
    dcmd = np.clip(np.arctan2(vy + p.lf * r, vxe) + alpha, -p.dmax, p.dmax)
    return dcmd, acmd


MAN_Y = np.array([-0.5, 0.0, 0.6, 1.2, 1.8, 2.5, 3.5])
MAN_A = np.array([np.nan, -1.0, -2.5, -4.0, -6.0, -8.0, -10.0])
MY, MA = [m.ravel() for m in np.meshgrid(MAN_Y, MAN_A, indexing='ij')]


def plan(obs, H=2.5, dt=0.02, p=NOM):
    """The teacher. For each observation, roll out every manoeuvre (MY, MA) with the nominal
    model for H seconds, the pedestrian and the oncoming car at constant velocity, and return
    the first command of the cheapest one. obs: (B, NOBS). Returns (B, 2) and (B,) indices."""
    B, M = obs.shape[0], len(MY)
    o = np.repeat(obs[:, None, :], M, 1)
    x = obs_to_ego(o)
    kappa, mu, vref = o[..., I['kappa']], o[..., I['mu']], o[..., I['vref']]
    ped = o[..., I['ped']] > 0.5
    ps = o[..., I['pdx']] + FRONT
    py, pvx, pvy = o[..., I['py']], o[..., I['pvx']], o[..., I['pvy']]
    ypark = o[..., I['ypark']]
    has_park = ypark > NO_PARK + 0.1
    os_ = o[..., I['odx']] + FRONT
    ov = o[..., I['ov']]
    has_onc = o[..., I['odx']] < 99.0
    yt = np.broadcast_to(MY, (B, M))
    am = np.broadcast_to(MA, (B, M))
    cost = np.zeros((B, M))
    alive = np.ones((B, M), bool)
    first = None
    for k in range(int(round(H / dt))):
        t1 = (k + 1) * dt
        u = np.stack(inner_law(x, kappa, mu, vref, yt, am, p), -1)
        if k == 0:
            first = u
        x, _ = step(x, u, dt, mu, mu, kappa, p=p, vfloor=3.0)
        s, ey, ep, vx, vy = x[..., 0], x[..., 1], x[..., 2], x[..., 3], x[..., 4]
        a = x[..., 7]
        ce, se = np.cos(ep), np.sin(ep)
        cs = [s + bx * ce - by * se for bx, by in CORNERS]
        cy = [ey + bx * se + by * ce for bx, by in CORNERS]
        smin, smax = np.minimum.reduce(cs), np.maximum.reduce(cs)
        ymin, ymax = np.minimum.reduce(cy), np.maximum.reduce(cy)
        # pedestrian: distance from the circle to the vehicle's rectangle
        dxw, dyw = ps + pvx * t1 - s, py + pvy * t1 - ey
        bx, by = dxw * ce + dyw * se, -dxw * se + dyw * ce
        ddx = np.maximum(np.maximum(-REAR - bx, bx - FRONT), 0.0)
        ddy = np.maximum(np.maximum(-HALF_W - by, by - HALF_W), 0.0)
        dped = np.where(ped, np.hypot(ddx, ddy) - PED_R, 99.0)
        of = os_ - ov * t1
        col = ((dped <= 0) | (has_park & (ymin < ypark))
               | (has_onc & (ymax > ONC_Y - HALF_W) & (smax > of) & (smin < of + 4.5))
               | (ymax > ROAD_LEFT) | (~has_park & (ymin < NO_PARK)))
        hit = alive & col
        cost += np.where(hit, 1000.0 + 150.0 * vx, 0.0)
        alive &= ~col
        c = (300 * np.maximum(0, 0.5 - dped)
             + np.where(has_park, 200 * np.maximum(0, 0.3 - (ymin - ypark)), 0.0)
             + 3 * np.maximum(0, ymax - LANE_HALF)
             + 0.4 * ey ** 2 + 2 * ((vx - vref) / np.maximum(vref, 1.0)) ** 2 + 0.08 * a ** 2
             + 100 * np.maximum(0, np.abs(np.arctan2(vy, np.maximum(vx, 3.0))) - 0.1))
        cost += np.where(alive, c * dt, 0.0)
    best = cost.argmin(1)
    return first[np.arange(B), best], best


def plan_chunked(obs, chunk=400):
    out = np.zeros((len(obs), 2))
    for i in range(0, len(obs), chunk):
        out[i:i + chunk] = plan(obs[i:i + chunk])[0]
    return out


# --------------------------------------------------------------------------- network

class Net:
    """The AI: a small multilayer perceptron, observation -> (delta_cmd, a_cmd).
    delta_cmd = 0.5 tanh(z0) rad, a_cmd = 6 tanh(z1) - 4 m/s^2."""

    def __init__(self, hidden=(96, 96), seed=0):
        rng = np.random.default_rng(seed)
        sizes = (NOBS,) + tuple(hidden) + (2,)
        self.W = [rng.normal(0, 1 / np.sqrt(a), (b, a)) for a, b in zip(sizes[:-1], sizes[1:])]
        self.b = [np.zeros(b) for b in sizes[1:]]

    def _fwd(self, X):
        hs = [(X - IN_OFF) / IN_SCL]
        for k in range(len(self.W) - 1):
            hs.append(np.tanh(hs[-1] @ self.W[k].T + self.b[k]))
        return hs, hs[-1] @ self.W[-1].T + self.b[-1]

    @staticmethod
    def _out(z):
        t = np.tanh(z)
        return np.stack([0.5 * t[..., 0], 6.0 * t[..., 1] - 4.0], -1), t

    def __call__(self, X):
        X = np.asarray(X, float)
        one = X.ndim == 1
        u = self._out(self._fwd(np.atleast_2d(X))[1])[0]
        return u[0] if one else u

    def jac(self, X):
        """Outputs (B, 2) and their Jacobian (B, 2, NOBS) with respect to the observation."""
        hs, z = self._fwd(np.atleast_2d(np.asarray(X, float)))
        u, t = self._out(z)
        g = np.stack([0.5 * (1 - t[:, 0] ** 2), 6.0 * (1 - t[:, 1] ** 2)], -1)
        J = g[:, :, None] * self.W[-1][None]
        for k in range(len(self.W) - 2, -1, -1):
            J = (J * (1 - hs[k + 1] ** 2)[:, None, :]) @ self.W[k]
        return u, J / IN_SCL

    def macs(self):
        """Multiply-adds of one evaluation, and of one evaluation with its Jacobian."""
        fwd = sum(W.size for W in self.W)
        jac = sum(2 * W.shape[0] * W.shape[1] for W in self.W[:-1]) + 2 * self.W[-1].shape[1]
        return fwd, fwd + jac

    def train(self, X, Y, epochs=40, batch=256, lr=2e-3, seed=0, log=None):
        rng = np.random.default_rng(seed)
        params = self.W + self.b
        mom = [np.zeros_like(q) for q in params]
        var = [np.zeros_like(q) for q in params]
        wsc = np.array([1 / 0.04, 1 / 0.8])   # errors in units of 0.04 rad and 0.8 m/s^2
        n, ts = len(X), 0
        for ep in range(epochs):
            perm = rng.permutation(n)
            lr_ep = lr * 0.5 * (1 + np.cos(np.pi * ep / epochs))
            tot = 0.0
            for i in range(0, n, batch):
                idx = perm[i:i + batch]
                hs, z = self._fwd(X[idx])
                u, t = self._out(z)
                err = (u - Y[idx]) * wsc
                tot += float((err ** 2).sum())
                g = 2 * err * wsc / len(idx)
                g = g * np.stack([0.5 * (1 - t[:, 0] ** 2), 6.0 * (1 - t[:, 1] ** 2)], -1)
                gW, gb = [None] * len(self.W), [None] * len(self.b)
                for k in range(len(self.W) - 1, -1, -1):
                    gW[k] = g.T @ hs[k]
                    gb[k] = g.sum(0)
                    if k > 0:
                        g = (g @ self.W[k]) * (1 - hs[k] ** 2)
                ts += 1
                for q, gr, m_, v_ in zip(params, gW + gb, mom, var):
                    m_ *= 0.9
                    m_ += 0.1 * gr
                    v_ *= 0.999
                    v_ += 0.001 * gr ** 2
                    q -= lr_ep * (m_ / (1 - 0.9 ** ts)) / (np.sqrt(v_ / (1 - 0.999 ** ts)) + 1e-8)
            if log:
                log(ep, tot / n)

    def save(self, path):
        np.savez(path, **{f'W{k}': W for k, W in enumerate(self.W)},
                 **{f'b{k}': b for k, b in enumerate(self.b)})

    @classmethod
    def load(cls, path):
        d = np.load(path)
        n = len([k for k in d.files if k.startswith('W')])
        net = cls.__new__(cls)
        net.W = [d[f'W{k}'] for k in range(n)]
        net.b = [d[f'b{k}'] for k in range(n)]
        return net
