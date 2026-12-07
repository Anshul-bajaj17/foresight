"""Recorded traces of the Python reference for the host tests H3, H4, H5 and H10 (PLAN.md 9.1); called by
tools/record_inputs.py, which checks the environment and the frozen design first. The files go to
build/data/ (not in the repository: 22 files, 224 MB; README.md says where to get them).

    H3  h3_vehicle.bin   10,000 rows of the vehicle model, from the world, the AI's predicted drive and its
                         futures: x[8] u[2] mu_f mu_r kappa Fg Mg vfloor dt p[15] -> deriv dx[8] ay, step x[8]
    H4  h4_world.txt     five runs of the world: per tick the applied command, and every 5th tick and the
        h4_<cls>_<seed>.bin   last one what the sensors returned (see cmd_world)
        h4_scenarios.txt the five scenarios (as tools/export_scenarios.py writes them)
    H5  h5_net.bin       10,000 rows of the network: observation[18] -> command[2]
    H10 h10_rules.txt    the brake rules' trigger and release ticks, brake-lane and brake-ttc-hand, on the
                         child, object, benign and ooc scenarios of the equivalence set (closed loop)
    H6  h6_reflex.bin    every cycle of foresight's AI in eight closed-loop runs (REFLEX_RUNS): its inputs, the
    to  h6_scenarios.txt predicted drive, the street's and the oncoming car's thresholds, the tracked object's
    H9  h9_*.bin,        prediction, the counts of futures and samples, and for every 4th cycle the samples
        h9_events.txt,   and the fit in full (H6, H7, H8); and every tick of foresight's loop in those runs:
        h9_runs.txt      the fast signals, what was released to the loop, its mode and command (H9)
"""
import multiprocessing as mp
import os
import sys

import numpy as np

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, 'feasibility'))

PARAM_KEYS = ('m', 'Iz', 'lf', 'lr', 'h', 'Cf', 'Cr', 'tau_d', 'ddot_max', 'dmax', 'tau_a', 'amin', 'amax',
              'brake_front', 'L')
TRACE_RUNS = (('child', 3000013, 'brake-ttc-hand'), ('object', 3010001, 'brake-ttc-hand'),
              ('slip', 3020000, 'normal'), ('gust', 3030000, 'normal'), ('kill', 3050000, 'normal'))
MODEL_RUNS = (('child', 3000002), ('object', 3010001), ('slip', 3020000), ('gust', 3030000), ('kill', 3050000),
              ('benign', 3060003))
N_ROWS = 10_000
SAMPLE_EVERY = 5


def _setup():
    from fs import core, drivers, scenarios, world  # noqa: F401
    net = core.Net.load(os.path.join(ROOT, 'feasibility', 'net.npz'))
    return net


def _cfg(scn):
    from fs.drivers import Cfg
    cfg = Cfg(L=0.1, LF=0.1)
    cfg.stall_slots = scn.get('kill') is not None          # as fs/run.py sets it
    return cfg


def _drive(scn, kind, net, each_tick=None):
    """fs/run.py's loop, with a hook at every tick."""
    from fs import foresight2
    from fs.world import DT, World
    w = World(scn)
    d = foresight2.make2(kind, net, scn, _cfg(scn))
    n = int(round(scn['T'] / DT))
    k = 0
    for k in range(n):
        t = k * DT
        m = w.sense()
        u = d.tick(t, m)
        if each_tick:
            each_tick(k, t, w, m, u, d)
        w.step(u)
        if w.end:
            break
    return w, d, k + 1


# ------------------------------------------------------------------ H3 and H5: the model and the network

class Reservoir:
    """Keeps a uniform sample of at most `cap` rows per category (fixed generator)."""

    def __init__(self, cap, seed):
        self.cap, self.rng, self.rows, self.seen = cap, np.random.default_rng(seed), {}, {}

    def add(self, cat, row):
        r, n = self.rows.setdefault(cat, []), self.seen.get(cat, 0)
        if len(r) < self.cap:
            r.append(row)
        else:
            j = int(self.rng.integers(n + 1))
            if j < self.cap:
                r[j] = row
        self.seen[cat] = n + 1


def _pick(n, rng):
    """Rows of one call to keep: all of a small call, two random ones of a batch (the futures step
    thousands of rows at a time; keeping them all would take hours)."""
    return range(n) if n <= 2 else rng.choice(n, size=2, replace=False)


def _model_worker(job):
    cls, seed = job
    net = _setup()
    from fs import core, foresight2, reflex, scenarios, world
    res_v = Reservoir(1200, seed)
    res_n = Reservoir(2400, seed + 1)
    orig_step, orig_deriv, orig_call = core.step, core.deriv, core.Net.__call__

    def wrap(cat):
        def step(x, u, dt, mu_f, mu_r, kappa, Fg=0.0, Mg=0.0, p=core.NOM, vfloor=1.0):
            xin = np.array(x, float)
            uin = np.broadcast_to(np.asarray(u, float), xin.shape[:-1] + (2,))
            xout, ay = orig_step(x, u, dt, mu_f, mu_r, kappa, Fg, Mg, p, vfloor)
            dx, ay2 = orig_deriv(xin, uin, mu_f, mu_r, kappa, Fg, Mg, p, vfloor)
            pv = [getattr(p, k) for k in PARAM_KEYS]
            X, U, XO, DX = (np.atleast_2d(a) for a in (xin, uin, xout, dx))
            AY = np.atleast_1d(np.broadcast_to(ay2, X.shape[:1]))
            for i in _pick(len(X), res_v.rng):
                res_v.add(cat, np.concatenate([X[i], U[i], [mu_f, mu_r, kappa, Fg, Mg, vfloor, dt], pv, DX[i],
                                               [AY[i]], XO[i]]))
            return xout, ay
        return step

    def call(self, X):
        out = orig_call(self, X)
        Xa = np.atleast_2d(np.asarray(X, float))
        Ua = np.atleast_2d(out)
        cat = 'one' if np.asarray(X).ndim == 1 else 'batch'
        for i in _pick(len(Xa), res_n.rng):
            res_n.add(cat, np.concatenate([Xa[i], Ua[i]]))
        return out

    world.step, foresight2.step, reflex.step = wrap('world'), wrap('nominal'), wrap('futures')
    core.Net.__call__ = call
    scn = scenarios.make(cls, seed)
    for kind in ('normal', 'foresight'):
        _drive(scn, kind, net)
    return res_v.rows, res_n.rows


def _take(groups, n, seed):
    rows = [r for g in groups for rs in g.values() for r in rs]
    rng = np.random.default_rng(seed)
    idx = np.sort(rng.choice(len(rows), size=min(n, len(rows)), replace=False))
    return np.array([rows[i] for i in idx])


def cmd_model(out_dir):
    with mp.Pool(len(MODEL_RUNS)) as pool:
        res = pool.map(_model_worker, MODEL_RUNS)
    v = _take([r[0] for r in res], N_ROWS, 3)
    n = _take([r[1] for r in res], N_ROWS, 5)
    assert v.shape[1] == 49 and n.shape[1] == 20
    v.astype('<f8').tofile(os.path.join(out_dir, 'h3_vehicle.bin'))
    n.astype('<f8').tofile(os.path.join(out_dir, 'h5_net.bin'))
    cats_v = {k: sum(len(r[0].get(k, [])) for r in res) for k in ('world', 'nominal', 'futures')}
    cats_n = {k: sum(len(r[1].get(k, [])) for r in res) for k in ('one', 'batch')}
    print(f'h3_vehicle.bin: {len(v)} rows of 49 (sampled from {cats_v}); h5_net.bin: {len(n)} rows of 20 '
          f'(sampled from {cats_n})')


# ------------------------------------------------------------------ H4: the world

SAMPLE_COLS = 1 + 8 + 18 + 4 + 120 + 4      # k, x, obs, (ay_meas, s, ped_id, ped_tdet), zr, zv, fast 4


def _world_worker(job):
    cls, seed, kind = job
    net = _setup()
    from fs import scenarios
    scn = scenarios.make(cls, seed)
    us, samples = [], []

    def tick(k, t, w, m, u, d):
        us.append(np.asarray(u, float))
        f = m.fast
        samples.append(np.concatenate([[k], w.x, m.obs, [m.ay, m.s, -1.0 if m.ped_id is None else m.ped_id,
                                                       -1.0 if m.ped_tdet is None else m.ped_tdet],
                                       f.zr, f.zv, [f.vw, f.r, f.ay, f.delta]]))

    w, d, n = _drive(scn, kind, net, tick)
    keep = [i for i in range(n) if i % SAMPLE_EVERY == 0 or i == n - 1]
    S = np.array([samples[i] for i in keep])
    U = np.array(us)
    end = w.end or ('ok', n * 0.001, 0.0)
    info = dict(cls=cls, seed=seed, kind=kind, n=n, ns=len(S), end=end, t=w.t, t_det=w.t_det, t_zone=w.t_zone,
                t_onset=w.t_onset, min_clear=w.min_clear, max_ey=w.max_ey, max_beta=w.max_beta, x=w.x.copy())
    return info, U, S


def _hx(v):
    return 'none' if v is None else float(v).hex()


def cmd_world(out_dir):
    sys.path.insert(0, os.path.join(ROOT, 'tools'))
    from export_scenarios import write_scenario
    with mp.Pool(len(TRACE_RUNS)) as pool:
        res = pool.map(_world_worker, TRACE_RUNS)
    lines = ['# H4: five runs of the reference\'s world; per run: the commands applied at every tick, and the\n'
             f'# sensors\' outputs every {SAMPLE_EVERY}th tick and at the last (k, x[8], obs[18], ay_meas, s, ped_id,'
             ' ped_tdet, zr[60], zv[60], vw, r, ay, delta)\n',
             '# run cls seed driver ticks samples end t_end impact world_t t_det t_zone t_onset min_clear max_ey '
             'max_beta x[8]\n']
    with open(os.path.join(out_dir, 'h4_scenarios.txt'), 'w') as f:
        for info, U, S in res:
            f.write(write_scenario(info['cls'], info['seed']))
            name = f'h4_{info["cls"]}_{info["seed"]}.bin'
            with open(os.path.join(out_dir, name), 'wb') as g:
                g.write(np.ascontiguousarray(U, '<f8').tobytes())
                g.write(np.ascontiguousarray(S, '<f8').tobytes())
            assert S.shape[1] == SAMPLE_COLS
            e = info['end']
            lines.append(f'run {info["cls"]} {info["seed"]} {info["kind"]} {info["n"]} {info["ns"]} {e[0]} {_hx(e[1])} '
                         f'{_hx(e[2])} {_hx(info["t"])} {_hx(info["t_det"])} {_hx(info["t_zone"])} '
                         f'{_hx(info["t_onset"])} {_hx(info["min_clear"])} {_hx(info["max_ey"])} '
                         f'{_hx(info["max_beta"])} ' + ' '.join(_hx(v) for v in info['x']) + '\n')
    with open(os.path.join(out_dir, 'h4_world.txt'), 'w') as f:
        f.writelines(lines)
    print('h4: ' + ', '.join(f'{i["cls"]} {i["seed"]} ({i["kind"]}): {i["n"]} ticks, end {i["end"][0]}'
                             for i, _, _ in res))


# ------------------------------------------------------------------ H10: the brake rules in closed loop

def _rules_worker(job):
    cls, seed, kind = job
    net = _setup()
    from fs import scenarios
    from fs.world import DT
    scn = scenarios.make(cls, seed)
    state = dict(prev=None, trig=[], rel=[])

    def tick(k, t, w, m, u, d):
        cur = d.t_trig
        if state['prev'] is None and cur is not None:
            state['trig'].append(k)
        if state['prev'] is not None and cur is None:
            state['rel'].append(k)
        state['prev'] = cur

    _drive(scn, kind, net, tick)
    return cls, seed, kind, state['trig'], state['rel']


def cmd_rules(out_dir, pairs):
    jobs = [(c, s, v) for c, s in pairs for v in ('brake-lane', 'brake-ttc-hand')]
    with mp.Pool(min(19, os.cpu_count() or 4)) as pool:
        res = pool.map(_rules_worker, jobs, chunksize=2)
    lines = ['# H10: the ticks at which each brake rule triggered and released, in closed loop\n',
             '# cls seed vehicle trig=k,k,... rel=k,k,...\n']
    for cls, seed, kind, trig, rel in res:
        lines.append(f'{cls} {seed} {kind} trig={",".join(map(str, trig)) or "-"} rel={",".join(map(str, rel)) or "-"}\n')
    with open(os.path.join(out_dir, 'h10_rules.txt'), 'w') as f:
        f.writelines(lines)
    print(f'h10_rules.txt: {len(res)} runs, {sum(len(r[3]) for r in res)} triggers, {sum(len(r[4]) for r in res)} releases')


# ------------------------------------------------------------------ H6 to H9: foresight's AI and its loop

# the last two give H9 the loop's full braking (mode 2), with every other mode in kill 3050031
REFLEX_RUNS = (('child', 3000013), ('object', 3010001), ('benign', 3060003), ('kill', 3050013),
               ('child', 3000161), ('ooc', 3040000), ('kill', 3050031), ('object', 3010036))
ZY_EVERY = 4                     # the futures' samples (H7) and the fit (H8): every 4th cycle in full
RX_MAGIC = 0x3130585253465346    # "FSFSRX01", little-endian
NE, NF_, NW = 72, 9, 74          # extended zones, features, the fit's weights per output


def _rx_record(run, cyc, t_obs, o0, s_abs, ay_meas, stall, sched, o_used, nx, no, nu, R, Z, Y, with_zy):
    """One cycle of fit_reflex: header (16 int64), scalars (8 float64), then arrays (see the C reader,
    tests/host/reflex_data.h)."""
    n = len(nx)
    has_o = R.thr_o is not None
    has_known = R.known is not None
    has_model = bool(R.has_model)
    has_zy = bool(with_zy and Z is not None)
    hdr = np.array([RX_MAGIC, run, cyc, int(stall), len(sched), n, int(has_o), int(R.ov is not None),
                    int(has_known), R.n_futures, R.n_samples, int(has_model), int(has_zy),
                    len(Z) if has_zy else 0, int(ay_meas is not None), 0], '<i8')
    # the road's friction is the observation's: _fit reuses the name R.mu for the features' means
    sc = np.array([t_obs, s_abs, ay_meas if ay_meas is not None else 0.0, R.kappa, float(o0[8]),
                   R.ov if R.ov is not None else 0.0, 0.0, 0.0], '<f8')
    parts = [hdr.tobytes(), sc.tobytes()]

    def put(a, shape):
        a = np.ascontiguousarray(np.asarray(a, float), '<f8')
        assert a.shape == shape, (a.shape, shape)
        parts.append(a.tobytes())

    put(o0, (18,))
    put(o_used, (18,))
    put(np.array([[tau, u[0], u[1]] for tau, u in sched]).reshape(len(sched), 3), (len(sched), 3))
    put(nx, (n, 8))
    put(no, (n, 18))
    put(nu, (n, 2))
    put(R.s_plan, (n,))
    put(R.psi_plan, (n,))
    put(R.v_plan, (n,))
    put(R.epsi_plan, (n,))
    put(R.thr_s, (n, NE))
    put(R.rhat_s, (n, NE))
    if has_o:
        put(R.thr_o, (n, NE))
        put(R.rhat_o, (n, NE))
    if has_known:
        put(R.known, (n, 2))
    if has_model:
        put(R.W, (NW, 2))
        for a in (R.mu, R.sd, R.lo, R.hi):
            put(a, (NF_,))
        put(R.ylo, (2,))
        put(R.yhi, (2,))
        put(R.rmse, (2,))
    if has_zy:
        put(Z, (len(Z), NF_))
        put(Y, (len(Z), 2))
    return b''.join(parts)


def _reflex_worker(job):
    run, (cls, seed) = job
    net = _setup()
    from fs import reflex, scenarios
    scn = scenarios.make(cls, seed)
    recs, cur = [], {}
    orig_fit_reflex, orig_fit, orig_nominal = reflex.fit_reflex, reflex._fit, reflex.nominal

    def nominal_hook(net_, o0, sched, P, L, mu, kappa, n=120, sub=5):
        nx, no, nu = orig_nominal(net_, o0, sched, P, L, mu, kappa, n=n, sub=sub)
        cur['o_used'], cur['nx'], cur['no'], cur['nu'] = np.array(o0, float), nx, no, nu
        return nx, no, nu

    def fit_hook(R, Z, Y):
        cur['Z'], cur['Y'] = Z.copy(), Y.copy()
        orig_fit(R, Z, Y)

    def fit_reflex_hook(net_, t_obs, o0, s_abs, boxes, cfg, sched=None, ay_meas=None, stats=None, model=True,
                        rng=None):
        cur.clear()
        sched_in = [(float(a), np.array(b, float)) for a, b in sched]
        R = orig_fit_reflex(net_, t_obs, o0, s_abs, boxes, cfg, sched, ay_meas, stats, model, rng)
        cyc = len(recs)
        recs.append(_rx_record(run, cyc, t_obs, np.array(o0, float), s_abs, ay_meas, cfg.stall_slots, sched_in,
                               cur['o_used'], cur['nx'], cur['no'], cur['nu'], R, cur.get('Z'), cur.get('Y'),
                               cyc % ZY_EVERY == 0))
        R._rec_index = cyc
        return R

    reflex.fit_reflex, reflex._fit, reflex.nominal = fit_reflex_hook, fit_hook, nominal_hook
    rows, events = [], []
    pend = []

    def tick(k, t, w, m, u, d):
        if k == 0:
            orig_on = d.on_output

            def on_output(tt, kind, payload):
                pend.append((kind, payload))
                orig_on(tt, kind, payload)
            d.on_output = on_output
        for kind, payload in pend:
            if kind == 'cmd':
                t_obs, uc, mm = payload
                o = mm.obs
                events.append(f'{run} {k} cmd {float(t_obs).hex()} {float(uc[0]).hex()} {float(uc[1]).hex()} '
                              f'{float(o[7]).hex()} {float(o[8]).hex()} {float(o[4]).hex()} {float(o[3]).hex()}\n')
            else:
                events.append(f'{run} {k} reflex {payload._rec_index}\n')
        pend.clear()
        f = m.fast
        rows.append(np.concatenate([[k, d.modes[-1], u[0], u[1]], f.zr, f.zv, [f.vw, f.r, f.ay, f.delta]]))

    # the hook is installed at tick 0, after that tick's releases (none: the first release is at 100 ms)
    w, d, n = _drive(scn, 'foresight', net, tick)
    end = w.end or ('ok', n * 0.001, 0.0)
    return run, cls, seed, recs, np.array(rows), events, n, end[0]


def cmd_reflex(out_dir):
    sys.path.insert(0, os.path.join(ROOT, 'tools'))
    from export_scenarios import write_scenario
    jobs = list(enumerate(REFLEX_RUNS))
    with mp.Pool(len(jobs)) as pool:
        res = pool.map(_reflex_worker, jobs)
    ncyc = nzy = 0
    with open(os.path.join(out_dir, 'h6_reflex.bin'), 'wb') as f, \
         open(os.path.join(out_dir, 'h6_scenarios.txt'), 'w') as fs, \
         open(os.path.join(out_dir, 'h9_events.txt'), 'w') as fe:
        fe.write('# H9: what was released to foresight\'s loop, by run and tick: "cmd t_obs u0 u1 kappa mu epsi ey" '
                 'or "reflex <cycle of h6_reflex.bin>"\n')
        for run, cls, seed, recs, rows, events, n, end in res:
            fs.write(write_scenario(cls, seed))
            for r in recs:
                f.write(r)
                ncyc += 1
                nzy += int(np.frombuffer(r[:128], '<i8')[12])
            fe.writelines(events)
            with open(os.path.join(out_dir, f'h9_{cls}_{seed}.bin'), 'wb') as g:
                g.write(np.ascontiguousarray(rows, '<f8').tobytes())
    with open(os.path.join(out_dir, 'h9_runs.txt'), 'w') as f:
        f.write('# H9: run cls seed ticks end cycles (foresight, closed loop; per tick: k mode u0 u1 zr[60] zv[60] '
                'vw r ay delta)\n')
        for run, cls, seed, recs, rows, events, n, end in res:
            f.write(f'{run} {cls} {seed} {n} {end} {len(recs)}\n')
    print(f'h6_reflex.bin: {ncyc} cycles ({nzy} with the futures\' samples and the fit in full); h9: '
          + ', '.join(f'{cls} {seed} {n} ticks, {len(recs)} cycles, end {end}' for _, cls, seed, recs, _, _, n, end in res))
