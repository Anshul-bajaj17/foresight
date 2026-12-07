import json, sys
from collections import defaultdict
def load(p):
    by = defaultdict(dict)
    for l in open(p):
        d = json.loads(l)
        if 'meta' in d: continue
        by[(d['cls'], d['seed'])][d['vehicle']] = d
    return by
A = load(sys.argv[1]); B = load(sys.argv[2])
fail = lambda r: r['end'] != 'ok'
CL = ('child', 'object', 'slip', 'gust', 'ooc', 'kill')
print('class   n | normal brake-l brake-h oracle fs-brake | fs(hold) fs(brake) | hold-better brake-better')
for c in CL:
    ks = sorted(k for k in A if k[0] == c and k in B and 'foresight' in B[k])
    f = lambda v: sum(fail(A[k][v]) for k in ks)
    fh = sum(fail(A[k]['foresight']) for k in ks); fb = sum(fail(B[k]['foresight']) for k in ks)
    hb = sum(fail(B[k]['foresight']) and not fail(A[k]['foresight']) for k in ks)
    bb = sum(fail(A[k]['foresight']) and not fail(B[k]['foresight']) for k in ks)
    print('%-7s %3d | %6d %7d %7d %6d %8d | %8d %9d | %11d %12d' % (c, len(ks), f('normal'), f('brake-latch'), f('brake-hand'), f('oracle'), f('foresight-brake'), fh, fb, hb, bb))
