"""The v2 report: every measure and the verdict of CRITERIA-3.md (python3 evaluate.py report3)."""
import json
import math
from collections import defaultdict

import numpy as np

from evaluate import (BASELINES, RULES, VEHICLES, collided, failed, mcnemar_p, med, p95, pci, pct,
                      t_hazard, wilson, _ms, _r)
from fs import scenarios

FV, FB = 'foresight', 'foresight-brake'
IN_CAT = ('child', 'object', 'benign')
P1_CLASSES = ('child', 'object')


def phantom(r, k):
    """Phantom braking at threshold k (5: -5 m/s^2, 3: -3 m/s^2): at least 20 ms in a row."""
    return r.get('hard_ms' if k == 5 else 'brake3_ms', 0) >= 20


def hazard_events(r):
    th = t_hazard(r)
    evs = r.get('events') or []
    if th is None:
        return [], evs
    return [e for e in evs if e['t_on'] >= th - 1e-9], [e for e in evs if e['t_on'] < th - 1e-9]


def better(a, b):
    """a ended strictly better than b: no failure where b failed, or both collided and a's impact
    speed at least 1 m/s lower (CRITERIA-2 and CRITERIA-3)."""
    if not failed(a) and failed(b):
        return True
    return collided(a) and collided(b) and a['impact'] <= b['impact'] - 1.0


def paired(by, keys, a, b, pred):
    """worse: pred(a) and not pred(b); better: the reverse; p: exact McNemar."""
    w = sum(pred(by[k][a]) and not pred(by[k][b]) for k in keys)
    bt = sum(not pred(by[k][a]) and pred(by[k][b]) for k in keys)
    return w, bt, mcnemar_p(w, bt)


def report3(a):
    rows, meta = [], None
    with open(a.results) as f:
        for line in f:
            d = json.loads(line)
            if 'meta' in d:
                meta = d['meta']
            else:
                rows.append(d)
    by = defaultdict(dict)
    for r in rows:
        by[(r['cls'], r['seed'])][r['vehicle']] = r
    classes = [c for c in scenarios.CLASSES if any(k[0] == c for k in by)]
    vehicles = [v for v in VEHICLES if any(v in d for d in by.values())]
    rules = [v for v in RULES if v in vehicles]
    S = dict(meta=meta, classes={})
    K = {c: sorted(k for k in by if k[0] == c and all(v in by[k] for v in vehicles)) for c in classes}
    incomplete = sum(1 for k in by if not all(v in by[k] for v in vehicles))
    md = []

    # ---------------------------------------------------------------- per class numbers
    for c in classes:
        keys = K[c]
        cs = S['classes'][c] = dict(n=len(keys), vehicles={})
        for v in vehicles:
            rs = [by[k][v] for k in keys]
            nf = sum(failed(r) for r in rs)
            cs['vehicles'][v] = dict(
                fail=nf, fail_rate=nf / max(1, len(rs)), ci=wilson(nf, len(rs)),
                collisions=sum(collided(r) for r in rs),
                ends={e: sum(r['end'] == e for r in rs) for e in sorted({r['end'] for r in rs})},
                impact_mean=float(np.mean([r['impact'] for r in rs if collided(r)])) if any(collided(r) for r in rs) else None,
                ph5=sum(phantom(r, 5) for r in rs), ph3=sum(phantom(r, 3) for r in rs),
                loss_med=med([r['vref'] - r['v_min'] for r in rs]), loss_p90=float(np.percentile([r['vref'] - r['v_min'] for r in rs], 90)) if rs else None,
                react_med=med([r.get('react') for r in rs]), react_brake_med=med([r.get('react_brake') for r in rs]),
                react_steer_med=med([r.get('react_steer') for r in rs]), stop_dist_med=med([r.get('stop_dist') for r in rs]))
        if rules and keys:
            cs['best_rule'] = min(rules, key=lambda v: (cs['vehicles'][v]['fail'], rules.index(v)))
        # foresight's events
        if FV in vehicles and keys:
            fr = [by[k][FV] for k in keys]
            hz, pre = [], []
            for r in fr:
                h, p_ = hazard_events(r)
                hz += h
                pre += p_
            m = [e for e in hz if e['first'] == 'reflex']
            first = {w: sum(e['first'] == w for e in hz) for w in ('reflex', 'brake', 'hold')}
            ticks_r = sum(e['reflex'] for e in hz)
            ticks_all = sum(e['reflex'] + e['brake'] + e.get('hold', 0) for e in hz)
            km = sum(r.get('dist_pre', r.get('dist', 0.0)) for r in fr) / 1000.0
            ed = [e['err_d'] for e in hz if e.get('err_d') is not None]
            ea = [e['err_a'] for e in hz if e.get('err_a') is not None]
            cs['fs'] = dict(hazard_events=len(hz), matched=len(m), match_rate=len(m) / max(1, len(hz)),
                            ci=wilson(len(m), len(hz)), first=first, fallback_rate=(len(hz) - len(m)) / max(1, len(hz)),
                            reflex_tick_share=ticks_r / max(1, ticks_all),
                            inpath0=sum(bool(e.get('inpath0')) for e in hz),
                            false_triggers=len(pre), km=km, false_per_km=len(pre) / km if km > 0 else None,
                            out_env=sum(r.get('out_env', 0) for r in fr),
                            futures_med=med([r.get('futures') for r in fr]), samples_med=med([r.get('samples') for r in fr]),
                            rmse_d_med=med([r.get('rmse_d') for r in fr]), rmse_a_med=med([r.get('rmse_a') for r in fr]),
                            err_d=ed, err_a=ea)
        # false matches (foresight against foresight-brake)
        if FV in vehicles and FB in vehicles and keys:
            app = [k for k in keys if any(e['reflex'] > 0 for e in (by[k][FV].get('events') or []))]
            fm = [k for k in app if better(by[k][FB], by[k][FV])]
            hp = [k for k in app if better(by[k][FV], by[k][FB])]
            cs['false_match'] = dict(applied=len(app), false_match=len(fm), helped=len(hp),
                                     rate=len(fm) / max(1, len(app)), helped_rate=len(hp) / max(1, len(app)),
                                     listing=[dict(seed=k[1], fs=(by[k][FV]['end'], round(by[k][FV]['impact'], 2)),
                                                   brake=(by[k][FB]['end'], round(by[k][FB]['impact'], 2)),
                                                   detail=by[k][FV].get('detail')) for k in fm])
        # paired tests of foresight against every other vehicle
        if FV in vehicles and keys:
            cs['paired'] = {v: dict(zip(('worse', 'better', 'p'), paired(by, keys, FV, v, failed)))
                            for v in vehicles if v != FV}
            if rules:
                # the best rule: the fewest failures; among rules tied there, the one against
                # which foresight's paired comparison is least favourable to foresight
                fmin = min(cs['vehicles'][v]['fail'] for v in rules)
                tied = [v for v in rules if cs['vehicles'][v]['fail'] == fmin]
                cs['best_rule'] = min(tied, key=lambda v: (cs['paired'][v]['better'] - cs['paired'][v]['worse'],
                                                           -cs['paired'][v]['p'], rules.index(v)))
        # phantom braking (benign)
        if c == 'benign' and FV in vehicles and keys:
            ph = {}
            for kk in (5, 3):
                # the best rule at this threshold: the fewest phantom brakings; among rules tied
                # there, the one against which foresight's paired comparison is least favourable
                pmin = min(cs['vehicles'][v]['ph%d' % kk] for v in rules)
                tied = [v for v in rules if cs['vehicles'][v]['ph%d' % kk] == pmin]
                cand = {v: paired(by, keys, FV, v, lambda r, kk=kk: phantom(r, kk)) for v in tied}
                best = min(tied, key=lambda v: (-(cand[v][0] - cand[v][1]), cand[v][2], rules.index(v)))
                w, bt, p = cand[best]
                ph[kk] = dict(best=best, rule_rate=cs['vehicles'][best]['ph%d' % kk] / len(keys),
                              fs_rate=cs['vehicles'][FV]['ph%d' % kk] / len(keys), worse=w, better=bt, p=p)
            cs['phantom'] = ph
        # did foresight act differently?
        cm = [by[k][FV]['cmp'] for k in keys if FV in by[k] and 'cmp' in by[k][FV]]
        if cm and 'best_rule' in cs:
            rule = cs['best_rule']
            appd = [x for x in cm if x['ans_ticks'] > 0]
            cs['differed'] = dict(rule=rule, scenarios=len(cm), applied=len(appd),
                                  differed=sum(1 for x in appd if x['ans_diff_both'].get(rule, 0) > 0),
                                  ans_ticks=sum(x['ans_ticks'] for x in appd),
                                  ans_ticks_differed=sum(x['ans_diff_both'].get(rule, 0) for x in appd),
                                  first_tick_differed=sum(1 for x in appd if x.get('first_ans_diff_both', {}).get(rule)),
                                  any_intervention_differed=sum(1 for x in cm if x['act_diff_both'].get(rule, 0) > 0),
                                  ticks={m_: sum(x['ticks'].get(m_, 0) for x in cm) for m_ in ('0', '1', '2', '3', '5')})

    # ---------------------------------------------------------------- the verdict
    V = {}
    p1 = []
    for c in P1_CLASSES:
        cs = S['classes'].get(c)
        if not cs or 'best_rule' not in cs or FV not in vehicles:
            continue
        pr = cs['paired'][cs['best_rule']]
        ok = pr['better'] > pr['worse'] and pr['p'] < 0.05
        V.setdefault('P1_detail', {})[c] = dict(rule=cs['best_rule'], **pr, ok=ok)
        if ok:
            p1.append(c)
    V['P1'] = bool(p1)
    g3 = []
    for c in classes:
        cs = S['classes'][c]
        if 'best_rule' not in cs or FV not in vehicles:
            continue
        br = cs['vehicles'][cs['best_rule']]['fail_rate']
        pr = cs['paired'][cs['best_rule']]
        if br >= 0.10 and br - cs['vehicles'][FV]['fail_rate'] >= 0.05 and pr['better'] > pr['worse'] and pr['p'] < 0.01:
            g3.append(c)
    V['G3_reported'] = g3
    p2_bad = []
    for c in classes:
        cs = S['classes'][c]
        if FV not in vehicles or not cs['n']:
            continue
        fsr = cs['vehicles'][FV]['fail_rate']
        pr = cs['paired']['normal']
        sig = pr['worse'] > pr['better'] and pr['p'] < 0.05
        over = fsr - cs['vehicles']['normal']['fail_rate'] > 0.01
        over_b = FB in vehicles and fsr - cs['vehicles'][FB]['fail_rate'] > 0.01
        V.setdefault('P2_detail', {})[c] = dict(**pr, fs=fsr, normal=cs['vehicles']['normal']['fail_rate'],
                                               fb=cs['vehicles'][FB]['fail_rate'] if FB in vehicles else None,
                                               significant=sig, over_1pt=over, over_1pt_fb=over_b)
        if sig or over:
            p2_bad.append(c)
        if over_b:
            V.setdefault('G4b_failed', []).append(c)
    V['P2'] = not p2_bad
    V['P2_failed'] = p2_bad
    V['G4b_reported'] = not V.get('G4b_failed')
    ph = S['classes'].get('benign', {}).get('phantom')
    if ph:
        bad = [kk for kk, x in ph.items() if (x['worse'] > x['better'] and x['p'] < 0.05) or x['fs_rate'] - x['rule_rate'] > 0.01]
        V['P3'] = not bad
        V['P3_failed_at'] = ['-%d m/s^2' % kk for kk in bad]
    else:
        V['P3'] = False
    hz_pool = sum(S['classes'][c]['fs']['hazard_events'] for c in IN_CAT if c in S['classes'] and 'fs' in S['classes'][c])
    m_pool = sum(S['classes'][c]['fs']['matched'] for c in IN_CAT if c in S['classes'] and 'fs' in S['classes'][c])
    per = {c: S['classes'][c]['fs']['match_rate'] for c in IN_CAT if c in S['classes'] and 'fs' in S['classes'][c]}
    V['G1'] = hz_pool > 0 and m_pool / hz_pool >= 0.80 and all(x >= 0.60 for x in per.values())
    V['G1_detail'] = dict(pooled=m_pool / max(1, hz_pool), hazard_events=hz_pool, matched=m_pool, per_class=per)
    all_d = [x for c in classes if 'fs' in S['classes'][c] for x in S['classes'][c]['fs']['err_d']]
    all_a = [x for c in classes if 'fs' in S['classes'][c] for x in S['classes'][c]['fs']['err_a']]
    V['G2'] = bool(all_d) and med(all_d) <= 0.02 and med(all_a) <= 1.0
    V['G2_detail'] = dict(err_d_med=med(all_d), err_a_med=med(all_a), events=len(all_d))
    fm_t = sum(S['classes'][c].get('false_match', {}).get('false_match', 0) for c in classes)
    ap_t = sum(S['classes'][c].get('false_match', {}).get('applied', 0) for c in classes)
    hp_t = sum(S['classes'][c].get('false_match', {}).get('helped', 0) for c in classes)
    V['G5'] = ap_t > 0 and fm_t / ap_t <= 0.05 and fm_t / ap_t < hp_t / ap_t
    V['G5_detail'] = dict(applied=ap_t, false_match=fm_t, helped=hp_t, rate=fm_t / max(1, ap_t), helped_rate=hp_t / max(1, ap_t))
    # the check: no tick of the Python loop did more than the C step's worst case (history of 51
    # ticks, a hazard of 25 zones); runs written before the counters existed have none
    fsr = [r for r in rows if r['vehicle'] in (FV, FB)]
    mh = max((r['max_hist'] for r in fsr if 'max_hist' in r), default=None)
    mz = max((r['max_nz'] for r in fsr if 'max_nz' in r), default=None)
    V['check'] = bool(fsr) and all('max_hist' in r and 'max_nz' in r for r in fsr) and mh <= 51 and mz <= 25
    V['check_detail'] = dict(max_hist=mh, max_nz=mz, runs=sum('max_hist' in r for r in fsr), of=len(fsr))
    # CRITERIA-3: the brief's v2 rule (P1-P3), its standing match-rate rule (G1) and the check
    # decide; CRITERIA-2's G2, G5 and G4's comparison with foresight-brake are reported
    V['GO'] = all(V[k] for k in ('P1', 'P2', 'P3', 'G1', 'check'))
    V['incomplete_scenarios'] = incomplete
    S['verdict'] = V
    for c in classes:
        if 'fs' in S['classes'][c]:
            S['classes'][c]['fs'].pop('err_d')
            S['classes'][c]['fs'].pop('err_a')

    # ---------------------------------------------------------------- markdown
    def fv(c, v):
        x = S['classes'][c]['vehicles'][v]
        return f'{x["fail"]} ({pct(x["fail_rate"])})'

    md += ['## The numbers (primary timing, held-out seeds)', '',
           'Match rate: hazard events in which the reflex was applied at once. False-match rate: scenarios with an '
           'applied reflex in which braking on the same hazards (foresight-brake) did better. Fallback rate: hazard '
           'events in which it was not (the loop braked, or kept the AI\'s command for a hazard not in the path or one '
           'the AI tracks). Failures: collisions, spins, leaving the road. Phantom braking (class benign): at or below '
           '-5 m/s^2 (and -3 m/s^2) for at least 20 ms, for a pedestrian who never enters the path.', '',
           '| class | n | match rate | false-match rate | fallback rate | AI alone fails | best brake rule fails | '
           'foresight fails | oracle fails | foresight vs best rule: worse / better, p |',
           '|---|---|---|---|---|---|---|---|---|---|']
    for c in classes:
        cs = S['classes'][c]
        if FV not in vehicles or not cs['n']:
            continue
        f_ = cs.get('fs', {})
        fm = cs.get('false_match', {})
        br = cs.get('best_rule')
        pr = cs['paired'][br] if br else None
        md.append(f'| {c} | {cs["n"]} | {pct(f_.get("match_rate"))} ({f_.get("matched")}/{f_.get("hazard_events")}) | '
                  f'{pct(fm.get("rate"))} ({fm.get("false_match")}/{fm.get("applied")}) | {pct(f_.get("fallback_rate"))} | '
                  f'{fv(c, "normal")} | {fv(c, br)}, {br} | {fv(c, FV)} | {fv(c, "oracle") if "oracle" in vehicles else "-"} | '
                  f'{pr["worse"]} / {pr["better"]}, p = {pr["p"]:.2g} |')
    md.append('')
    if ph:
        cs = S['classes']['benign']
        n = cs['n']
        md += ['Phantom braking, class benign (' + str(n) + ' scenarios; best brake rule chosen per threshold after the run):', '',
               '| threshold | AI alone | best brake rule | foresight | oracle | foresight vs best rule: worse / better, p |',
               '|---|---|---|---|---|---|']
        for kk in (5, 3):
            x = ph[kk]
            row = lambda v: f'{cs["vehicles"][v]["ph%d" % kk]} ({pct(cs["vehicles"][v]["ph%d" % kk] / n)})'
            md.append(f'| -{kk} m/s^2 | {row("normal")} | {row(x["best"])}, {x["best"]} | {row(FV)} | '
                      f'{row("oracle") if "oracle" in vehicles else "-"} | {x["worse"]} / {x["better"]}, p = {x["p"]:.2g} |')
        md.append('')
    yes = lambda b: 'pass' if b else 'FAIL'
    P1d = V.get('P1_detail', {})
    md += ['## Verdict against CRITERIA-3.md', '',
           f'- P1 beats the best brake rule (child or object, p < 0.05): {yes(V["P1"])} ' +
           '; '.join(f'{c}: {d["worse"]} worse / {d["better"]} better than {d["rule"]}, p = {d["p"]:.2g}' for c, d in P1d.items()),
           f'- P2 no worse than the AI alone in any class: {yes(V["P2"])}' + (f' (fails in {V["P2_failed"]})' if V['P2_failed'] else ''),
           f'- P3 phantom braking no worse than the best brake rule: {yes(V["P3"])}' + (f' (fails at {V.get("P3_failed_at")})' if V.get('P3_failed_at') else ''),
           f'- G1 match rate: {yes(V["G1"])} (pooled {pct(V["G1_detail"]["pooled"])}; ' +
           ', '.join(f'{c} {pct(x)}' for c, x in V['G1_detail']['per_class'].items()) + ')',
           f'- check, the loop within its bound: {yes(V["check"])} (longest history {V["check_detail"]["max_hist"]} ticks of 51, '
           f'widest hazard {V["check_detail"]["max_nz"]} zones of 25, over {V["check_detail"]["runs"]} of {V["check_detail"]["of"]} runs)',
           f'- reported with CRITERIA-2\'s bar, not deciding: G2 agreement: {yes(V["G2"])} (median steering {_r(V["G2_detail"]["err_d_med"])} rad, acceleration '
           f'{_r(V["G2_detail"]["err_a_med"], 2)} m/s^2, over {V["G2_detail"]["events"]} events)',
           f'- reported with CRITERIA-2\'s bar, not deciding: G4 against foresight-brake (at most 1 point worse in every class): '
           f'{yes(V["G4b_reported"])}' + (f' (fails in {V["G4b_failed"]})' if V.get('G4b_failed') else ''),
           f'- reported with CRITERIA-2\'s bar, not deciding: G5 false matches: {yes(V["G5"])} (rate {pct(V["G5_detail"]["rate"])}, helped {pct(V["G5_detail"]["helped_rate"])})',
           f'- reported, not a criterion: CRITERIA-2\'s G3 (5 points at p < 0.01) would pass in {g3 or "no class"}',
           f'- **{"GO" if V["GO"] else "NO-GO"}**', '']
    if incomplete:
        md += [f'(Scenarios missing a vehicle and left out: {incomplete}.)', '']
    md += ['## P2 in detail: foresight against the AI alone and foresight-brake', '',
           '| class | n | foresight | AI alone | worse / better, p | foresight-brake |', '|---|---|---|---|---|---|']
    for c, d in V.get('P2_detail', {}).items():
        md.append(f'| {c} | {S["classes"][c]["n"]} | {pct(d["fs"])} | {pct(d["normal"])} | {d["worse"]} / {d["better"]}, p = {d["p"]:.2g} | '
                  f'{pct(d["fb"])} |')
    md.append('')
    md += ['## Failures by vehicle, with 95% Wilson intervals', '',
           '| class | n | ' + ' | '.join(vehicles) + ' |', '|---|---|' + '---|' * len(vehicles)]
    for c in classes:
        cs = S['classes'][c]
        md.append(f'| {c} | {cs["n"]} | ' + ' | '.join(pci(cs['vehicles'][v]['fail'], cs['n']) for v in vehicles) + ' |')
    md += ['', 'How they ended:', '']
    for c in classes:
        md.append(f'- {c}: ' + '; '.join(f'{v} {S["classes"][c]["vehicles"][v]["ends"]}' for v in vehicles))
    md.append('')
    if 'benign' in S['classes']:
        cs = S['classes']['benign']
        n = cs['n']
        md += ['## Phantom braking by vehicle (class benign)', '',
               '| vehicle | at -5 m/s^2 [95%] | at -3 m/s^2 [95%] | speed lost, median / p90 (m/s) |', '|---|---|---|---|']
        for v in vehicles:
            x = cs['vehicles'][v]
            md.append(f'| {v} | {pci(x["ph5"], n)} | {pci(x["ph3"], n)} | {_r(x["loss_med"], 2)} / {_r(x["loss_p90"], 2)} |')
        md.append('')
    if FV in vehicles:
        md += ['## Every class: foresight against every other vehicle (paired, exact McNemar: worse / better, p)', '',
               '| class | n | ' + ' | '.join(v for v in vehicles if v != FV) + ' |', '|---|---|' + '---|' * (len(vehicles) - 1)]
        for c in classes:
            cs = S['classes'][c]
            md.append(f'| {c} | {cs["n"]} | ' + ' | '.join(
                f'{cs["paired"][v]["worse"]} / {cs["paired"][v]["better"]}, {cs["paired"][v]["p"]:.2g}' for v in vehicles if v != FV) + ' |')
        md.append('')
        md += ['## Did foresight act differently?', '',
               'Tick by tick on the same seed: a tick differs from a vehicle when the applied steering differs by more than '
               '0.01 rad or the acceleration demand by more than 1 m/s^2 (or that vehicle had already failed). "Both": the '
               'AI alone and the class\'s best brake rule. Ticks by mode: 0 the AI\'s command, 1 the reflex, 2 full braking '
               'outside the reflex, 3 the AI\'s command for a hazard outside the reflex, 5 the controlled stop.', '',
               '| class | scenarios | with the reflex applied | reflex differed from both (scenarios) | reflex ticks that differed from both | '
               'first reflex tick differed from both | any intervention differed from both (scenarios) | ticks by mode 1 / 2 / 3 / 5 |',
               '|---|---|---|---|---|---|---|---|']
        for c in classes:
            dd = S['classes'][c].get('differed')
            if not dd:
                continue
            t_ = dd['ticks']
            md.append(f'| {c} | {dd["scenarios"]} | {dd["applied"]} | {dd["differed"]} ({pct(dd["differed"] / max(1, dd["applied"]))}) | '
                      f'{dd["ans_ticks_differed"]} of {dd["ans_ticks"]} ({pct(dd["ans_ticks_differed"] / max(1, dd["ans_ticks"]))}) | '
                      f'{dd["first_tick_differed"]} of {dd["applied"]} | {dd["any_intervention_differed"]} ({pct(dd["any_intervention_differed"] / max(1, dd["scenarios"]))}) | '
                      f'{t_["1"]} / {t_["2"]} / {t_["3"]} / {t_["5"]} |')
        md.append('')
        md += ['## Foresight\'s hazard events', '',
               '| class | hazard events | reflex at once [95%] | braked at once | AI\'s command at once | in the path at onset | '
               'reflex share of event ticks | false triggers (per km) | futures / samples per cycle (median) | fit residual steering / acceleration |',
               '|---|---|---|---|---|---|---|---|---|---|']
        for c in classes:
            f_ = S['classes'][c].get('fs')
            if not f_:
                continue
            md.append(f'| {c} | {f_["hazard_events"]} | {pci(f_["matched"], f_["hazard_events"])} | {f_["first"]["brake"]} | '
                      f'{f_["first"]["hold"]} | {f_["inpath0"]} | {pct(f_["reflex_tick_share"])} | {f_["false_triggers"]} '
                      f'({_r(f_["false_per_km"], 2)}) | {_r(f_["futures_med"], 0)} / {_r(f_["samples_med"], 0)} | '
                      f'{_r(f_["rmse_d_med"])} / {_r(f_["rmse_a_med"], 2)} |')
        md.append('')
    if FB in vehicles:
        md += ['## False matches (foresight against foresight-brake)', '',
               '| class | scenarios with the reflex applied | false match | rate | answer helped | rate |', '|---|---|---|---|---|---|']
        for c in classes:
            fm = S['classes'][c].get('false_match')
            if fm:
                md.append(f'| {c} | {fm["applied"]} | {fm["false_match"]} | {pct(fm["rate"])} | {fm["helped"]} | {pct(fm["helped_rate"])} |')
        g5 = V['G5_detail']
        md += [f'| all | {g5["applied"]} | {g5["false_match"]} | {pct(g5["rate"])} | {g5["helped"]} | {pct(g5["helped_rate"])} |', '']
        lst = [dict(cls=c, **x) for c in classes for x in S['classes'][c].get('false_match', {}).get('listing', [])]
        md.append(f'False-match scenarios ({len(lst)}):')
        md += [f'- {x}' for x in lst[:80]]
        md.append('')
    md += ['## Reaction time, stopping distance, impact speed', '',
           '| class | vehicle | reaction ms (median) | brake ms | steer ms | stopping distance m | impact m/s (collisions) |',
           '|---|---|---|---|---|---|---|']
    for c in classes:
        for v in vehicles:
            x = S['classes'][c]['vehicles'][v]
            md.append(f'| {c} | {v} | {_ms(x["react_med"])} | {_ms(x["react_brake_med"])} | {_ms(x["react_steer_med"])} | '
                      f'{_r(x["stop_dist_med"], 1)} | {_r(x["impact_mean"], 1)} |')
    md.append('')
    lst = []
    for c in classes:
        br = S['classes'][c].get('best_rule')
        for k in K[c]:
            d = by[k]
            if FV in d and failed(d[FV]) and not failed(d['normal']) and br and not failed(d[br]):
                lst.append(dict(cls=c, seed=k[1], end=d[FV]['end'], impact=round(d[FV]['impact'], 2), detail=d[FV].get('detail')))
    S['fs_fails_others_ok'] = lst
    md.append(f'Scenarios where foresight fails and both the AI alone and the best brake rule do not: {len(lst)}')
    md += [f'- {x}' for x in lst[:60]]
    text = '\n'.join(md)
    print(text)
    if a.md:
        with open(a.md, 'w') as f:
            f.write(text + '\n')
    if a.json:
        with open(a.json, 'w') as f:
            json.dump(S, f, indent=1, default=float)
