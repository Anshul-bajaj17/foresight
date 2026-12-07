#!/usr/bin/env python3
"""Subgroups of an evaluation: failure rates per vehicle by road surface, by out-of-catalogue
variant, by whether a child stepped out during an AI outage, and the outcome pairs of
foresight against the better brake rule.

    python3 breakdown.py results.jsonl [--md out.md]
"""
import argparse
import json
from collections import defaultdict

V = ('normal', 'brake-latch', 'brake-hand', 'foresight', 'foresight-full', 'oracle')


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('results')
    ap.add_argument('--md')
    a = ap.parse_args()
    by = defaultdict(dict)
    for line in open(a.results):
        d = json.loads(line)
        if 'meta' not in d:
            by[(d['cls'], d['seed'])][d['vehicle']] = d
    groups = defaultdict(list)
    for k, d in by.items():
        any_ = next(iter(d.values()))
        c = k[0]
        if c in ('child', 'object', 'kill') and any_.get('surface'):
            groups[f'{c} {any_["surface"]}'].append(k)
        if c == 'ooc' and any_.get('detail'):
            groups[f'ooc {any_["detail"]["what"]}'].append(k)
        if c == 'kill':
            groups['kill ' + ('with child' if any_.get('t_det') is not None else 'no child')].append(k)
        if c == 'slip' and any_.get('detail'):
            f = any_['detail']['ay_frac']
            groups['slip ' + ('<60% of grip' if f < 0.6 else '>=60% of grip')].append(k)
        if c == 'child' and any_.get('detail'):
            groups['child ' + ('stops in lane' if any_['detail']['stops'] else 'keeps going')].append(k)
    out = ['| group | n | ' + ' | '.join(V) + ' |', '|---|---|' + '---|' * len(V)]
    for g in sorted(groups):
        ks = groups[g]
        row = [g, str(len(ks))]
        for v in V:
            rs = [by[k][v] for k in ks if v in by[k]]
            row.append('-' if not rs else f'{100 * sum(r["end"] != "ok" for r in rs) / len(rs):.1f}%')
        out.append('| ' + ' | '.join(row) + ' |')
    text = '\n'.join(out)
    print(text)
    if a.md:
        with open(a.md, 'w') as f:
            f.write(text + '\n')


if __name__ == '__main__':
    main()
