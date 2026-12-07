import json, sys, numpy as np
from collections import defaultdict
rows=[json.loads(l) for l in open(sys.argv[1])]
agg=defaultdict(lambda:dict(n=0,pre=0,prer=0,post=0,host=0,dl=[],nodet=0))
for r in rows:
    thz=r['thz'] if r['thz'] is not None else 1e9
    pre=[e for e in r['evs'] if e['t']<thz]; post=[e for e in r['evs'] if e['t']>=thz]
    a=agg[r['cls']]; a['n']+=1; a['pre']+=len(pre); a['prer']+=sum(1 for e in pre if e['k']==1); a['post']+=len(post); a['host']+=r['host']
    if r['thz'] is not None:
        if post: a['dl'].append(post[0]['t']-thz)
        else: a['nodet']+=1
    if pre and '-v' in sys.argv: print(r['cls'], r['seed'], 'thz', None if r['thz'] is None else round(r['thz'],3), 'pre', [(e['t'],e['k'],e['z']) for e in pre][:6])
for c,a in agg.items():
    dl=np.array(a['dl'])*1000
    print('%-7s runs %3d  pre-hazard events %3d (range %3d)  post %4d  first-event delay ms: median %s p90 %s  no event %d  host %.1f s/run'%(c,a['n'],a['pre'],a['prer'],a['post'],
          None if not len(dl) else round(float(np.median(dl))), None if not len(dl) else round(float(np.percentile(dl,90))), a['nodet'], a['host']/a['n']))
