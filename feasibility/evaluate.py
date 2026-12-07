#!/usr/bin/env python3
"""Run the scenario classes with every vehicle, then report against CRITERIA-2.md.

    python3 evaluate.py run --net net.npz --out results.jsonl [--seed0 900000] [--stride 10000]
                        [--sizes child=500,object=200,slip=400,gust=200,ooc=200,kill=200]
                        [--vehicles normal,brake-latch,brake-hand,foresight,foresight-brake,oracle]
                        [--cfg L=0.1,LF=0.1] [--workers 18]
    python3 evaluate.py report results.jsonl [--md out.md] [--json out.json]      (second design)
    python3 evaluate.py report3 results.jsonl [--md out.md] [--json out.json]     (v2, CRITERIA-3.md)
"""
import argparse
import json
import math
import multiprocessing as mp
import os
import sys
import time
from collections import defaultdict

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from fs import scenarios                  # noqa: E402
from fs.core import Net                   # noqa: E402
from fs.drivers import Cfg                # noqa: E402
from fs.run import run                    # noqa: E402

VEHICLES = ('normal', 'brake-latch', 'brake-hand', 'brake-ttc', 'brake-ttc-hand', 'brake-lane', 'foresight', 'foresight-brake', 'oracle')
IN_CAT = ('child', 'object', 'slip', 'gust')
ROAD_CLASSES = ('slip', 'gust')

_NET, _CFG = None, None


def _init(path, cfg):
    global _NET, _CFG
    _NET, _CFG = Net.load(path), cfg


def _job(job):
    cls, seed, kind = job
    t = time.time()
    out = run(scenarios.make(cls, seed), kind, _NET, Cfg(**_CFG))
    out['host_s'] = round(time.time() - t, 2)
    return json.loads(json.dumps(out, default=float))


BASELINES = ('normal', 'brake-latch', 'brake-hand', 'brake-ttc', 'brake-ttc-hand', 'brake-lane')
RULES = ('brake-latch', 'brake-hand', 'brake-ttc', 'brake-ttc-hand', 'brake-lane')


def _cmp(U, M):
    """Foresight against the baselines on the same seed, tick by tick: where it applied a
    prepared answer (or intervened at all), did its command differ from what each baseline
    applied at the same tick? Differ: steering by more than 0.01 rad or acceleration by more
    than 1 m/s^2; after a baseline's run has ended (it failed), every tick differs."""
    fs = U['foresight']
    n = len(fs)
    modes = np.frombuffer(M['foresight'], np.uint8)[:n]

    def differs(b):
        ub = U[b]
        d = np.ones(n, bool)
        k = min(n, len(ub))
        d[:k] = (np.abs(fs[:k, 0] - ub[:k, 0]) > 0.01) | (np.abs(fs[:k, 1] - ub[:k, 1]) > 1.0)
        return d

    # v2 (fs/reflex.py): 1 the reflex applied, 2 full braking (outside the reflex), 3 the AI's
    # command for a hazard (outside the reflex), 5 the controlled stop
    ans = modes == 1
    act = (modes == 1) | (modes == 2) | (modes == 5)
    D = {b: differs(b) for b in BASELINES if b in U}
    out = dict(ticks={str(c): int((modes == c).sum()) for c in range(6)},
               ans_ticks=int(ans.sum()), act_ticks=int(act.sum()),
               ans_diff={b: int((ans & D[b]).sum()) for b in D},
               ans_diff_both={r: int((ans & D['normal'] & D[r]).sum()) for r in RULES if r in D and 'normal' in D},
               act_diff_both={r: int((act & D['normal'] & D[r]).sum()) for r in RULES if r in D and 'normal' in D})
    if ans.any():
        k0 = int(np.argmax(ans))
        out['first_ans_tick'] = k0
        out['first_ans_diff_both'] = {r: bool(D['normal'][k0] and D[r][k0]) for r in RULES if r in D and 'normal' in D}
    return out


def _job_scn(job):
    """All vehicles of one scenario in one process, so that their commands can be compared."""
    cls, seed, vehicles = job
    scn = scenarios.make(cls, seed)
    outs, U, M = [], {}, {}
    for v in vehicles:
        t = time.time()
        out, us, modes = run(scn, v, _NET, Cfg(**_CFG), keep=True)
        out['host_s'] = round(time.time() - t, 2)
        U[v], M[v] = us, modes
        outs.append(out)
    if 'foresight' in U:
        c = _cmp(U, M)
        for out in outs:
            if out['vehicle'] == 'foresight':
                out['cmp'] = c
    return [json.loads(json.dumps(o, default=float)) for o in outs]


def cmd_run(a):
    sizes = dict((k, int(v)) for k, v in (p.split('=') for p in a.sizes.split(',')))
    cfg = dict((k, float(v)) for k, v in (p.split('=') for p in a.cfg.split(','))) if a.cfg else {}
    vehicles = a.vehicles.split(',')
    jobs = []
    for cls, n in sizes.items():
        base = a.seed0 + a.stride * scenarios.CLASSES.index(cls)
        if a.paired:
            jobs += [(cls, base + i, vehicles) for i in range(n)]
        else:
            jobs += [(cls, base + i, v) for i in range(n) for v in vehicles]
    if not a.paired:                      # long jobs first so the pool ends evenly
        jobs.sort(key=lambda j: j[2].startswith('foresight'), reverse=True)
    else:
        order = {'child': 0, 'benign': 1, 'ooc': 2, 'kill': 3, 'object': 4, 'gust': 5, 'slip': 6}
        jobs.sort(key=lambda j: order.get(j[0], 9))
    t0 = time.time()
    done = 0
    with open(a.out, 'w') as f, mp.Pool(a.workers, initializer=_init, initargs=(a.net, cfg)) as pool:
        f.write(json.dumps(dict(meta=dict(net=a.net, seed0=a.seed0, stride=a.stride, sizes=sizes, vehicles=vehicles,
                                          cfg=cfg, paired=a.paired, started=time.strftime('%Y-%m-%d %H:%M:%S')))) + '\n')
        for res in pool.imap_unordered(_job_scn if a.paired else _job, jobs, chunksize=1):
            for out in (res if a.paired else [res]):
                f.write(json.dumps(out) + '\n')
            f.flush()
            done += 1
            if done % (100 if a.paired else 500) == 0:
                print(f'{done}/{len(jobs)} jobs, {time.time() - t0:.0f} s', flush=True)
    print(f'{len(jobs)} jobs in {time.time() - t0:.0f} s')


# --------------------------------------------------------------------------- report

def wilson(k, n, z=1.96):
    if n == 0:
        return (math.nan, math.nan)
    p = k / n
    d = 1 + z * z / n
    c = (p + z * z / (2 * n)) / d
    h = z * math.sqrt(p * (1 - p) / n + z * z / (4 * n * n)) / d
    return (c - h, c + h)


def mcnemar_p(b, c):
    """Exact two-sided McNemar test on b and c discordant pairs."""
    n = b + c
    if n == 0:
        return 1.0
    k = min(b, c)
    tail = sum(math.comb(n, i) for i in range(k + 1)) / 2 ** n
    return min(1.0, 2 * tail)


def failed(r):
    return r['end'] != 'ok'


def collided(r):
    return r['end'] in ('object', 'parked', 'oncoming')


def pct(x):
    return '-' if x is None or (isinstance(x, float) and math.isnan(x)) else f'{100 * x:.1f}%'


def pci(k, n):
    lo, hi = wilson(k, n)
    return f'{pct(k / n)} [{100 * lo:.1f}-{100 * hi:.1f}]' if n else '-'


def med(xs):
    xs = [x for x in xs if x is not None]
    return float(np.median(xs)) if xs else None


def p95(xs):
    xs = [x for x in xs if x is not None]
    return float(np.percentile(xs, 95)) if xs else None


def t_hazard(r):
    if 't_hz' in r:
        return r['t_hz']
    c = [x for x in (r.get('t_det'), r.get('t_zone'), r.get('t_onset')) if x is not None]
    return min(c) if c else None


def hazard_events(r):
    th = t_hazard(r)
    evs = r.get('events') or []
    if th is None:
        return [], evs
    return [e for e in evs if e['t_on'] >= th - 1e-9], [e for e in evs if e['t_on'] < th - 1e-9]


def better(a, b):
    """True if run a ended strictly better than run b (CRITERIA-2: no failure where the other
    failed, or both collided and a's impact speed at least 1 m/s lower)."""
    if not failed(a) and failed(b):
        return True
    return collided(a) and collided(b) and a['impact'] <= b['impact'] - 1.0


def cmd_report(a):
    rows, meta = [], None
    with open(a.results) as f:
        for line in f:
            d = json.loads(line)
            if 'meta' in d:
                meta = d['meta']
            else:
                rows.append(d)
    by = defaultdict(dict)                      # (cls, seed) -> vehicle -> row
    for r in rows:
        by[(r['cls'], r['seed'])][r['vehicle']] = r
    classes = [c for c in scenarios.CLASSES if any(k[0] == c for k in by)]
    vehicles = [v for v in VEHICLES if any(v in d for d in by.values())]
    S = dict(meta=meta, classes={})
    md = ['## Failures (collision, spin or leaving the road), with 95% Wilson intervals', '',
          '| class | n | ' + ' | '.join(vehicles) + ' |', '|---|---|' + '---|' * len(vehicles)]
    for c in classes:
        keys = sorted(k for k in by if k[0] == c)
        cs = S['classes'][c] = dict(n=len(keys), vehicles={})
        line = [c, str(len(keys))]
        for v in vehicles:
            rs = [by[k][v] for k in keys if v in by[k]]
            nf = sum(failed(r) for r in rs)
            cs['vehicles'][v] = dict(
                n=len(rs), fail=nf, fail_rate=nf / max(1, len(rs)), ci=wilson(nf, len(rs)),
                collisions=sum(collided(r) for r in rs),
                ends={e: sum(r['end'] == e for r in rs) for e in sorted({r['end'] for r in rs})},
                impact_mean=float(np.mean([r['impact'] for r in rs if collided(r)])) if any(collided(r) for r in rs) else None,
                left_lane=sum(r['max_ey'] > 0.85 for r in rs),
                react_med=med([r.get('react') for r in rs]),
                react_brake_med=med([r.get('react_brake') for r in rs]),
                react_steer_med=med([r.get('react_steer') for r in rs]),
                stop_dist_med=med([r.get('stop_dist') for r in rs]))
            line.append(pci(nf, len(rs)))
        md.append('| ' + ' | '.join(line) + ' |')
    md += ['', 'How they ended (failures by kind):', '']
    for c in classes:
        md.append(f'- {c}: ' + '; '.join(f'{v} {S["classes"][c]["vehicles"][v]["ends"]}' for v in vehicles))
    md.append('')

    # foresight's own measures
    fv = 'foresight'
    md += ['## Foresight: triggers, matches, fallbacks', '',
           '| class | scenarios | hazard events | matched | match rate [95%] | first tick | match delay ms (median) | '
           'fallback rate | braking without answer (share of event time) | false triggers (per km) | steer diff med/p95 | accel diff med/p95 |',
           '|---|---|---|---|---|---|---|---|---|---|---|---|']
    pool_e = pool_m = 0
    all_d, all_a = [], []
    for c in classes:
        keys = sorted(k for k in by if k[0] == c and fv in by[k])
        rs = [by[k][fv] for k in keys]
        hz, pre = [], []
        for r in rs:
            h, p_ = hazard_events(r)
            hz += h
            pre += p_
        m = [e for e in hz if e['t_match'] is not None]
        first = [e for e in m if e['t_match'] - e['t_on'] < 0.0015]
        dly = [1000 * (e['t_match'] - e['t_on']) for e in m]
        fb_t = sum(e['fallback'] for e in hz)
        lat_t = sum(e['latched'] for e in hz)
        ed = [e['err_d'] for e in m if e['err_d'] is not None]
        ea = [e['err_a'] for e in m if e['err_a'] is not None]
        km_pre = sum(r.get('dist_pre', r.get('dist', 0.0)) for r in rs) / 1000.0
        if c in IN_CAT:
            pool_e += len(hz)
            pool_m += len(m)
            all_d += ed
            all_a += ea
        f = S['classes'][c]['fs'] = dict(
            scenarios=len(rs), hazard_events=len(hz), matched=len(m), match_rate=len(m) / max(1, len(hz)),
            ci=wilson(len(m), len(hz)), first_tick=len(first), delay_med_ms=med(dly),
            fallback_rate=(len(hz) - len(m)) / max(1, len(hz)), fallback_time_share=fb_t / max(1, fb_t + lat_t),
            false_triggers=len(pre), km_before_hazard=km_pre,
            false_per_km=len(pre) / km_pre if km_pre > 0 else None,
            err_d_med=med(ed), err_d_p95=p95(ed), err_a_med=med(ea), err_a_p95=p95(ea),
            what={w: sum(e['what'] == w for e in m) for w in sorted({str(e['what']) for e in m})},
            max_lookups=max([r.get('max_lookups', 0) for r in rs] or [0]),
            cells_med=med([r.get('cells') for r in rs]), hyp_med=med([r.get('hyp') for r in rs]),
            evals_med=med([r.get('evals') for r in rs]))
        md.append(f'| {c} | {len(rs)} | {len(hz)} | {len(m)} | {pci(len(m), len(hz))} | {len(first)} | {_r(f["delay_med_ms"], 1)} | '
                  f'{pct(f["fallback_rate"])} | {pct(f["fallback_time_share"])} | {len(pre)} ({_r(f["false_per_km"], 2)}) | '
                  f'{_r(f["err_d_med"])}/{_r(f["err_d_p95"])} | {_r(f["err_a_med"], 2)}/{_r(f["err_a_p95"], 2)} |')
    S['pooled'] = dict(hazard_events=pool_e, matched=pool_m, match_rate=pool_m / max(1, pool_e),
                       ci=wilson(pool_m, pool_e))
    md += [f'| in-catalogue pooled | | {pool_e} | {pool_m} | {pci(pool_m, pool_e)} | | | {pct(1 - pool_m / max(1, pool_e))} | | | | |', '']
    md += ['Prepared answers applied in hazard events, by kind (ped, obj, slip, gust: the network\'s answer '
           'to that imagined situation; brake, hold: braking or keeping the AI\'s command was the safer one): ' +
           '; '.join(f'{c} {S["classes"][c]["fs"]["what"]}' for c in classes), '']
    md += ['| class | table cells (median per cycle) | imagined situations | network evaluations | most cell reads in one tick (bound 540) |',
           '|---|---|---|---|---|']
    for c in classes:
        f = S['classes'][c]['fs']
        md.append(f'| {c} | {_r(f["cells_med"], 0)} | {_r(f["hyp_med"], 0)} | {_r(f["evals_med"], 0)} | {f["max_lookups"]} |')
    md.append('')

    # false matches: foresight against foresight-brake (same triggers, always brake)
    fm_list, help_list = [], []
    if 'foresight-brake' in vehicles:
        md += ['## False matches (foresight against the same triggers with braking only)', '',
               '| class | scenarios with an applied answer | false match | false-match rate | answer helped | helped rate | '
               'foresight fails | foresight-brake fails |', '|---|---|---|---|---|---|---|---|']
        tot_a = tot_fm = tot_h = 0
        for c in classes:
            keys = sorted(k for k in by if k[0] == c and fv in by[k] and 'foresight-brake' in by[k])
            app = [k for k in keys if any(e['t_match'] is not None and e['what'] != 'brake'
                                          for e in (by[k][fv].get('events') or []))]
            fm = [k for k in app if better(by[k]['foresight-brake'], by[k][fv])]
            hp = [k for k in app if better(by[k][fv], by[k]['foresight-brake'])]
            tot_a += len(app)
            tot_fm += len(fm)
            tot_h += len(hp)
            S['classes'][c]['false_match'] = dict(applied=len(app), false_match=len(fm), helped=len(hp),
                                                  rate=len(fm) / max(1, len(app)), helped_rate=len(hp) / max(1, len(app)))
            ffs = sum(failed(by[k][fv]) for k in keys)
            ffb = sum(failed(by[k]['foresight-brake']) for k in keys)
            md.append(f'| {c} | {len(app)} | {len(fm)} | {pct(len(fm) / max(1, len(app)))} | {len(hp)} | '
                      f'{pct(len(hp) / max(1, len(app)))} | {ffs} | {ffb} |')
            for k in fm:
                r, b = by[k][fv], by[k]['foresight-brake']
                fm_list.append(dict(cls=k[0], seed=k[1], fs_end=r['end'], fs_impact=round(r['impact'], 2),
                                    brake_end=b['end'], brake_impact=round(b['impact'], 2),
                                    answers=[e['what'] for e in (r.get('events') or []) if e['t_match'] is not None][:4],
                                    detail=r.get('detail')))
            help_list += [k for k in hp]
        S['false_match'] = dict(applied=tot_a, false_match=tot_fm, helped=tot_h, rate=tot_fm / max(1, tot_a),
                                helped_rate=tot_h / max(1, tot_a), listing=fm_list)
        md += [f'| all classes | {tot_a} | {tot_fm} | {pct(tot_fm / max(1, tot_a))} | {tot_h} | {pct(tot_h / max(1, tot_a))} | | |', '']
        md.append(f'False-match scenarios ({len(fm_list)}):')
        md += [f'- {x}' for x in fm_list[:60]]
        md.append('')

    # paired comparisons and the criteria
    md += ['## Foresight against the brake rule (paired, exact McNemar)', '',
           '| class | n | foresight fails | best rule | rule fails | foresight worse | foresight better | p |',
           '|---|---|---|---|---|---|---|---|']
    g3, g4 = [], True
    for c in classes:
        keys = sorted(k for k in by if k[0] == c and fv in by[k])
        rules = [v for v in ['brake-latch', 'brake-hand'] + (['normal'] if c in ROAD_CLASSES else []) if v in vehicles]
        if not rules or not keys:
            continue
        rate = {v: float(np.mean([failed(by[k][v]) for k in keys])) for v in rules}
        best = min(rules, key=lambda v: rate[v])
        b = sum(failed(by[k][fv]) and not failed(by[k][best]) for k in keys)
        cc = sum(not failed(by[k][fv]) and failed(by[k][best]) for k in keys)
        p = mcnemar_p(b, cc)
        ff = float(np.mean([failed(by[k][fv]) for k in keys]))
        md.append(f'| {c} | {len(keys)} | {pct(ff)} | {best} | {pct(rate[best])} | {b} | {cc} | {p:.2g} |')
        S['classes'][c]['paired'] = dict(best_rule=best, rule_rate=rate[best], fs_rate=ff, worse=b, better=cc, p=p)
        if rate[best] >= 0.10 and rate[best] - ff >= 0.05 and p < 0.01:
            g3.append(c)
        for ref in ('normal', 'foresight-brake'):
            if ref in vehicles:
                fr = float(np.mean([failed(by[k][ref]) for k in keys if ref in by[k]]))
                if ff > fr + 0.01:
                    g4 = False
    md.append('')
    # every class against all three demo vehicles, paired on the same seeds
    md += ['## Every class against the AI alone and the AI with the brake rule (same seeds, paired, exact McNemar)', '',
           '"worse": foresight failed and the other did not; "better": the reverse. The brake rule for the '
           'verdict is the better of its two variants in each class (chosen after the run, which favours it).', '',
           '| class | n | AI alone fails | brake-latch | brake-hand | foresight | vs AI alone: worse / better / p | '
           'vs brake-latch | vs brake-hand | vs the brake rule (better variant) |',
           '|---|---|---|---|---|---|---|---|---|---|']
    S['paired3'] = {}
    for c in classes:
        keys = sorted(k for k in by if k[0] == c and all(v in by[k] for v in (fv,) + BASELINES))
        if not keys:
            continue
        nf = {v: sum(failed(by[k][v]) for k in keys) for v in (fv,) + BASELINES}
        row, rec = [], {}
        for ref in BASELINES:
            b = sum(failed(by[k][fv]) and not failed(by[k][ref]) for k in keys)
            cc = sum(not failed(by[k][fv]) and failed(by[k][ref]) for k in keys)
            rec[ref] = dict(worse=b, better=cc, p=mcnemar_p(b, cc))
        best = min(RULES, key=lambda v: nf[v])
        rec['rule'] = best
        S['paired3'][c] = dict(n=len(keys), fails=nf, **rec)
        f3 = lambda r: f'{rec[r]["worse"]} / {rec[r]["better"]} / {rec[r]["p"]:.2g}'
        md.append(f'| {c} | {len(keys)} | {nf["normal"]} ({pct(nf["normal"] / len(keys))}) | {nf["brake-latch"]} | '
                  f'{nf["brake-hand"]} | {nf[fv]} ({pct(nf[fv] / len(keys))}) | {f3("normal")} | {f3("brake-latch")} | '
                  f'{f3("brake-hand")} | {best}: {f3(best)} |')
    md.append('')
    # how often foresight's applied answer differed from what both baselines did
    md += ['## How often foresight did something the baselines did not', '',
           'Tick by tick on the same seed: a tick "differs" from a baseline when the applied steering differs by more '
           'than 0.01 rad or the acceleration demand by more than 1 m/s^2 (or the baseline had already failed). '
           '"Both" is the AI alone and the brake rule of the class (its better variant).', '',
           '| class | scenarios | with an applied answer | answer differed from both (scenarios) | answer ticks that differed from both | '
           'first answer tick differed from both | any intervention differed from both (scenarios) | answer ticks: network / brake / hold |',
           '|---|---|---|---|---|---|---|---|']
    S['differed'] = {}
    for c in classes:
        keys = sorted(k for k in by if k[0] == c and fv in by[k] and 'cmp' in by[k][fv])
        if not keys:
            continue
        rule = S.get('paired3', {}).get(c, {}).get('rule', 'brake-latch')
        cm = [by[k][fv]['cmp'] for k in keys]
        app = [x for x in cm if x['ans_ticks'] > 0]
        dif = [x for x in app if x['ans_diff_both'].get(rule, 0) > 0]
        at = sum(x['ans_ticks'] for x in app)
        adt = sum(x['ans_diff_both'].get(rule, 0) for x in app)
        fdt = sum(1 for x in app if x.get('first_ans_diff_both', {}).get(rule))
        act = [x for x in cm if x['act_diff_both'].get(rule, 0) > 0]
        tk = {m: sum(x['ticks'][m] for x in cm) for m in ('1', '2', '3')}
        S['differed'][c] = dict(rule=rule, scenarios=len(keys), applied=len(app), differed=len(dif),
                                ans_ticks=at, ans_ticks_differed=adt, first_tick_differed=fdt,
                                any_intervention_differed=len(act), ticks=tk)
        md.append(f'| {c} | {len(keys)} | {len(app)} | {len(dif)} ({pct(len(dif) / max(1, len(app)))}) | '
                  f'{adt} of {at} ({pct(adt / max(1, at))}) | {fdt} of {len(app)} | {len(act)} ({pct(len(act) / len(keys))}) | '
                  f'{tk["1"]} / {tk["2"]} / {tk["3"]} |')
    md.append('')
    pooled = S['pooled']['match_rate']
    per = {c: S['classes'][c]['fs']['match_rate'] for c in classes if c in IN_CAT}
    g1 = pooled >= 0.80 and all(x >= 0.60 for x in per.values())
    g2 = bool(all_d) and med(all_d) <= 0.02 and med(all_a) <= 1.0
    fmS = S.get('false_match')
    g5 = bool(fmS) and fmS['rate'] <= 0.05 and fmS['rate'] < fmS['helped_rate']
    bound_ok = all(S['classes'][c]['fs']['max_lookups'] <= 540 for c in classes)
    S['verdict'] = dict(G1=g1, G2=g2, G3=bool(g3), G3_classes=g3, G4=g4, G5=g5, bound_ok=bound_ok,
                        pooled_match=pooled, per_class_match=per, err_d_med=med(all_d), err_a_med=med(all_a))
    ok = g1 and g2 and g3 and g4 and g5
    md += ['## Verdict against CRITERIA-2.md', '',
           f'- G1 match: {"pass" if g1 else "FAIL"} (pooled {pct(pooled)}; ' + ', '.join(f'{c} {pct(x)}' for c, x in per.items()) + ')',
           f'- G2 agreement: {"pass" if g2 else "FAIL"} (median steering {_r(med(all_d))} rad, acceleration {_r(med(all_a), 2)} m/s^2)',
           f'- G3 beats the brake rule: {"pass" if g3 else "FAIL"} {g3}',
           f'- G4 no harm: {"pass" if g4 else "FAIL"}',
           f'- G5 false matches: {"pass" if g5 else "FAIL"}' + (f' (rate {pct(fmS["rate"])}, helped {pct(fmS["helped_rate"])})' if fmS else ''),
           f'- bound check: {"ok" if bound_ok else "DEFECT"}',
           f'- **{"GO" if ok else "NO-GO"}**', '']
    # foresight fails where both brake rules do not
    lst = []
    for k in sorted(by):
        d = by[k]
        if fv in d and failed(d[fv]) and all(v in d and not failed(d[v]) for v in ('brake-latch', 'brake-hand')):
            lst.append(dict(cls=k[0], seed=k[1], end=d[fv]['end'], impact=round(d[fv]['impact'], 2),
                            answers=[e['what'] for e in (d[fv].get('events') or []) if e['t_match'] is not None][:4],
                            detail=d[fv].get('detail')))
    S['fs_fails_rules_ok'] = lst
    md.append(f'Scenarios where foresight fails and both brake rules do not: {len(lst)}')
    md += [f'- {x}' for x in lst[:40]]
    md += ['', '## Reaction time, stopping distance, impact speed', '',
           '| class | vehicle | reaction ms (median) | brake ms | steer ms | stopping distance m | impact m/s (collisions) | left lane |',
           '|---|---|---|---|---|---|---|---|']
    for c in classes:
        for v in vehicles:
            vs = S['classes'][c]['vehicles'][v]
            md.append(f'| {c} | {v} | {_ms(vs["react_med"])} | {_ms(vs["react_brake_med"])} | {_ms(vs["react_steer_med"])} | '
                      f'{_r(vs["stop_dist_med"], 1)} | {_r(vs["impact_mean"], 1)} | {vs["left_lane"]} |')
    text = '\n'.join(md)
    print(text)
    if a.md:
        with open(a.md, 'w') as f:
            f.write(text + '\n')
    if a.json:
        with open(a.json, 'w') as f:
            json.dump(S, f, indent=1, default=float)


def _r(x, n=3):
    return '-' if x is None else round(x, n)


def _ms(x):
    return '-' if x is None else round(1000 * x)


def main():
    ap = argparse.ArgumentParser()
    sp = ap.add_subparsers(dest='cmd', required=True)
    r = sp.add_parser('run')
    r.add_argument('--net', required=True)
    r.add_argument('--out', required=True)
    r.add_argument('--seed0', type=int, default=900000)
    r.add_argument('--stride', type=int, default=10000, help='seed offset between classes')
    r.add_argument('--sizes', default='child=500,object=200,slip=400,gust=200,ooc=200,kill=200')
    r.add_argument('--vehicles', default=','.join(VEHICLES))
    r.add_argument('--cfg', default='L=0.1,LF=0.1')
    r.add_argument('--workers', type=int, default=18)
    r.add_argument('--paired', action='store_true', help='run all vehicles of a scenario in one job '
                   'and compare their commands tick by tick (needed for the "differed" measure)')
    for name in ('report', 'report3'):
        p = sp.add_parser(name)
        p.add_argument('results')
        p.add_argument('--md')
        p.add_argument('--json')
    a = ap.parse_args()
    if a.cmd == 'run':
        cmd_run(a)
    elif a.cmd == 'report':
        cmd_report(a)
    else:
        from report3 import report3
        report3(a)


if __name__ == '__main__':
    main()
