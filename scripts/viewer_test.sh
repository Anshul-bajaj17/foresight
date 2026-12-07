#!/bin/bash
# make viewer-test: the viewer against a scene stream (viewer/DESIGN.md 6.2, tests/host/test_viewer.py).
#
#   scripts/viewer_test.sh [--record] [<stream.jsonl[.gz]>]
#
# With no stream named: the newest in reports/scenes/, by viewer/newest.py (the date in its name, then
# the time of its commit). Prints everything but the "ok:" lines; ends 0 when every check passes, 1 on
# any failure, 2 when it cannot run (no stream, no browser).
# --record keeps the whole output, ok lines too, as reports/scenes/viewer-test-<YYYYMMDD>-<commit>.txt
# (with -wip when the worktree has changes), the run for the record.
set -u
cd "$(dirname "$0")/.." || exit 2

record=0
if [ "${1:-}" = "--record" ]; then
    record=1
    shift
fi
stream=${1:-}
if [ -z "$stream" ]; then
    if ! stream=$(python3 -B -I viewer/newest.py); then
        echo "viewer-test: no stream in reports/scenes/ (host- or qnx-<date>-<commit>.jsonl.gz); name one" >&2
        exit 2
    fi
    echo "viewer-test: the newest stream, $stream"
fi
if [ ! -f "$stream" ]; then
    echo "viewer-test: no such stream: $stream" >&2
    exit 2
fi

out=$(python3 -B -I tests/host/test_viewer.py "$stream")
r=$?
printf '%s\n' "$out" | grep -v '^  ok:'
if [ $record -eq 1 ]; then
    commit=$(git rev-parse --short HEAD 2>/dev/null || echo nogit)
    wip=""
    [ -n "$(git status --porcelain 2>/dev/null)" ] && wip="-wip"
    mkdir -p reports/scenes
    keep="reports/scenes/viewer-test-$(date -u +%Y%m%d)-$commit$wip.txt"
    printf '%s\n' "$out" > "$keep"
    echo "viewer-test: kept as $keep"
fi
if [ $r -eq 0 ] || [ $r -eq 2 ]; then
    exit $r
fi
exit 1
