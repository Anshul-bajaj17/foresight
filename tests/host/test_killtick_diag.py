#!/usr/bin/env python3
"""tools/killtick_diag.py (PLAN.md decisions 66 and 67), with the frozen reference itself: it needs NumPy 2.5.5, the
environment of the final run, like tools/export_scenarios.py, and so is not part of make host-test (which runs
without NumPy).

- find must list the five kill scenarios of decision 19: 3050010, 3050066, 3050186, 3050219, 3050326.
- run on kill 3050186 with normal and foresight against the C build's lines (reports/killtick-20261202-a2211c0.txt)
  must find the reference as it is equal to RESULTS-3's record and the run with the build's death equal to the C
  build's, name normal's failure verdict that the build's death changes (ok -> object) and none of foresight's, and
  pass.
- With one number of the C build's lines changed, or the line missing, it must say so and fail.

    python3 -B tests/host/test_killtick_diag.py
"""
import os
import re
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
TOOL = os.path.join(ROOT, 'tools', 'killtick_diag.py')
CLINES = os.path.join(ROOT, 'reports', 'killtick-20261202-a2211c0.txt')
passed = failed = 0


def check(what, cond, out=''):
    global passed, failed
    if cond:
        passed += 1
    else:
        failed += 1
        print(f'FAIL: {what}')
        print('\n'.join('    ' + x for x in out.splitlines()[:40]))


def run(*args):
    env = dict(os.environ, OPENBLAS_NUM_THREADS='1')
    r = subprocess.run([sys.executable, '-B', TOOL, *args], capture_output=True, text=True, env=env, cwd=ROOT)
    return r.returncode, r.stdout + r.stderr


def main():
    rc, out = run('find')
    check('find', rc == 0 and re.search(r"^5 of the final run's 600 kill scenarios .*: 3050010 3050066 3050186 3050219 "
                                        r"3050326$", out, re.M) is not None, out)
    rc, out = run('run', '--vehicles', 'normal,foresight', '--c-lines', CLINES, '3050186')
    check('run: status 0', rc == 0, out)
    check('run: RESULTS-3', out.count("(RESULTS-3's record: the same)") == 2, out)
    check('run: the C build', out.count('(the C build: the same)') == 2, out)
    check('run: foresight', "with the build's death: end=object t_end=3.354000 impact=7.1959 hard=200 b3=1649 "
                            "v_end=7.195876" in out, out)
    check('run: verdicts', '  normal: 3050186 (ok -> object)' in out and '  foresight: none' in out, out)
    check('run: no kill class for one seed', 'class kill' not in out, out)
    check('run: pass', re.search(r'^KILLTICK PASS: in all 2 runs', out, re.M) is not None, out)
    with tempfile.TemporaryDirectory() as d:
        with open(CLINES) as f:
            text = f.read()
        bad = os.path.join(d, 'bad.txt')
        with open(bad, 'w') as f:
            f.write(text.replace('run kill 3050186 normal DIFF end=object/ok t_end=3.366000/4.549000 impact=7.7407/',
                                 'run kill 3050186 normal DIFF end=object/ok t_end=3.366000/4.549000 impact=7.7408/'))
        rc, out = run('run', '--vehicles', 'normal', '--c-lines', bad, '3050186')
        check('a C number changed: status 1', rc == 1, out)
        check('a C number changed: named', 'the C build: DIFFERENT: end=object t_end=3.366000 impact=7.7408' in out, out)
        check('a C number changed: fail', re.search(r'^KILLTICK FAIL', out, re.M) is not None, out)
        none = os.path.join(d, 'none.txt')
        with open(none, 'w') as f:
            f.write(''.join(x for x in text.splitlines(True) if not x.startswith('run kill 3050186 normal ')))
        rc, out = run('run', '--vehicles', 'normal', '--c-lines', none, '3050186')
        check('a C line missing', rc == 1 and 'the C build: DIFFERENT: no line' in out, out)
    print(f'test_killtick_diag: {passed} passed, {failed} failed')
    return 0 if failed == 0 else 1


if __name__ == '__main__':
    sys.exit(main())
