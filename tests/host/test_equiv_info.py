#!/usr/bin/env python3
"""E2's information lines (PLAN.md 6.4: reported, they decide nothing; review finding EQ-7): fs_equiv's
--ticks DIR --mode-ticks FILE --info FILE on four scenarios of the equivalence set (child 3000013, gust 3030000,
kill 3050010, the seed of decisions 19 and 22, and kill 3050031, whose foresight run goes through every mode of
the loop) with three vehicles (normal, brake-ttc-hand, foresight), checked against truths read here from the
reference's per-tick records (build/data, as tools/record_traces.py wrote them, checked first against
tests/data/build-data.sha256) and from its recorded results (feasibility/results/v2-final.jsonl.gz), never
against fs_equiv's own information:

  - the run lines on standard output are byte for byte those of fs_equiv without the options (they decide;
    the information must not touch them), with the true records, with altered ones, and when the
    information cannot be had or written (records missing, --info /dev/full or in no directory: status 0);
  - tests/data/reference-mode-ticks.txt holds, for each of the 301 scenarios, foresight's ticks in each
    mode as the .gz records them (cmp.ticks); for the h9 runs they are the record's own counts;
  - one information line per run line, in the same order, for the same run;
  - a run the reference did not record tick by tick says record=none; for normal and brake-ttc-hand
    nothing more; for foresight its ticks in modes 0 to 5, the C run's (its run line's modes= and t_end)
    and the reference's (the .gz), and modes=differ(counts) when they differ, else unknown(equal_counts);
    kill 3050010's differ, gust 3030000's are equal;
  - each run it did record (child 3000013 brake-ttc-hand and gust 3030000 normal in h4_world.txt, child
    3000013 and kill 3050031 foresight in h9_runs.txt) names its record and gives the record's tick count, and the C run's
    from its t_end; the FNV-1a of the reference's commands, computed here from the record's bytes; when the
    C run's FNV-1a is the same, no command differs and the largest difference is 0; for foresight, the
    reference's reflexes (counted here in h9_events.txt) and the C run's (its run line), and, when the modes
    are called identical, the reference's ticks in each mode (counted here) equal to the run line's modes=;
  - in a copy of the records with planted differences, whose answers are known by construction: a command
    changed by 3e-6 or more, or made NaN, at a tick before the first difference found on the true records
    is found at that tick (steering and acceleration, the h4 and the h9 records); one changed by 0.4e-6
    where every difference is below 0.5e-6 is not; a mode changed to 4 (no mode of the loop) at a tick
    before the first mode difference is found there, with the C run's mode (the true record's at that tick)
    and 4; a run listed in h9_runs.txt without its file is reported unreadable, never compared; a record
    copied unchanged (kill 3050031's) gives the same information as before;
  - in a second copy, runs of other lengths and unreadable records: an h4 record 50 ticks longer than the
    run gives ticks=n/n+50 and cmd_first_diff=n(end); an h9 record 100 ticks shorter gives ticks=n/n-100,
    cmd_first_diff=n-100(end) and modes=differ@n-100(end); a record of the wrong size, unread=size; an h9
    record whose row 5 holds tick 6, unread=tick.

    python3 -B -I tests/host/test_equiv_info.py      (make equiv-info-test; make host-test runs it as it is)

Each check prints "  ok:   ..." or "  FAIL: ...: <what was found>", then "test_equiv_info: N passed, M failed"
and PASS or FAIL. Exit 0 on a pass, 1 on any failure, 2 when it cannot run (fs_equiv, a data file missing, or
build/data not the recorded records). It writes only under build/test-equiv-info/.
"""
import gzip
import json
import os
import re
import shutil
import struct
import subprocess
import sys

sys.dont_write_bytecode = True
ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
BIN = os.path.join(ROOT, 'build', 'host', 'fs_equiv')
DATA = os.path.join(ROOT, 'build', 'data')
SCN = os.path.join(ROOT, 'tests', 'data', 'scenarios-equiv.txt')
REF = os.path.join(ROOT, 'tests', 'data', 'reference-equiv.txt')
SUMS = os.path.join(ROOT, 'tests', 'data', 'build-data.sha256')
GZ = os.path.join(ROOT, 'feasibility', 'results', 'v2-final.jsonl.gz')
MT = os.path.join(ROOT, 'tests', 'data', 'reference-mode-ticks.txt')
WORK = os.path.join(ROOT, 'build', 'test-equiv-info')
SCENES = (('child', 3000013), ('gust', 3030000), ('kill', 3050010), ('kill', 3050031))
VEH = 'normal,brake-ttc-hand,foresight'
H9_COLS = 128            # k mode u0 u1 zr[60] zv[60] vw r ay delta (tools/record_traces.py, cmd_reflex)
H4_COLS = 155            # the sensors' sample rows after the commands (cmd_world)
TOL = 1e-6               # PLAN.md 6.4


class CannotRun(Exception):
    pass


class Checks:
    def __init__(self):
        self.passed = self.failed = 0

    def check(self, name, cond, found=''):
        if cond:
            self.passed += 1
            print('  ok:   ' + name)
        else:
            self.failed += 1
            print('  FAIL: %s: %s' % (name, found))
        return cond


def fnv(data, h=0xcbf29ce484222325):
    for c in data:
        h ^= c
        h = (h * 0x100000001b3) & 0xffffffffffffffff
    return h


def need(path):
    if not os.path.exists(path):
        raise CannotRun('missing ' + os.path.relpath(path, ROOT))
    return path


def check_sums():
    """build/data's h4 and h9 files are the recorded ones (tests/data/build-data.sha256)"""
    lines = [l for l in open(need(SUMS)) if re.search(r'  build/data/h(4|9)_', l)]
    if len(lines) < 10:
        raise CannotRun('tests/data/build-data.sha256 lists no h4 and h9 records')
    p = subprocess.run(['sha256sum', '--quiet', '-c', '-'], input=''.join(lines), text=True, cwd=ROOT,
                       stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    if p.returncode != 0:
        raise CannotRun('build/data is not the recorded records (tools/record_inputs.py): ' + p.stdout.strip())


def scenario_blocks(scenes=SCENES):
    out, cur = [], None
    for line in open(need(SCN)):
        tok = line.split()
        if line.startswith('#') or not tok:
            continue
        if tok[0] == 'scenario':
            cur = [line] if (tok[1], int(tok[2])) in scenes else None
            if cur is not None:
                out.append(cur)
            continue
        if cur is not None:
            cur.append(line)
    if len(out) != len(scenes):
        raise CannotRun('the scenarios %r are not all in %s' % (scenes, SCN))
    return ''.join(''.join(b) for b in out)


def equiv_set():
    return [(t[1], int(t[2])) for t in (l.split() for l in open(need(SCN))) if t and t[0] == 'scenario']


def gz_mode_ticks():
    """{(cls, seed): [ticks in modes 0..5]}: foresight's runs of the equivalence set in the reference's results"""
    want, out = set(equiv_set()), {}
    with gzip.open(need(GZ), 'rt') as f:
        for line in f:
            d = json.loads(line)
            if d.get('vehicle') == 'foresight' and (d.get('cls'), d.get('seed')) in want:
                out[(d['cls'], d['seed'])] = [int(d['cmp']['ticks'][str(m)]) for m in range(6)]
    if len(out) != len(want):
        raise CannotRun('%s: foresight runs for %d of the %d scenarios' % (GZ, len(out), len(want)))
    return out


def file_mode_ticks():
    """tests/data/reference-mode-ticks.txt as {(cls, seed): [6 counts]}, or None if absent; bad lines kept apart"""
    if not os.path.exists(MT):
        return None, []
    out, bad = {}, []
    for line in open(MT):
        tok = line.split()
        if not tok or line.startswith('#'):
            continue
        if len(tok) != 8 or not all(re.fullmatch(r'\d+', t) for t in tok[1:]):
            bad.append(line)
            continue
        out[(tok[0], int(tok[1]))] = [int(t) for t in tok[2:]]
    return out, bad


def records(d):
    """{(cls, seed, vehicle): {file, n, kind, run index (h9), the commands' bytes, modes}} from the records"""
    rec = {}
    for line in open(need(os.path.join(d, 'h4_world.txt'))):
        tok = line.split()
        if tok and tok[0] == 'run':
            cls, seed, drv, n, ns = tok[1], int(tok[2]), tok[3], int(tok[4]), int(tok[5])
            f = 'h4_%s_%d.bin' % (cls, seed)
            raw = open(need(os.path.join(d, f)), 'rb').read()
            if len(raw) != (2 * n + H4_COLS * ns) * 8:
                raise CannotRun('%s: %d bytes, not %d' % (f, len(raw), (2 * n + H4_COLS * ns) * 8))
            rec[(cls, seed, drv)] = dict(file=f, n=n, kind=4, cmd=raw[:16 * n], modes=None)
    for line in open(need(os.path.join(d, 'h9_runs.txt'))):
        tok = line.split()
        if not tok or line.startswith('#'):
            continue
        idx, cls, seed, n = int(tok[0]), tok[1], int(tok[2]), int(tok[3])
        f = 'h9_%s_%d.bin' % (cls, seed)
        raw = open(need(os.path.join(d, f)), 'rb').read()
        if len(raw) != n * H9_COLS * 8:
            raise CannotRun('%s: %d bytes, not %d' % (f, len(raw), n * H9_COLS * 8))
        cmd, modes = [], []
        for k in range(n):
            kk, mode, u0, u1 = struct.unpack_from('<4d', raw, k * H9_COLS * 8)
            if kk != k:
                raise CannotRun('%s: row %d holds tick %r' % (f, k, kk))
            cmd.append(struct.pack('<2d', u0, u1))
            modes.append(mode)
        rec[(cls, seed, 'foresight')] = dict(file=f, n=n, kind=9, idx=idx, cmd=b''.join(cmd), modes=modes,
                                             raw=raw)
    nrx = {}
    for line in open(need(os.path.join(d, 'h9_events.txt'))):
        tok = line.split()
        if len(tok) >= 3 and not line.startswith('#') and tok[2] == 'reflex':
            nrx[int(tok[0])] = nrx.get(int(tok[0]), 0) + 1
    for r in rec.values():
        if r['kind'] == 9:
            r['nreflex'] = nrx.get(r['idx'], 0)
    return rec


def fs_equiv(sub, extra, veh=VEH):
    p = subprocess.run([BIN, sub, REF, '--vehicles', veh] + extra, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                       text=True, cwd=ROOT)
    return p.returncode, p.stdout, p.stderr


INFO_RE = re.compile(r'info (\S+) (\d+) (\S+) record=(\S+)(.*)$')
FULL_RE = re.compile(r' ticks=(\d+)/(\d+) cmd_first_diff=(none|\d+(?:\(end\))?) max_diff=(\S+) '
                     r'commands_fnv=([0-9a-f]{16})/([0-9a-f]{16}) '
                     r'modes=(n/a|identical|differ@(\d+):(\d+)/(\S+)|differ@(\d+)\(end\))'
                     r'(?: reflexes=(\d+)/(\d+))?$')
MT_RE = re.compile(r' mode_ticks=(\d+(?:,\d+){5})/(\d+(?:,\d+){5}) modes=(differ\(counts\)|unknown\(equal_counts\))$')


def parse_info(txt):
    """[(key, record, fields or None, the rest)]"""
    out = []
    for line in txt.splitlines():
        m = INFO_RE.match(line)
        if not m:
            out.append((None, None, None, line))
            continue
        f = FULL_RE.match(m.group(5))
        out.append(((m.group(1), int(m.group(2)), m.group(3)), m.group(4), f, m.group(5)))
    return out


def first_diff(f):
    v = f.group(3)
    return None if v == 'none' else int(v.split('(')[0])


def first_mode_diff(f):
    if f.group(8) is not None:
        return int(f.group(8))
    if f.group(11) is not None:
        return int(f.group(11))
    return None


def run_lines(txt):
    out = []
    for line in txt.splitlines():
        m = re.match(r'run (\S+) (\d+) (\S+) ', line)
        out.append((m.group(1), int(m.group(2)), m.group(3)) if m else None)
    return out


def unavailable(ck):
    """the information cannot be had or written: the runs and their status are untouched (it decides nothing)"""
    sub_d = os.path.join(WORK, 'scenarios-gust.txt')
    with open(sub_d, 'w') as f:
        f.write(scenario_blocks((('gust', 3030000),)))
    rcd, outd, errd = fs_equiv(sub_d, [], 'normal')
    if rcd != 0 or not outd.startswith('run gust 3030000 normal '):
        raise CannotRun('fs_equiv on gust 3030000 normal: status %d: %s%s' % (rcd, outd, errd))
    for what, extra_args, gone in (
            ('--info /dev/full (the write fails)', ['--ticks', DATA, '--info', '/dev/full'], None),
            ('--info in a directory that does not exist', ['--ticks', DATA, '--info', os.path.join(WORK, 'no', 'i.txt')],
             None),
            ('--ticks a directory without the records', ['--ticks', os.path.join(WORK, 'no-data'), '--info',
                                                         os.path.join(WORK, 'info-nodata.txt')],
             os.path.join(WORK, 'info-nodata.txt')),
            ('--mode-ticks a file that does not exist', ['--mode-ticks', os.path.join(WORK, 'no-mt.txt'), '--info',
                                                         os.path.join(WORK, 'info-nomt.txt')],
             os.path.join(WORK, 'info-nomt.txt'))):
        rce, oute, erre = fs_equiv(sub_d, extra_args, 'normal')
        ck.check('unavailable: %s: status 0, the run line byte for byte the same, a warning on stderr%s'
                 % (what, ', no information file' if gone else ''),
                 rce == 0 and oute == outd and erre.strip() != '' and (gone is None or not os.path.exists(gone)),
                 'status %d, stdout %r, stderr %r' % (rce, oute, erre))


def main():
    ck = Checks()
    if not os.access(BIN, os.X_OK):
        raise CannotRun('build/host/fs_equiv is not built (make build/host/fs_equiv)')
    check_sums()
    rec = records(DATA)
    gz = gz_mode_ticks()
    shutil.rmtree(WORK, ignore_errors=True)
    os.makedirs(WORK)
    sub = os.path.join(WORK, 'scenarios.txt')
    with open(sub, 'w') as f:
        f.write(scenario_blocks())

    # the reference's ticks by mode, exported from the .gz (tools/export_mode_ticks.py)
    mt, bad = file_mode_ticks()
    if mt is None:
        ck.check('tests/data/reference-mode-ticks.txt exists', False, 'missing')
    else:
        odd = sorted(k for k in set(mt) | set(gz) if mt.get(k) != gz.get(k))
        ck.check('tests/data/reference-mode-ticks.txt: one line "cls seed t0 ... t5" per scenario of the set, each '
                 'foresight\'s ticks in modes 0 to 5 as feasibility/results/v2-final.jsonl.gz records them (cmp.ticks), '
                 'and nothing else', not bad and not odd and len(mt) == len(gz) == 301,
                 'bad lines %r; differ for %r' % (bad[:3], [(k, mt.get(k), gz.get(k)) for k in odd[:5]]))
    for key, r in sorted(rec.items()):
        if r['kind'] == 9:
            cnt = [sum(1 for x in r['modes'] if x == mm) for mm in range(6)]
            ck.check('%s %d %s: the .gz\'s ticks in each mode (%s) are its h9 record\'s (%s): the same reference runs'
                     % (key + ('/'.join(map(str, gz.get(key[:2], []))), '/'.join(map(str, cnt)))),
                     gz.get(key[:2]) == cnt, '')

    # 0: without the options; A: with the true records
    rc0, out0, err0 = fs_equiv(sub, [])
    if rc0 != 0:
        raise CannotRun('fs_equiv without --ticks ended with status %d: %s' % (rc0, err0.strip()))
    info_a = os.path.join(WORK, 'info-true.txt')
    rca, outa, erra = fs_equiv(sub, ['--ticks', DATA, '--mode-ticks', MT, '--info', info_a])
    ck.check('fs_equiv --ticks build/data --mode-ticks tests/data/reference-mode-ticks.txt --info FILE ends with status 0',
             rca == 0, 'status %d: %s' % (rca, erra.strip()))
    unavailable(ck)
    keys = run_lines(out0)
    ck.check('fs_equiv made the 12 runs (4 scenarios x 3 vehicles), each a "run" line',
             len(keys) == 12 and None not in keys, repr(out0[:300]))
    ck.check('the run lines with --ticks and --info are byte for byte those without', outa == out0,
             'without:\n%s\nwith:\n%s' % (out0, outa))
    txt_a = open(info_a).read() if os.path.exists(info_a) else ''
    ia = parse_info(txt_a)
    ck.check('one information line per run line, in the same order, for the same run',
             [k for k, _, _, _ in ia] == keys, 'info:\n%s' % txt_a)
    run_of = {}
    for line in out0.splitlines():
        m = re.match(r'run (\S+) (\d+) (\S+) ', line)
        if m:
            run_of[(m.group(1), int(m.group(2)), m.group(3))] = line
    base, verdicts = {}, {}
    for key, recname, f, rest in ia:
        if key is None:
            ck.check('an information line in the format "info cls seed vehicle record=..."', False, rest)
            continue
        r = rec.get(key)
        tag = '%s %d %s' % key
        if r is None and key[2] != 'foresight':
            ck.check('%s: not recorded tick by tick by the reference: record=none and nothing more' % tag,
                     recname == 'none' and rest == '', 'record=%s%s' % (recname, rest))
            continue
        if r is None:
            # foresight without a per-tick record: the ticks in each mode, the C run's (its run line: modes= gives
            # modes 0, 1, 2, 3 and 5, t_end the ticks; mode 4 the rest) and the reference's (the .gz)
            line = run_of[key]
            n_c = int(round(float(re.search(r' t_end=([0-9.]+)/', line).group(1)) / 0.001))
            m = re.search(r' modes=(\d+)/(\d+)/(\d+)/(\d+)/(\d+) ', line)
            c5 = [int(m.group(j)) for j in range(1, 6)] if m else [0] * 5
            cc = c5[:4] + [n_c - sum(c5)] + c5[4:]
            rr = gz[key[:2]]
            verdict = 'unknown(equal_counts)' if cc == rr else 'differ(counts)'
            want = ' mode_ticks=%s/%s modes=%s' % (','.join(map(str, cc)), ','.join(map(str, rr)), verdict)
            ck.check('%s: no per-tick record (record=none); the ticks in modes 0 to 5, the C run\'s (its run line) and '
                     'the reference\'s (the .gz), and modes=%s' % (tag, verdict),
                     m is not None and recname == 'none' and rest == want,
                     'record=%s%s, expected record=none%s (run line %r)' % (recname, rest, want, line))
            verdicts[key] = verdict
            continue
        ck.check('%s: names its record, %s' % (tag, r['file']), recname == r['file'], 'record=%s' % recname)
        if not ck.check('%s: the information in its format' % tag, f is not None, rest):
            continue
        line = run_of[key]
        t_end = float(re.search(r' t_end=([0-9.]+)/', line).group(1))
        n_c = int(round(t_end / 0.001))
        ck.check('%s: ticks: the C run\'s (%d, from its t_end) and the record\'s (%d)' % (tag, n_c, r['n']),
                 (int(f.group(1)), int(f.group(2))) == (n_c, r['n']), 'ticks=%s/%s' % (f.group(1), f.group(2)))
        ref_fnv = '%016x' % fnv(r['cmd'])
        ck.check('%s: the reference\'s commands\' FNV-1a, %s, computed here from the record' % (tag, ref_fnv),
                 f.group(6) == ref_fnv, 'commands_fnv=%s/%s' % (f.group(5), f.group(6)))
        if f.group(5) == f.group(6):
            ck.check('%s: the commands bit for bit the reference\'s (the same FNV-1a): no difference, largest 0' % tag,
                     f.group(3) == 'none' and float(f.group(4)) == 0.0, 'cmd_first_diff=%s max_diff=%s' % (f.group(3), f.group(4)))
        # max_diff is printed to 3 digits
        fd = first_diff(f)
        if fd is not None and fd < min(n_c, r['n']):
            ck.check('%s: a first difference at tick %d: the largest difference is more than 1e-6' % (tag, fd),
                     f.group(4) == 'nan' or float(f.group(4)) >= TOL, 'max_diff=%s' % f.group(4))
        elif fd is None:
            ck.check('%s: no command differs by more than 1e-6: the largest difference is 1e-6 or less' % tag,
                     f.group(4) != 'nan' and float(f.group(4)) <= TOL * (1 + 1e-3), 'max_diff=%s' % f.group(4))
        if r['kind'] == 4:
            ck.check('%s: no mode sequence for a vehicle other than foresight (modes=n/a, no reflexes=)' % tag,
                     f.group(7) == 'n/a' and f.group(12) is None, rest)
        else:
            m = re.search(r' modes=(\d+)/(\d+)/(\d+)/(\d+)/(\d+) reflexes=(\d+)/(\d+)', line)
            ck.check('%s: reflexes adopted: the C run\'s (%s, its run line) and the reference\'s (%d, h9_events.txt)'
                     % (tag, m and m.group(6), r['nreflex']),
                     m is not None and f.group(12) == m.group(6) and int(f.group(13)) == r['nreflex'],
                     'reflexes=%s/%s' % (f.group(12), f.group(13)))
            if f.group(7) == 'identical':
                cnt = [sum(1 for x in r['modes'] if x == mm) for mm in (0, 1, 2, 3, 5)]
                ck.check('%s: modes identical: the reference\'s ticks in each mode (%s, counted here) are the run '
                         'line\'s modes=' % (tag, '/'.join(map(str, cnt))),
                         m is not None and [int(m.group(j)) for j in range(1, 6)] == cnt and len(r['modes']) == n_c,
                         'run line %r' % line)
            elif f.group(8) is not None:
                k = int(f.group(8))
                ck.check('%s: modes first differ at tick %d: the reference\'s mode there is the record\'s' % (tag, k),
                         k < len(r['modes']) and float(f.group(10)) == r['modes'][k], rest)
        base[key] = f
    # both answers that the ticks by mode can give, on runs whose answer the .gz fixes
    for key, verdict in ((('kill', 3050010, 'foresight'), 'differ(counts)'),
                         (('gust', 3030000, 'foresight'), 'unknown(equal_counts)')):
        ck.check('%s %d %s: modes=%s (the .gz\'s ticks by mode %s the C run\'s)'
                 % (key + (verdict, 'differ from' if verdict.startswith('differ') else 'equal')),
                 verdicts.get(key) == verdict, 'found %r' % verdicts.get(key))
    a_lines = {k: (rn, rest) for k, rn, _, rest in ia if k is not None}

    # B: planted differences in a copy of the records
    pdir = os.path.join(WORK, 'planted')
    os.makedirs(pdir)
    # kill 3050031's record copied unchanged: its information must be the same
    for name in ('h4_world.txt', 'h9_events.txt', 'h9_kill_3050031.bin'):
        shutil.copy(os.path.join(DATA, name), pdir)
    with open(os.path.join(DATA, 'h9_runs.txt')) as f:
        h9runs = f.read()
    # gust 3030000's foresight run listed, its file absent: reported unreadable
    with open(os.path.join(pdir, 'h9_runs.txt'), 'w') as f:
        f.write(h9runs + '8 gust 3030000 3817 ok 0\n')
    expect = {}

    def h4_plant(key, plants):
        r = rec[key]
        raw = bytearray(open(os.path.join(DATA, r['file']), 'rb').read())
        for k, j, how in plants:
            off = (2 * k + j) * 8
            v = struct.unpack_from('<d', raw, off)[0]
            struct.pack_into('<d', raw, off, how(v))
        with open(os.path.join(pdir, r['file']), 'wb') as g:
            g.write(raw)

    def before(fd, k):
        return k if fd is None or fd > k else fd // 2

    # the run with every difference below 0.5e-6 on the true records takes the change by 0.4e-6 (it must
    # stay unreported); the change by 3e-6 or NaN, before the first difference, must be found
    g, c = ('gust', 3030000, 'normal'), ('child', 3000013, 'brake-ttc-hand')
    fo = ('child', 3000013, 'foresight')
    if not all(ck.check('%s %d %s: the true records gave its information' % k, k in base, '') for k in (g, c, fo)):
        return ck
    small = [k for k in (g, c) if base[k].group(4) != 'nan' and float(base[k].group(4)) < 0.5e-6]
    ck.check('a recorded h4 run with every difference below 0.5e-6, for the change by 0.4e-6', len(small) > 0,
             'largest differences: %s, %s' % (base[g].group(4), base[c].group(4)))
    expect[g] = before(first_diff(base[g]), 1000)
    expect[c] = before(first_diff(base[c]), 2000)
    plants = {g: [(expect[g], 1, lambda v: v + 3e-6)], c: [(expect[c], 0, lambda v: float('nan'))]}
    if small:
        # one tick before the change that must be found (that run has no difference: its first is that tick)
        ks = expect[small[0]] - 1
        ck.check('the tick of the changes by 0.4e-6 is a tick of the run', ks >= 0, 'tick %d' % ks)
        plants[small[0]] += [(ks, 0, lambda v: v + 0.4e-6), (ks, 1, lambda v: v - 0.4e-6)]
    h4_plant(g, plants[g])
    h4_plant(c, plants[c])
    kg, kc = expect[g], expect[c]
    # the foresight run (h9): steering + 3e-6 at one tick, the mode 4 at another
    r = rec[fo]
    raw = bytearray(r['raw'])
    ku = before(first_diff(base[fo]), 3000)
    km = before(first_mode_diff(base[fo]), 1500)
    struct.pack_into('<d', raw, (ku * H9_COLS + 2) * 8, struct.unpack_from('<d', raw, (ku * H9_COLS + 2) * 8)[0] + 3e-6)
    struct.pack_into('<d', raw, (km * H9_COLS + 1) * 8, 4.0)
    with open(os.path.join(pdir, r['file']), 'wb') as f:
        f.write(raw)

    info_b = os.path.join(WORK, 'info-planted.txt')
    rcb, outb, errb = fs_equiv(sub, ['--ticks', pdir, '--mode-ticks', MT, '--info', info_b])
    ck.check('planted: fs_equiv ends with status 0', rcb == 0, 'status %d: %s' % (rcb, errb.strip()))
    ck.check('planted: the run lines are byte for byte those without --ticks (the records decide nothing)',
             outb == out0, 'with the planted records:\n%s' % outb)
    ib = {k: (rn, f, rest) for k, rn, f, rest in parse_info(open(info_b).read() if os.path.exists(info_b) else '')}
    for key, k in ((g, kg), (c, kc)):
        tag = '%s %d %s' % key
        fb = ib.get(key, (None, None, ''))[1]
        if ck.check('planted: %s: the information in its format' % tag, fb is not None, ib.get(key)):
            ck.check('planted: %s: the commands first differ by more than 1e-6 at tick %d (%s)'
                     % (tag, k, 'NaN in the steering' if key == c else 'acceleration + 3e-6'),
                     first_diff(fb) == k, 'cmd_first_diff=%s' % fb.group(3))
            if key == c:
                ck.check('planted: %s: the largest difference is nan' % tag, fb.group(4) == 'nan', fb.group(4))
            else:
                # at least 3e-6 less the true difference at that tick (at most the true largest), to the 3
                # digits printed
                low = (3e-6 - float(base[key].group(4))) * (1 - 1e-3)
                ck.check('planted: %s: the largest difference is at least 3e-6 less the true largest (%.3g)' % (tag, low),
                         fb.group(4) != 'nan' and float(fb.group(4)) >= low, fb.group(4))
            ck.check('planted: %s: the reference\'s commands\' FNV-1a changed with them' % tag,
                     fb.group(6) != base[key].group(6) and fb.group(5) == base[key].group(5),
                     '%s/%s, true %s/%s' % (fb.group(5), fb.group(6), base[key].group(5), base[key].group(6)))
    if small:
        key = small[0]
        fb = ib.get(key, (None, None, ''))[1]
        ck.check('planted: %s %d %s: the changes by 0.4e-6 (steering and acceleration, the tick before) are not '
                 'differences by more than 1e-6: the first is still tick %d' % (key + (expect[key],)),
                 fb is not None and first_diff(fb) == expect[key], 'cmd_first_diff=%s' % (fb and fb.group(3)))
    tag = '%s %d %s' % fo
    fb = ib.get(fo, (None, None, ''))[1]
    if ck.check('planted: %s: the information in its format' % tag, fb is not None, ib.get(fo)):
        ck.check('planted: %s: the commands first differ by more than 1e-6 at tick %d (steering + 3e-6)' % (tag, ku),
                 first_diff(fb) == ku, 'cmd_first_diff=%s' % fb.group(3))
        want = 'differ@%d:%d/4' % (km, int(r['modes'][km]))
        ck.check('planted: %s: the modes first differ at tick %d, the C run\'s mode (the true record\'s, %d) and 4'
                 % (tag, km, int(r['modes'][km])), fb.group(7) == want, 'modes=%s, expected %s' % (fb.group(7), want))
        ck.check('planted: %s: the reflexes unchanged' % tag, fb.group(12, 13) == base[fo].group(12, 13),
                 '%s, true %s' % (fb.group(12, 13), base[fo].group(12, 13)))
    for key in (('child', 3000013, 'normal'), ('gust', 3030000, 'brake-ttc-hand')):
        rn, fb, rest = ib.get(key, (None, None, ''))
        ck.check('planted: %s %d %s: still record=none' % key, rn == 'none' and rest == '', 'record=%s%s' % (rn, rest))
    ko = ('kill', 3050031, 'foresight')
    rn, fb, rest = ib.get(ko, (None, None, ''))
    ck.check('planted: kill 3050031 foresight, its record copied unchanged: the same information as with the true '
             'records', ko in base and fb is not None and fb.group(0) == base[ko].group(0),
             '%s, true %s' % (rest, ko in base and base[ko].group(0)))
    rn, fb, rest = ib.get(('gust', 3030000, 'foresight'), (None, None, ''))
    ck.check('planted: gust 3030000 foresight, listed in h9_runs.txt without its file: record=h9_gust_3030000.bin '
             'unread=missing, nothing compared', rn == 'h9_gust_3030000.bin' and fb is None and rest == ' unread=missing',
             'record=%s%s' % (rn, rest))
    k10 = ('kill', 3050010, 'foresight')
    rn, fb, rest = ib.get(k10, (None, None, ''))
    ck.check('planted: kill 3050010 foresight, not recorded: the same information as with the true records',
             k10 in a_lines and (rn, rest) == a_lines[k10], 'record=%s%s, true %r' % (rn, rest, a_lines.get(k10)))

    # C: runs of other lengths and unreadable records, in a second copy
    edir = os.path.join(WORK, 'ends')
    os.makedirs(edir)
    shutil.copy(os.path.join(DATA, 'h9_events.txt'), edir)
    shutil.copy(os.path.join(DATA, rec[c]['file']), edir)
    # gust 3030000 normal: an h4 record 50 ticks longer than the run (50 command rows more, then its sensors' rows)
    rg = rec[g]
    raw = open(os.path.join(DATA, rg['file']), 'rb').read()
    extra = b''.join(struct.pack('<2d', 0.001 * i, -0.5) for i in range(50))
    long_cmd = raw[:16 * rg['n']] + extra
    with open(os.path.join(edir, rg['file']), 'wb') as f:
        f.write(long_cmd + raw[16 * rg['n']:])
    with open(os.path.join(DATA, 'h4_world.txt')) as f:
        h4 = f.read().splitlines(True)
    out_h4 = []
    for line in h4:
        tok = line.split()
        if tok and tok[0] == 'run' and (tok[1], int(tok[2]), tok[3]) == g:
            tok[4] = str(rg['n'] + 50)
            line = ' '.join(tok) + '\n'
        out_h4.append(line)
    # kill 3050010 brake-ttc-hand: listed with 10 ticks and no sensor rows, its file 8 bytes too long
    out_h4.append('run kill 3050010 brake-ttc-hand 10 0 ok\n')
    with open(os.path.join(edir, 'h4_world.txt'), 'w') as f:
        f.write(''.join(out_h4))
    with open(os.path.join(edir, 'h4_kill_3050010.bin'), 'wb') as f:
        f.write(bytes(16 * 10 + 8))
    # kill 3050031 foresight: its h9 record 100 ticks shorter; child 3000013 foresight: 10 rows, row 5 holds tick 6
    ko_r, fo_r = rec[ko], rec[fo]
    m_short = ko_r['n'] - 100
    with open(os.path.join(edir, ko_r['file']), 'wb') as f:
        f.write(ko_r['raw'][:m_short * H9_COLS * 8])
    bad_rows = bytearray(fo_r['raw'][:10 * H9_COLS * 8])
    struct.pack_into('<d', bad_rows, 5 * H9_COLS * 8, 6.0)
    with open(os.path.join(edir, fo_r['file']), 'wb') as f:
        f.write(bad_rows)
    out_h9 = []
    for line in h9runs.splitlines(True):
        tok = line.split()
        if tok and not line.startswith('#') and (tok[1], int(tok[2])) in (ko[:2], fo[:2]):
            tok[3] = str(m_short if (tok[1], int(tok[2])) == ko[:2] else 10)
            line = ' '.join(tok) + '\n'
        out_h9.append(line)
    with open(os.path.join(edir, 'h9_runs.txt'), 'w') as f:
        f.write(''.join(out_h9))
    info_c = os.path.join(WORK, 'info-ends.txt')
    rcc, outc, errc = fs_equiv(sub, ['--ticks', edir, '--mode-ticks', MT, '--info', info_c])
    ck.check('ends: fs_equiv ends with status 0', rcc == 0, 'status %d: %s' % (rcc, errc.strip()))
    ck.check('ends: the run lines are byte for byte those without --ticks', outc == out0, outc)
    ic = {k: (rn, f, rest) for k, rn, f, rest in parse_info(open(info_c).read() if os.path.exists(info_c) else '')}
    # gust 3030000 normal: the C run has n ticks, the record n + 50
    rn, fc, rest = ic.get(g, (None, None, ''))
    n = rg['n']
    want_fd = '%d(end)' % n if first_diff(base[g]) is None else base[g].group(3)
    ck.check('ends: gust 3030000 normal, its record 50 ticks longer: ticks=%d/%d cmd_first_diff=%s, the largest '
             'difference and the C run\'s FNV-1a as on the true record, the record\'s FNV-1a over its %d commands, '
             'modes=n/a' % (n, n + 50, want_fd, n + 50),
             fc is not None and fc.group(1, 2) == (str(n), str(n + 50)) and fc.group(3) == want_fd
             and fc.group(4) == base[g].group(4) and fc.group(5) == base[g].group(5)
             and fc.group(6) == '%016x' % fnv(long_cmd) and fc.group(7) == 'n/a', 'record=%s%s' % (rn, rest))
    # kill 3050031 foresight: the C run has n ticks, the record n - 100
    rn, fc, rest = ic.get(ko, (None, None, ''))
    n = ko_r['n']
    fd0 = first_diff(base[ko])
    want_fd = '%d(end)' % m_short if fd0 is None or fd0 >= m_short else str(fd0)
    md0 = first_mode_diff(base[ko])
    want_md = 'differ@%d(end)' % m_short if md0 is None or md0 >= m_short else base[ko].group(7)
    ck.check('ends: kill 3050031 foresight, its h9 record 100 ticks shorter: ticks=%d/%d cmd_first_diff=%s modes=%s, '
             'the record\'s FNV-1a over its %d commands, the reflexes as on the true record'
             % (n, m_short, want_fd, want_md, m_short),
             fc is not None and fc.group(1, 2) == (str(n), str(m_short)) and fc.group(3) == want_fd
             and fc.group(7) == want_md and fc.group(6) == '%016x' % fnv(ko_r['cmd'][:16 * m_short])
             and fc.group(5) == base[ko].group(5) and fc.group(12, 13) == base[ko].group(12, 13),
             'record=%s%s' % (rn, rest))
    rn, fc, rest = ic.get(fo, (None, None, ''))
    ck.check('ends: child 3000013 foresight, row 5 of its record holds tick 6: record=%s unread=tick, nothing '
             'compared' % fo_r['file'], rn == fo_r['file'] and rest == ' unread=tick', 'record=%s%s' % (rn, rest))
    k10b = ('kill', 3050010, 'brake-ttc-hand')
    rn, fc, rest = ic.get(k10b, (None, None, ''))
    ck.check('ends: kill 3050010 brake-ttc-hand, its record 8 bytes longer than its listing says: '
             'record=h4_kill_3050010.bin unread=size', rn == 'h4_kill_3050010.bin' and rest == ' unread=size',
             'record=%s%s' % (rn, rest))

    return ck


if __name__ == '__main__':
    try:
        result = main()
    except CannotRun as e:
        print('test_equiv_info: cannot run: %s' % e)
        sys.exit(2)
    print('test_equiv_info: %d passed, %d failed' % (result.passed, result.failed))
    print('PASS' if result.failed == 0 else 'FAIL')
    sys.exit(0 if result.failed == 0 else 1)
