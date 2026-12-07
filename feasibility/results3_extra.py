"""Tables added to RESULTS-3.md after the freeze, at the user's request of 30 November
(notes/brief.md): the headline table with agreement and false matches against their CRITERIA-2
bars, phantom braking of every vehicle at both thresholds, and foresight's failure modes with an
example seed each. They use the frozen report's own definitions (report3.py, evaluate.py) and
decide nothing: the verdict is report3.py's.

From feasibility/:
  python3 results3_extra.py need RESULTS.jsonl[.gz]       (the scenarios worth re-running)
  python3 results3_extra.py trace [--workers=N] RESULTS.jsonl[.gz] CLASS:SEED ... > traces.jsonl
      (re-runs foresight alone on those scenarios, checks that it ends as recorded, and prints
      what its loop did, one JSON line each)
  python3 results3_extra.py tables RESULTS.jsonl[.gz] REPORT.json [traces.jsonl] > extra.md
"""
import gzip
import json
import math
import sys
from collections import defaultdict

import numpy as np

from evaluate import VEHICLES, collided, failed, wilson
from report3 import FB, FV, better, hazard_events, paired, phantom
from fs import scenarios

# ------------------------------------------------------------------ foresight's failure modes
# Every failure of foresight gets exactly one mode, the first that applies. "The hazard event" is
# foresight's first hazard event (CRITERIA-3: from the moment the hazard could first be sensed).
MODES = [
    ('no-reflex', 'slip or gust: foresight has no reflex there and is the AI alone; the failure is the AI\'s own'),
    ('unseen', 'no hazard event before the failure: the range zones never showed the hazard to the loop in time, and the reflex never acted on it'),
    ('other-obstacle', 'it hit something other than the hazard (a parked car, the oncoming car), left the road or spun'),
    ('ai-dead', 'the hazard was first seen while the AI was silent (class kill): the controlled stop, with full braking only for a hazard in the path'),
    ('outside-corridor', 'first seen outside the corridor: the reflex steered, but braked no harder than the AI until the hazard was in the corridor'),
    ('in-path-weaker', 'in the path from the start, so the reflex could brake; full braking on the same hazard (foresight-brake) did better'),
    ('in-path-late', 'in the path from the start, so the reflex could brake; full braking on the same hazard did no better'),
    ('outside-envelope', 'outside the reflex\'s envelope from the start: full braking, or the AI\'s command for a hazard not in the path or tracked'),
    ('other', 'none of the above'),
]


def first_event(r):
    """Foresight's first hazard event that started before its failure (None if there is none)."""
    hz, _ = hazard_events(r)
    hz = [e for e in hz if e['t_on'] <= r['t_end'] + 1e-9]
    return min(hz, key=lambda e: e['t_on']) if hz else None


def mode(cls, f, fb):
    """The failure mode of foresight's run f (fb: foresight-brake on the same seed)."""
    if cls in ('slip', 'gust'):
        return 'no-reflex'
    e = first_event(f)
    if e is None:
        return 'unseen'
    if f['end'] != 'object':
        return 'other-obstacle'
    if e['stall']:
        return 'ai-dead'
    if e['first'] == 'reflex' and not e['inpath0']:
        return 'outside-corridor'
    if e['first'] == 'reflex' and e['inpath0']:
        return 'in-path-weaker' if better(fb, f) else 'in-path-late'
    if e['first'] in ('brake', 'hold'):
        return 'outside-envelope'
    return 'other'


# ------------------------------------------------------------------ helpers
def load(path):
    op = gzip.open if path.endswith('.gz') else open
    meta, by = None, defaultdict(dict)
    with op(path, 'rt') as f:
        for line in f:
            d = json.loads(line)
            if 'meta' in d:
                meta = d['meta']
            else:
                by[(d['cls'], d['seed'])][d['vehicle']] = d
    vehicles = [v for v in VEHICLES if any(v in d for d in by.values())]
    classes = [c for c in scenarios.CLASSES if any(k[0] == c for k in by)]
    keys = {c: sorted(k for k in by if k[0] == c and all(v in by[k] for v in vehicles)) for c in classes}
    return meta, by, vehicles, classes, keys


def pc(x, d=1):
    return '-' if x is None or (isinstance(x, float) and math.isnan(x)) else f'{100 * x:.{d}f}%'


def pv(p):
    return f'{p:.2g}'


def ci(k, n):
    lo, hi = wilson(k, n)
    return f'[{100 * lo:.1f}-{100 * hi:.1f}]' if n else ''


def met(b):
    return '**met**' if b else '**not met**'


def agreement(by, keys):
    """Per hazard event with the reflex applied: its agreement (report3's definition)."""
    ed, ea = [], []
    for k in keys:
        hz, _ = hazard_events(by[k][FV])
        ed += [e['err_d'] for e in hz if e.get('err_d') is not None]
        ea += [e['err_a'] for e in hz if e.get('err_a') is not None]
    return ed, ea


# ------------------------------------------------------------------ tables
def headline(J, by, classes, keys):
    V, C = J['verdict'], J['classes']
    out = ['| class | n | match rate | fallback rate | false-match rate (answer helped) | agreement with the network: '
           'median difference, steering / acceleration (events) | AI alone fails | best brake rule fails | '
           'foresight fails | oracle fails | foresight vs best rule: worse / better, p |',
           '|' + '---|' * 11]
    all_d, all_a = [], []
    for c in classes:
        cs = C[c]
        fs, fmx, vv = cs.get('fs', {}), cs.get('false_match', {}), cs['vehicles']
        n = cs['n']
        assert n == len(keys[c])
        ed, ea = agreement(by, keys[c])
        all_d += ed
        all_a += ea
        hz = fs.get('hazard_events', 0)
        match = f"{pc(fs['match_rate'])} ({fs['matched']}/{hz})" if hz else '- (no hazard events)'
        fall = pc(fs['fallback_rate']) if hz else '-'
        fm = (f"{pc(fmx['rate'])} ({fmx['false_match']}/{fmx['applied']}; helped {pc(fmx['helped_rate'])})"
              if fmx.get('applied') else '- (no reflex applied)')
        ag = f'{np.median(ed):.3f} rad / {np.median(ea):.2f} m/s^2 ({len(ed)})' if ed else '-'
        br = cs['best_rule']
        pb = cs['paired'][br]

        def fl(v):
            return f"{vv[v]['fail']} ({pc(vv[v]['fail_rate'])})"
        out.append(f"| {c} | {n} | {match} | {fall} | {fm} | {ag} | {fl('normal')} | {fl(br)}, {br} | "
                   f"{fl(FV)} | {fl('oracle')} | {pb['worse']} / {pb['better']}, p = {pv(pb['p'])} |")
    g1, g2, g5 = V['G1_detail'], V['G2_detail'], V['G5_detail']
    # the pooled agreement must be report3's own
    assert len(all_d) == g2['events'] and abs(float(np.median(all_d)) - g2['err_d_med']) < 1e-12
    assert abs(float(np.median(all_a)) - g2['err_a_med']) < 1e-12
    n_all = sum(C[c]['n'] for c in classes)
    out.append(f"| **all classes** | {n_all} | {pc(g1['pooled'])} ({g1['matched']}/{g1['hazard_events']}), child, object "
               f"and benign pooled | | {pc(g5['rate'])} ({g5['false_match']}/{g5['applied']}; helped "
               f"{pc(g5['helped_rate'])}) | {g2['err_d_med']:.3f} rad / {g2['err_a_med']:.2f} m/s^2 ({g2['events']}) | | | | | |")
    p1 = V['P1_detail']
    out.append('| **bar** | | G1 (CRITERIA-2\'s bar, deciding): at least 80% pooled and 60% in each of child, object, '
               f"benign: {met(V['G1'])} | | G5 (CRITERIA-2, reported, not deciding): at most 5% pooled and below "
               f"\"answer helped\": {met(V['G5'])} | G2 (CRITERIA-2, reported, not deciding): at most 0.02 rad and "
               f"1.0 m/s^2: {met(V['G2'])} | | | P2 (deciding): in no class significantly or more than 1 point "
               f"worse than the AI alone: {met(V['P2'])} | | P1 (deciding): better than the best rule in child or "
               f"object at p < 0.05: {met(V['P1'])} |")
    return '\n'.join(out)


def phantom_table(J, by, keys, vehicles):
    """Class benign: every vehicle at both thresholds, with foresight's paired comparison."""
    cs = J['classes']['benign']
    n = cs['n']
    k = keys['benign']
    best = {kk: cs['phantom'][str(kk)]['best'] if str(kk) in cs['phantom'] else cs['phantom'][kk]['best'] for kk in (5, 3)}
    out = ['| vehicle | at -5 m/s^2 [95%] | foresight vs it at -5: worse / better, p | at -3 m/s^2 [95%] | '
           'foresight vs it at -3: worse / better, p | speed lost, median / p90 (m/s) |', '|' + '---|' * 6]
    for v in vehicles:
        vv = cs['vehicles'][v]
        cells = []
        for kk in (5, 3):
            c = vv['ph%d' % kk]
            assert c == sum(phantom(by[x][v], kk) for x in k)
            tag = f' (best rule at -{kk})' if best[kk] == v else ''
            cells.append(f'{c} ({pc(c / n)}) {ci(c, n)}{tag}')
            if v == FV:
                cells.append('-')
            else:
                w, b, p = paired(by, k, FV, v, lambda r, kk=kk: phantom(r, kk))
                cells.append(f'{w} / {b}, p = {pv(p)}')
        name = f'**{v}**' if v == FV else v
        out.append(f"| {name} | {cells[0]} | {cells[1]} | {cells[2]} | {cells[3]} | {vv['loss_med']:.2f} / {vv['loss_p90']:.2f} |")
    return '\n'.join(out), n


def failure_modes(by, classes, keys):
    rows = defaultdict(list)
    for c in classes:
        for k in keys[c]:
            f = by[k][FV]
            if failed(f):
                rows[mode(c, f, by[k][FB])].append(k)
    cls_cols = [c for c in classes]
    out = ['| mode | what happened | ' + ' | '.join(cls_cols) + ' | total | AI alone also failed | oracle also failed | '
           'foresight-brake did better | example seed |', '|' + '---|' * (len(cls_cols) + 7)]
    ex = {}
    for m, desc in MODES:
        ks = rows.get(m, [])
        if not ks:
            continue
        cnt = [sum(1 for k in ks if k[0] == c) for c in cls_cols]
        ai = sum(failed(by[k]['normal']) for k in ks)
        orc = sum(failed(by[k]['oracle']) for k in ks)
        fbb = sum(better(by[k][FB], by[k][FV]) for k in ks)
        e = min(ks, key=lambda k: k[1])
        ex[m] = e
        out.append(f'| {m} | {desc} | ' + ' | '.join(str(x) if x else '' for x in cnt) +
                   f' | {len(ks)} | {ai} | {orc} | {fbb} | {e[0]} {e[1]} |')
    tot = [sum(1 for m in rows for k in rows[m] if k[0] == c) for c in cls_cols]
    out.append('| **all** | | ' + ' | '.join(str(x) for x in tot) + f' | {sum(tot)} | | | | |')
    return '\n'.join(out), ex, rows


def phantom_split(by, keys):
    """Foresight's phantom braking in class benign: shared with the AI alone, or foresight's own."""
    out = {}
    for kk in (5, 3):
        fs = [k for k in keys['benign'] if phantom(by[k][FV], kk)]
        own = [k for k in fs if not phantom(by[k]['normal'], kk)]
        out[kk] = dict(total=len(fs), shared=len(fs) - len(own), own=own)
    return out


def claims(J):
    """For every condition, the wording a public claim must use (the wording that was tested),
    with its numbers."""
    V, C = J['verdict'], J['classes']
    out = []
    for c in ('child', 'object'):
        d = V['P1_detail'][c]
        fs, rl, n = C[c]['vehicles'][FV], C[c]['vehicles'][d['rule']], C[c]['n']
        out.append(f"- **P1, class {c}** ({'passed' if d['ok'] else 'not passed'}): \"In class {c}, foresight failed in "
                   f"{fs['fail']} of {n} scenarios ({pc(fs['fail_rate'])}); the best of the five brake rules for that class, "
                   f"chosen after the run ({d['rule']}), failed in {rl['fail']} ({pc(rl['fail_rate'])}); on the same seeds "
                   f"only foresight failed in {d['worse']} and only the rule in {d['better']} (exact two-sided McNemar "
                   f"p = {pv(d['p'])}).\"" + ('' if d['ok'] else ' Not a win: p is not below 0.05' +
                                              (' and foresight did not fail less often.' if d['better'] <= d['worse'] else '.')))
    p2 = V['P2_detail']
    worst = max(p2, key=lambda c: p2[c]['fs'] - p2[c]['normal'])
    w = p2[worst]
    out.append(f"- **P2** ({'passed' if V['P2'] else 'not passed: ' + ', '.join(V['P2_failed'])}): \"In no class did foresight "
               "fail significantly more often than the AI alone (exact two-sided McNemar, p < 0.05), nor more than "
               "1 percentage point more often.\" Not \"no worse than the AI alone\". The largest difference, foresight "
               f"less the AI alone: class {worst}, {pc(w['fs'])} against {pc(w['normal'])} "
               f"({100 * (w['fs'] - w['normal']):+.1f} points; {w['worse']} worse / {w['better']} better, p = {pv(w['p'])}).")
    ph = C['benign']['phantom']
    for kk in ('5', '3'):
        x = ph.get(kk) or ph.get(int(kk))
        ok = f'-{kk} m/s^2' not in V.get('P3_failed_at', [])
        out.append(f"- **P3 at -{kk} m/s^2** ({'passed' if ok else 'not passed'}): "
                   f"\"Foresight braked at or below -{kk} m/s^2 for 20 ms or more in {pc(x['fs_rate'])} of the benign "
                   f"scenarios, the best of the five brake rules at this threshold ({x['best']}) in {pc(x['rule_rate'])}: "
                   f"not significantly more often (exact two-sided McNemar p = {pv(x['p'])}) and "
                   f"{100 * (x['fs_rate'] - x['rule_rate']):+.1f} points (CRITERIA-3 allows at most +1).\" "
                   "Not \"no worse than the best brake rule\".")
    g1 = V['G1_detail']
    out.append(f"- **G1** ({'passed' if V['G1'] else 'not passed'}): \"The reflex was applied at the first tick of "
               f"{pc(g1['pooled'])} of the hazard events in child, object and benign pooled (" +
               ', '.join(f'{c} {pc(x)}' for c, x in g1['per_class'].items()) + ")\" (bar: 80% pooled, 60% each).")
    ck = V['check_detail']
    out.append(f"- **Check** ({'passed' if V['check'] else 'not passed'}): \"No tick of the simulated loop did more work "
               f"than the timed worst case: at most {ck['max_hist']} ticks of history (bound 51) and {ck['max_nz']} zones "
               f"(bound 25), in all {ck['runs']} runs of foresight and foresight-brake.\"")
    g2 = V['G2_detail']
    out.append(f"- **G2 agreement** (reported, not deciding; {'meets' if V['G2'] else 'does not meet'} CRITERIA-2's bar): "
               f"\"While the reflex was applied, its command differed from the network's on live perception by a "
               f"median {g2['err_d_med']:.3f} rad of steering (CRITERIA-2's bar: 0.02) and {g2['err_a_med']:.2f} m/s^2 of "
               f"acceleration (bar: 1.0), over {g2['events']} hazard events.\"")
    g5 = V['G5_detail']
    out.append(f"- **G5 false matches** (reported, not deciding; {'meets' if V['G5'] else 'does not meet'} CRITERIA-2's bar): "
               f"\"In {pc(g5['rate'])} of the scenarios with the reflex applied, full braking on the same hazards would have "
               f"done better (bar: at most 5%, and below the {pc(g5['helped_rate'])} in which the reflex did better than "
               "full braking).\"")
    gb = V.get('G4b_failed') or []
    out.append(f"- **G4, second half** (reported, not deciding): foresight failed more than 1 point more often than "
               f"foresight-brake in {', '.join(gb) if gb else 'no class'}.")
    g3 = V.get('G3_reported') or []
    out.append(f"- **G3** (CRITERIA-2's 5 points at p < 0.01, reported, not deciding): met in {', '.join(g3) if g3 else 'no class'}.")
    return out


CAP = {1000: 0.195, 600: 0.115, 400: 0.075, 300: 0.055}     # CRITERIA-3: 80% power for 4 points up to this


def disagreement(J):
    """The share of paired scenarios that disagreed in each decisive comparison, against the share
    up to which CRITERIA-3's sizes give 80% power for a 4-point difference."""
    V, C = J['verdict'], J['classes']
    rows = []
    for c in ('child', 'object'):
        d = V['P1_detail'][c]
        rows.append(('P1', c, f"best rule ({d['rule']})", d['worse'] + d['better'], C[c]['n']))
    for c, d in V['P2_detail'].items():
        rows.append(('P2', c, 'AI alone', d['worse'] + d['better'], C[c]['n']))
    for kk in ('5', '3'):
        x = C['benign']['phantom'].get(kk) or C['benign']['phantom'].get(int(kk))
        rows.append(('P3', f'benign -{kk} m/s^2', f"best rule ({x['best']})", x['worse'] + x['better'], C['benign']['n']))
    out = ['| test | class | against | n | pairs that disagreed | share | up to which 4 points has 80% power |',
           '|' + '---|' * 7]
    for t, c, a, k, n in rows:
        cap = CAP.get(n)
        out.append(f"| {t} | {c} | {a} | {n} | {k} | {pc(k / n)} | " +
                   (f"{pc(cap)} ({'within' if k / n <= cap else 'above'})" if cap else 'none stated') + ' |')
    return '\n'.join(out)


def margins(J):
    """The 1-point margins of P2, P3 and G4's second half in whole scenarios. report3.py compares
    rates in floating point ("rate difference > 0.01"), which counts a difference of exactly
    1 percentage point (10 of 1000) as more than 1 point for most counts; CRITERIA-3's wording ("not
    more than 1 percentage point") passes it. Lists every comparison that sits exactly on 1 point."""
    C, out = J['classes'], []
    for c, cs in C.items():
        n, vv = cs['n'], cs['vehicles']
        for other, tag in (('normal', 'P2'), (FB, 'G4b')):
            d = vv[FV]['fail'] - vv[other]['fail']
            out.append((tag, c, d, n, 100 * d > n, vv[FV]['fail_rate'] - vv[other]['fail_rate'] > 0.01))
    ph = C.get('benign', {}).get('phantom', {})
    for kk, x in ph.items():
        n = C['benign']['n']
        d = C['benign']['vehicles'][FV][f'ph{kk}'] - C['benign']['vehicles'][x['best']][f'ph{kk}']
        out.append(('P3', f'benign -{kk}', d, n, 100 * d > n, x['fs_rate'] - x['rule_rate'] > 0.01))
    return out


def needed(by, classes, keys):
    """The scenarios to re-run: each mode's example, every failure first seen outside the
    corridor, and every phantom braking of foresight's own."""
    _, ex, rows = failure_modes(by, classes, keys)
    sp = phantom_split(by, keys)
    toks = [f'{k[0]}:{k[1]}' for k in ex.values()]
    toks += [f'{k[0]}:{k[1]}' for k in rows.get('outside-corridor', [])]
    toks += [f'{k[0]}:{k[1]}' for kk in (5, 3) for k in sp[kk]['own']]
    return list(dict.fromkeys(toks))


def tables(results, report, traces=None):
    J = json.load(open(report))
    meta, by, vehicles, classes, keys = load(results)
    print('## The numbers the brief asks for (held-out seeds)\n')
    print(headline(J, by, classes, keys))
    t, n = phantom_table(J, by, keys, vehicles)
    print(f'\n## Phantom braking, every vehicle (class benign, {n} scenarios)\n')
    print(t)
    sp = phantom_split(by, keys)
    print()
    for kk in (5, 3):
        s = sp[kk]
        print(f"phantom at -{kk}: foresight {s['total']}, the AI alone too in {s['shared']}, foresight's own "
              f"{len(s['own'])}: {[k[1] for k in s['own']]}")
    print('\n## Wording for public claims\n')
    print('\n'.join(claims(J)))
    mg = margins(J)
    edge = [m for m in mg if m[4] != m[5]]
    print('\n1-point margins (whole scenarios): ' + '; '.join(f'{m[0]} {m[1]} {m[2]:+d} of {m[3]}' for m in mg))
    print('exactly on 1 point, where report3 and the wording disagree: ' + (str(edge) if edge else 'none'))
    print('\n## Disagreement and power\n')
    print(disagreement(J))
    print()
    for c in ('slip', 'gust'):
        if c in keys:
            ks = keys[c]
            act = sum(1 for k in ks if any(int(m) != 0 and v for m, v in by[k][FV].get('cmp', {}).get('ticks', {}).items()))
            same = sum(1 for k in ks if by[k][FV]['end'] == by[k]['normal']['end']
                       and abs(by[k][FV]['impact'] - by[k]['normal']['impact']) < 1e-9
                       and abs(by[k][FV]['v_min'] - by[k]['normal']['v_min']) < 1e-9)
            print(f'scope check, {c}: {len(ks)} scenarios; foresight\'s loop did anything but the AI\'s command in {act}; '
                  f'same end, impact speed and lowest speed as the AI alone in {same}')
    t, ex, rows = failure_modes(by, classes, keys)
    print('\n## Failure modes\n')
    print(t)
    print('\nfailures by mode: ' + json.dumps({m: [f'{k[0]}:{k[1]}' for k in ks] for m, ks in rows.items()}))
    if traces is None:
        return
    TR = {}
    for line in open(traces):
        tr = json.loads(line)
        TR[(tr['cls'], tr['seed'])] = tr
    bad = [k for k, tr in TR.items() if not tr['as_recorded']]
    print(f'\nre-runs: {len(TR)}, ending other than recorded: {bad}')
    print('\n### Examples\n')
    for m, _ in MODES:
        if m in ex:
            k = ex[m]
            print(f'- **{m}**: ' + describe(TR[k], by[k], J['classes'][k[0]]['best_rule']))
    oc_all = [TR[k] for k in rows.get('outside-corridor', []) if k in TR]
    for c in classes:
        oc = [t for t in oc_all if t['cls'] == c]
        if not oc:
            continue
        out0 = [t['first_event']['outside'] for t in oc]
        seen = sum(1 for t in oc if t.get('in_corridor') and t['in_corridor']['mode'] in (1, 2, 3))
        never = sum(1 for t in oc if not t.get('in_corridor'))
        side = sum(1 for t in oc if not t.get('in_corridor') and t.get('at_end', {}).get('gap', 1.0) < 0)
        wh = sum(1 for t in oc if t['withheld_ticks'] > 0)
        ap = sum(1 for t in oc if t['applied_ticks'] > 0)
        q = np.percentile(out0, [25, 50, 75])
        print(f"\noutside-corridor, {c}, {len(oc)} re-run: first seen {np.min(out0):.2f} to {np.max(out0):.2f} m outside "
              f"the corridor (quartiles {q[0]:.2f} / {q[1]:.2f} / {q[2]:.2f}); within 0.5 m: {sum(x <= 0.5 for x in out0)}, "
              f"within 1.0 m: {sum(x <= 1.0 for x in out0)}; entered the corridor while the loop still saw it: {seen}; "
              f"when it no longer did: {len(oc) - seen - never}; never entered it: {never} (beside the vehicle at the "
              f"impact, so on its side: {side}); reflex braking "
              f"withheld at some tick: {wh}; reflex braking applied at some tick: {ap}")
    for kk in (5, 3):
        own = [TR[k] for k in sp[kk]['own'] if k in TR]
        if own:
            src = sum(1 for t in own if t.get(f'hard{kk}') and t[f'hard{kk}']['added'] == 0)
            print(f"\nphantom at -{kk}, foresight's own ({len(own)}): the AI's own command in {src}, braking the loop "
                  f"added in {len(own) - src}")
            print(f"- **phantom braking at -{kk} m/s^2, foresight's own**: " + describe_phantom(own[0], by[(own[0]['cls'], own[0]['seed'])], kk))


# ------------------------------------------------------------------ re-running one scenario
def trace_one(cls, seed, net):
    """Re-run foresight alone on one scenario and summarise what its loop did."""
    from fs import foresight2, reflex
    from fs.core import HALF_W
    from fs.drivers import Cfg
    from fs.world import DT, World
    last = {}
    if not getattr(reflex.Reflex, '_traced', False):
        ev0 = reflex.Reflex.eval

        def ev(self, z):
            d = ev0(self, z)
            reflex.Reflex._last['d'] = np.array(d, float)
            return d
        reflex.Reflex.eval = ev
        reflex.Reflex._traced = True
    reflex.Reflex._last = last
    scn = scenarios.make(cls, seed)
    cfg = Cfg(L=0.1, LF=0.1)
    cfg.stall_slots = scn.get('kill') is not None
    w = World(scn)
    d = foresight2.make2('foresight', net, scn, cfg)
    orig = d._fast
    T = []

    def fast(t, m):
        last.clear()
        md, u = orig(t, m)
        dd = last.get('d', np.array([np.nan, np.nan]))
        o = w.objs[0] if w.objs else None
        gap = (o.x - o.r - w.front()) if o is not None and o.exists else np.nan
        out = (abs(o.y - w.x[1]) - o.r - reflex.W_PATH) if o is not None and o.exists else np.nan
        T.append((t, md, u[0], u[1], d.cmd[0], d.cmd[1], dd[0], dd[1], gap, out, w.x[1], w.x[3]))
        return md, u
    d._fast = fast
    n = int(round(scn['T'] / DT))
    for k in range(n):
        t = k * DT
        m = w.sense()
        u = d.tick(t, m)
        w.step(u)
        if w.end:
            break
    A = np.array(T)
    t_, md, ua, uh, dd, gap, outc = A[:, 0], A[:, 1], A[:, 3], A[:, 5], A[:, 7], A[:, 8], A[:, 9]
    cand = [x for x in (w.t_det, w.t_zone) if x is not None]
    t_hz = min(cand) if cand else w.t_onset
    if t_hz is not None and w.t_onset is not None:
        t_hz = min(t_hz, w.t_onset)
    evs = [e for e in d.events if t_hz is not None and e['t_on'] >= t_hz - 1e-9]
    res = dict(cls=cls, seed=seed, end=w.end[0] if w.end else 'ok', t_end=round(w.end[1], 3) if w.end else None,
               impact=round(w.end[2], 2) if w.end else 0.0, detail=scn.get('detail'), vref=round(scn['vref'], 2),
               t_hz=t_hz, t_kill=(scn.get('kill') or {}).get('t_kill'), t_restart=(scn.get('kill') or {}).get('t_restart'))

    def at(tt):
        return int(np.argmin(np.abs(t_ - tt)))
    if evs:
        e = evs[0]
        i = at(e['t_on'])
        res['first_event'] = dict(t_on=e['t_on'], x0=round(e['x0'], 1), inpath0=e['inpath0'], first=e['first'],
                                  stall=e['stall'], gap=round(float(gap[i]), 1), outside=round(float(outc[i]), 2))
    after = t_ >= (t_hz if t_hz is not None else 1e9) - 1e-9
    refl = after & (md == 1)
    withheld = refl & (dd < -1.0) & (ua >= uh - 1e-9)
    applied = refl & (ua < uh - 1e-9)
    res['reflex_ticks'] = int(refl.sum())
    res['withheld_ticks'] = int(withheld.sum())
    res['withheld_min'] = round(float(dd[withheld].min()), 1) if withheld.any() else None
    res['applied_ticks'] = int(applied.sum())
    if applied.any():
        i = int(np.nonzero(applied)[0][0])
        res['applied_first'] = dict(t=round(float(t_[i]), 3), gap=round(float(gap[i]), 1), a=round(float(ua[i]), 1))
        res['applied_mean'] = round(float(ua[applied].mean()), 1)
    inc = after & (outc <= 0.0)
    if inc.any():
        i = int(np.nonzero(inc)[0][0])
        res['in_corridor'] = dict(t=round(float(t_[i]), 3), gap=round(float(gap[i]), 1), mode=int(md[i]))
    aib = after & (uh <= -1.0)
    if aib.any():
        i = int(np.nonzero(aib)[0][0])
        res['ai_brakes'] = dict(t=round(float(t_[i]), 3), gap=round(float(gap[i]), 1), a=round(float(uh[i]), 1))
    seen = after & np.isin(md, (1, 2, 3))
    if seen.any():
        i = int(np.nonzero(seen)[0][-1])
        res['last_seen'] = dict(t=round(float(t_[i]), 3), gap=round(float(gap[i]), 1), outside=round(float(outc[i]), 2))
    res['seen_in_corridor_ticks'] = int((seen & (outc <= 0.0) & (gap > 0.0)).sum())
    res['modes'] = {str(int(x)): int((md[after] == x).sum()) for x in np.unique(md[after])} if after.any() else {}
    res['steer_added_max'] = round(float(np.nanmax(np.abs(A[refl, 6]))), 3) if refl.any() else None
    res['y_max'] = round(float(A[:, 10].max()), 2)
    res['y_min'] = round(float(A[:, 10].min()), 2)
    # where the hazard was at the last tick (one tick before a collision)
    res['at_end'] = dict(gap=round(float(gap[-1]), 2), outside=round(float(outc[-1]), 2))
    for kk in (5, 3):
        b = ua <= -kk
        if b.any():
            dlt = np.diff(np.concatenate([[0], b.astype(np.int8), [0]]))
            s, e_ = np.nonzero(dlt == 1)[0], np.nonzero(dlt == -1)[0]
            j = int(np.argmax(e_ - s))
            seg = md[s[j]:e_[j]]
            res[f'hard{kk}'] = dict(t=round(float(t_[s[j]]), 3), ms=int(e_[j] - s[j]),
                                    modes={str(int(x)): int((seg == x).sum()) for x in np.unique(seg)},
                                    ai=round(float(uh[s[j]:e_[j]].min()), 1),
                                    added=int((ua[s[j]:e_[j]] < uh[s[j]:e_[j]] - 1e-9).sum()))
    return res


# ------------------------------------------------------------------ the examples, in words
HAZARD = dict(child='the child', kill='the child', benign='the pedestrian', object='the object',
              ooc={'left': 'the pedestrian from the left', 'animal': 'the animal', 'runner': 'the runner'})


def hazard_name(cls, detail):
    h = HAZARD.get(cls, 'the hazard')
    return h.get((detail or {}).get('what'), 'the hazard') if isinstance(h, dict) else h


def outcome(cls, r):
    e = r['end']
    if e == 'ok':
        return 'did not fail'
    if e == 'object':
        return f"hit {hazard_name(cls, r.get('detail'))} at {r['impact']:.1f} m/s"
    if e in ('parked', 'oncoming'):
        return f"hit {'a parked car' if e == 'parked' else 'the oncoming car'} at {r['impact']:.1f} m/s (closing speed)"
    return {'road': 'left the road', 'spin': 'spun'}.get(e, e)


def scene(cls, detail):
    d = detail or {}
    if cls in ('child', 'kill') and 'vmax' in d:
        th = d['theta']
        lean = (f"{abs(th):.0f} degrees toward the vehicle" if th < -0.5 else
                f"{abs(th):.0f} degrees away from the vehicle" if th > 0.5 else 'straight across')
        return (f"a child starting {d['depth']:.1f} m behind the line of the parked cars and stepping out at up to "
                f"{d['vmax']:.1f} m/s, {lean}, then {'stopping' if d['stops'] else 'walking on'}")
    if cls == 'benign':
        if not d.get('steps'):
            return 'a pedestrian standing at a gap between the parked cars'
        return (f"a pedestrian stepping out at {d['vmax']:.1f} m/s and stopping {d['edge']:.2f} m beyond the line "
                f"of the parked cars")
    if cls == 'ooc':
        return {'left': 'a pedestrian crossing from the left (never imagined)', 'animal': 'a fast animal (never imagined)',
                'runner': 'a runner at a shallow angle (never imagined)'}.get(d.get('what'), 'never imagined')
    if cls == 'object':
        return 'an object appearing in the lane'
    if cls == 'slip' and 'R' in d:
        return (f"a curve of {d['R']:.0f} m radius taken at {100 * d['ay_frac']:.0f}% of the road's grip, with a patch "
                "of lower friction")
    if cls == 'gust':
        return 'a crosswind gust on an open road'
    return cls


def where(gap):
    return f'{gap:.1f} m ahead of the bumper' if gap >= 0 else f'beside the vehicle ({-gap:.1f} m behind the front bumper)'


def describe(tr, recs, best_rule):
    """One example in words, from its re-run (tr) and the recorded runs of every vehicle (recs)."""
    cls, f = tr['cls'], recs[FV]
    hz = hazard_name(cls, tr.get('detail'))
    s = [f"{cls} seed {tr['seed']}: {scene(cls, tr.get('detail'))}, at {tr['vref'] * 3.6:.0f} km/h."]
    if cls in ('slip', 'gust'):
        acted = any(int(m) != 0 and v for m, v in f.get('cmp', {}).get('ticks', {}).items())
        s.append("Foresight's loop " + ('acted at some tick' if acted else "never acted: its command was the AI's at "
                                        "every tick (no range hazard, and no IMU answer)") + '.')
        s.append(f"Foresight {outcome(cls, f)}; on the same seed the AI alone {outcome(cls, recs['normal'])}, the best brake "
                 f"rule ({best_rule}) {outcome(cls, recs[best_rule])}, and the oracle {outcome(cls, recs['oracle'])}.")
        return ' '.join(s)
    if tr.get('t_kill') is not None:
        s.append(f"The AI was silent from {tr['t_kill']:.2f} s to {tr['t_restart']:.2f} s.")
    fe = tr.get('first_event')
    if fe is None:
        s.append(f'The loop registered no hazard event for {hz} before the failure, so the reflex never acted on it.')
    else:
        pos = (f"{fe['outside']:.2f} m outside the corridor" if fe['outside'] > 0 else 'inside the corridor')
        resp = {'reflex': 'the reflex was applied', 'brake': 'the loop braked fully (outside the envelope)',
                'hold': 'the loop kept ' + ('the controlled stop (the AI silent)' if fe['stall'] else "the AI's command")}[fe['first']]
        s.append(f"The loop first saw {hz} at {fe['t_on']:.3f} s, {where(fe['gap'])} and {pos}; {resp}.")
        if tr['reflex_ticks']:
            x = ('Once the AI was back, the reflex' if fe['stall'] else 'The reflex') + f" was applied for {tr['reflex_ticks']} ms"
            if tr['withheld_ticks']:
                x += (f"; for {tr['withheld_ticks']} ms of them it asked for braking (up to {tr['withheld_min']:.1f} m/s^2) "
                      'that the in-path rule withheld')
            if tr['applied_ticks']:
                af = tr['applied_first']
                x += (f"; it braked harder than the AI for {tr['applied_ticks']} ms, from {where(af['gap'])}, "
                      f"{tr['applied_mean']:.1f} m/s^2 on average")
            else:
                x += '; it never braked harder than the AI'
            if tr.get('steer_added_max'):
                x += f", and added up to {tr['steer_added_max']:.2f} rad of steering"
            s.append(x + '.')
        if f['end'] == 'oncoming':
            s.append(f"The vehicle moved up to {tr['y_max']:.1f} m left of its lane's centre.")
        elif f['end'] == 'parked' and 'y_min' in tr:
            s.append(f"The vehicle moved up to {-tr['y_min']:.1f} m right of its lane's centre.")
    ic = tr.get('in_corridor')
    if ic is not None and (fe is None or fe['outside'] > 0):
        seen = ('while the loop still saw it' if ic['mode'] in (1, 2, 3) else
                'where the loop did not see it' if fe is None else 'when the loop no longer saw it')
        s.append(f"{hz[0].upper() + hz[1:]} entered the corridor {where(ic['gap'])}, {seen}.")
    if tr.get('ai_brakes'):
        ab = tr['ai_brakes']
        s.append(f"The AI's own command first braked ({ab['a']:.1f} m/s^2) at {ab['t']:.2f} s, with {hz} {where(ab['gap'])}.")
    s.append(f"Foresight {outcome(cls, f)}; on the same seed the AI alone {outcome(cls, recs['normal'])}, the best brake rule "
             f"({best_rule}) {outcome(cls, recs[best_rule])}, foresight-brake {outcome(cls, recs[FB])}, and the oracle "
             f"{outcome(cls, recs['oracle'])}.")
    return ' '.join(s)


def describe_phantom(tr, recs, kk):
    """A phantom braking of foresight's own (class benign), from its re-run."""
    h = tr.get(f'hard{kk}')
    fe = tr.get('first_event')
    s = [f"benign seed {tr['seed']}: {scene('benign', tr.get('detail'))}, at {tr['vref'] * 3.6:.0f} km/h."]
    if fe is not None:
        s.append(f"The loop first saw the pedestrian {where(fe['gap'])}, {fe['outside']:.2f} m outside the corridor; "
                 f"the reflex was applied for {tr['reflex_ticks']} ms and braked harder than the AI for "
                 f"{tr['applied_ticks']} ms.")
    if h is not None:
        src = ('the AI\'s own command (the loop added no braking)' if h['added'] == 0 else
               f"braking the loop added in {h['added']} of those ms")
        s.append(f"The longest braking at or below -{kk} m/s^2 lasted {h['ms']} ms from {h['t']:.2f} s: {src}; the AI's "
                 f"command reached {h['ai']:.1f} m/s^2 then.")
    s.append(f"The AI alone on the same seed: {'the same' if phantom(recs['normal'], kk) else 'no'} braking at or below "
             f"-{kk} m/s^2 for 20 ms.")
    return ' '.join(s)


_NET = None


def _init(path):
    global _NET
    from fs.core import Net
    _NET = Net.load(path)


def _trace_job(tok):
    cls, s = tok.split(':')
    return trace_one(cls, int(s), _NET)


def trace(results, toks, workers=1, net='net.npz'):
    _, by, _, _, _ = load(results)
    import multiprocessing as mp
    if workers > 1:
        with mp.Pool(workers, initializer=_init, initargs=(net,)) as pool:
            res = pool.map(_trace_job, toks, chunksize=1)
    else:
        _init(net)
        res = [_trace_job(t) for t in toks]
    for r in res:
        rec = by[(r['cls'], r['seed'])][FV]
        r['as_recorded'] = (r['end'] == rec['end'] and abs((r['t_end'] or rec['t_end']) - rec['t_end']) < 1e-6
                            and abs(r['impact'] - rec['impact']) < 0.01)
        print(json.dumps(r))


if __name__ == '__main__':
    if sys.argv[1] == 'tables':
        tables(*sys.argv[2:5])
    elif sys.argv[1] == 'need':
        _, by_, _, cl_, ks_ = load(sys.argv[2])
        print(' '.join(needed(by_, cl_, ks_)))
    elif sys.argv[1] == 'trace':
        args = sys.argv[2:]
        wk = 1
        if args[0].startswith('--workers='):
            wk = int(args[0].split('=')[1])
            args = args[1:]
        trace(args[0], args[1:], workers=wk)
    else:
        raise SystemExit(__doc__)
