#!/usr/bin/env python3
"""Export, for E2's reported items (PLAN.md 6.4: they decide nothing), the reference's ticks in each mode of
foresight's loop for the equivalence set: for each scenario of tests/data/scenarios-equiv.txt, the counts of
ticks in modes 0 to 5 that feasibility/results/v2-final.jsonl.gz records for its foresight run (cmp.ticks), the
run whose outcomes tests/data/reference-equiv.txt holds.

The reference recorded its modes tick by tick only for H9's eight runs (build/data). For the others these
counts are all the repository holds: when they differ from the C run's, the sequences of modes are not
identical; when they are equal, whether the sequences are identical is not known.

    python3 -I tools/export_mode_ticks.py [--out tests/data/reference-mode-ticks.txt]

Standard library only (no NumPy). The output is one line per scenario, in the order of the set:
"cls seed t0 t1 t2 t3 t4 t5".
"""
import argparse
import gzip
import hashlib
import json
import os
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
GZ = 'feasibility/results/v2-final.jsonl.gz'
SCN = 'tests/data/scenarios-equiv.txt'


def main():
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    ap.add_argument('--out', default='tests/data/reference-mode-ticks.txt')
    a = ap.parse_args()
    order = []
    with open(os.path.join(ROOT, SCN)) as f:
        for line in f:
            t = line.split()
            if t and t[0] == 'scenario':
                order.append((t[1], int(t[2])))
    want, ticks = set(order), {}
    with open(os.path.join(ROOT, GZ), 'rb') as f:
        digest = hashlib.sha256(f.read()).hexdigest()
    with gzip.open(os.path.join(ROOT, GZ), 'rt') as f:
        for line in f:
            d = json.loads(line)
            key = (d.get('cls'), d.get('seed'))
            if d.get('vehicle') != 'foresight' or key not in want:
                continue
            if key in ticks:
                sys.exit('%s: two foresight runs for %s %d' % (GZ, key[0], key[1]))
            c = d['cmp']['ticks']
            if sorted(c) != [str(m) for m in range(6)]:
                sys.exit('%s: %s %d: modes %r, not 0 to 5' % (GZ, key[0], key[1], sorted(c)))
            ticks[key] = [int(c[str(m)]) for m in range(6)]
    missing = [k for k in order if k not in ticks]
    if missing:
        sys.exit('%s: no foresight run for %d scenarios of the set, e.g. %s %d' % ((GZ, len(missing)) + missing[0]))
    with open(os.path.join(ROOT, a.out), 'w') as f:
        f.write('# exported by tools/export_mode_ticks.py from %s (sha256 %s): foresight\'s ticks in each mode of\n'
                '# its loop (cmp.ticks) in the reference\'s run of each of the %d scenarios of %s; reported by E2, they\n'
                '# decide nothing (PLAN.md 6.4)\n' % (GZ, digest, len(order), SCN))
        f.write('# cls seed t0 t1 t2 t3 t4 t5\n')
        for k in order:
            f.write('%s %d %s\n' % (k[0], k[1], ' '.join(map(str, ticks[k]))))
    print('%s: %d scenarios' % (a.out, len(order)))


if __name__ == '__main__':
    main()
