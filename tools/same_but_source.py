#!/usr/bin/env python3
"""A scene recorded on QNX against the host build's (decision 37): fs_rec's stream of one scene (QNX) must be the host
build's (fs_scene on the same tree) byte for byte, apart from the four texts of the scene line that say where it was
recorded, which must each be the QNX one, exactly once, and none of them the host's:

  - the source:          "recorded on QNX 8.0 under QEMU, in step mode" for "recorded from the C build on the host";
  - the panel's p.head.src2, "this scene: " and the source;
  - foot.right and p.c5: the wording the user approved for a QNX build (decision 36, F-Q1), "C build" made
    "QNX build" where it names the build.

Every other line is compared as bytes, and the scene line too once those four texts are put back to the host's.
Used by tests/host/test_rec_stream.sh (on streams made on the host) and scripts/record_scenes_qnx.sh (on the
recordings made on the VM), before the identity fields are added to the scene line.

    python3 -B -I tools/same_but_source.py HOST.jsonl QNX.jsonl

Prints one line; exit 0 when they are the same in that sense, 1 when not, 2 on a usage or input error."""
import sys

SRC_HOST = 'recorded from the C build on the host'
SRC_QNX = 'recorded on QNX 8.0 under QEMU, in step mode'
FOOT_HOST = 'this C build: shown to be the same design (kill 3050010: see the panel), not re-measured'
FOOT_QNX = 'this QNX build: shown to be the same design (kill 3050010: see the panel), not re-measured'
C5_TAIL = ("was shown to be the same design (the same outcome in each of 301 scenarios for all four vehicles; in kill "
           "3050010 its commands differ from the reference's after the kill: a killed AI cannot deliver a cycle begun "
           "in the kill's tick), not re-measured")
C5_HOST = 'Every rate here comes from RESULTS-3: the Python reference on the host. The C build recorded here ' + C5_TAIL
C5_QNX = 'Every rate here comes from RESULTS-3: the Python reference on the host. The QNX build recorded here ' + C5_TAIL
# as the stream's writer (src/sim/feed.c) writes them: no space after ':' or ','; none of these texts needs escaping
PAIRS = [('"source":"%s"' % SRC_QNX, '"source":"%s"' % SRC_HOST),
         ('"p.head.src2":["this scene: %s","muted"]' % SRC_QNX, '"p.head.src2":["this scene: %s","muted"]' % SRC_HOST),
         ('"foot.right":["%s","muted"]' % FOOT_QNX, '"foot.right":["%s","muted"]' % FOOT_HOST),
         ('"p.c5":["%s","ink"]' % C5_QNX, '"p.c5":["%s","ink"]' % C5_HOST)]


def main(argv):
    if len(argv) != 3:
        print('usage: same_but_source.py HOST.jsonl QNX.jsonl')
        return 2
    try:
        host = open(argv[1], 'rb').read()
        qnx = open(argv[2], 'rb').read()
    except OSError as e:
        print('same_but_source: %s' % e)
        return 2
    hl, ql = host.split(b'\n'), qnx.split(b'\n')
    bad = []
    if len(hl) != len(ql):
        bad.append('%d lines, the host build\'s %d' % (len(ql) - 1, len(hl) - 1))
    if not hl[0].startswith(b'{"t":"scene",') or not ql[0].startswith(b'{"t":"scene",'):
        bad.append('the first line of each is not a scene line')
    for i, (a, b) in enumerate(zip(hl[1:], ql[1:]), 2):
        if a != b:
            bad.append('line %d differs' % i)
            break
    try:
        line = ql[0].decode('utf-8')
    except UnicodeDecodeError:
        line = ''
        bad.append('the scene line is not UTF-8')
    for q, h in PAIRS:
        if line.count(q) != 1 or line.count(h) != 0:
            bad.append('the scene line holds %s %d times (1 expected), the host\'s %d times (0 expected)' %
                       (q[:q.index(':')], line.count(q), line.count(h)))
        line = line.replace(q, h)
    if line.encode('utf-8') != hl[0]:
        bad.append('the scene line differs beyond the four texts of its source')
    if bad:
        print('same_but_source: %s against %s: %s' % (argv[2], argv[1], '; '.join(bad)))
        return 1
    print('same_but_source: %s is %s byte for byte (%d lines), apart from the four texts that say where it was recorded'
          % (argv[2], argv[1], len(ql) - 1))
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv))
