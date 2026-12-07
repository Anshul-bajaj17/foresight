import sys, time, json, multiprocessing as mp
sys.path.insert(0, '.')
from fs.core import Net
from fs import scenarios
from fs.drivers import Cfg
from fs.run import run
def job(a):
    cls, seed, kind = a
    net = Net.load('net.npz'); t = time.time()
    out = run(scenarios.make(cls, seed), kind, net, Cfg(L=0.1, LF=0.1))
    evs = [(round(e['t_on'], 2), e['kind'], e['what'], e['diverged'] and round(e['diverged'], 3), e['fallback'], e['latched']) for e in out.get('events', [])][:4]
    return '%-6s %4d %-15s %5.1fs end=%-8s imp=%4.1f %s' % (cls, seed, kind, time.time() - t, out['end'], out['impact'], evs)
if __name__ == '__main__':
    pairs = [tuple(x.split(':')) for x in sys.argv[1].split(',')]
    kinds = sys.argv[2].split(',')
    jobs = [(c, int(s), k) for c, s in pairs for k in kinds]
    with mp.Pool(19) as p:
        for line in p.imap(job, jobs):
            print(line, flush=True)
