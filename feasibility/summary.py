#!/usr/bin/env python3
"""The headline table of RESULTS.md from a report JSON (evaluate.py report --json).

    python3 summary.py results/final-primary.json
"""
import json
import sys


def pct(x):
    return '-' if x is None else f'{100 * x:.1f}%'


def main(path):
    S = json.load(open(path))
    rows = ['| class | n | match rate | false-match rate | fallback rate | AI alone fails | '
            'AI + brake rule fails (better variant) | foresight fails | foresight vs brake rule: worse / better, p |',
            '|---|---|---|---|---|---|---|---|---|']
    for c, cs in S['classes'].items():
        v = cs['vehicles']
        fs = cs.get('fs', {})
        fm = cs.get('false_match', {})
        p3 = S.get('paired3', {}).get(c)
        if not p3:
            continue
        rule = p3['rule']
        n = p3['n']
        r = p3[rule]
        rows.append(f'| {c} | {n} | {pct(fs.get("match_rate"))} ({fs.get("matched")}/{fs.get("hazard_events")}) | '
                    f'{pct(fm.get("rate"))} ({fm.get("false_match")}/{fm.get("applied")}) | {pct(fs.get("fallback_rate"))} | '
                    f'{v["normal"]["fail"]} ({pct(v["normal"]["fail_rate"])}) | {v[rule]["fail"]} ({pct(v[rule]["fail_rate"])}, {rule}) | '
                    f'{v["foresight"]["fail"]} ({pct(v["foresight"]["fail_rate"])}) | {r["worse"]} / {r["better"]}, p = {r["p"]:.2g} |')
    print('\n'.join(rows))
    vd = S['verdict']
    print()
    print('verdict:', {k: vd[k] for k in ('G1', 'G2', 'G3', 'G4', 'G5', 'bound_ok')})


if __name__ == '__main__':
    main(sys.argv[1])
