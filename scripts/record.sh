#!/bin/bash
# Runs a command and saves what it prints as a transcript (the independent review's F11; PLAN.md decision 64). The
# transcripts of E2, E3 and E4, the host tests, the data test, the stream test and the test build of decision 60
# are made with it; the target tests, the planted defects and the recording on QNX write their own.
#
#   scripts/record.sh <transcript> "<title>" [--qnx] [--append <file>]... -- <command> [<arg>...]
#
# It prints, and writes to <transcript> (which must not exist):
#   <title>, <date, UTC>
#   # Measured on QNX 8.0 under QEMU, on a Windows laptop under WSL 2. Not representative of hardware.
#                                         (with --qnx: a transcript of runs made on QNX)
#   commit: <short commit>                (" with uncommitted changes" after it if the tree has any outside reports/)
#   == <command> <arg>...
#   <everything the command prints, its standard output and its standard error>
#   == <command> <arg>... status <its exit status>
#   == <file>, then the file, for each --append <file> (after the command has ended; "missing" if it is not there)
# Its own exit status is the command's.
set -u -o pipefail
cd "$(dirname "$0")/.." || exit 2
LABEL="# Measured on QNX 8.0 under QEMU, on a Windows laptop under WSL 2. Not representative of hardware."
[ $# -ge 4 ] || { echo "usage: $0 <transcript> \"<title>\" [--qnx] [--append <file>]... -- <command> [<arg>...]" >&2; exit 2; }
out=$1
title=$2
shift 2
qnx=0
appends=()
while [ $# -gt 0 ] && [ "$1" != "--" ]; do
    case "$1" in
    --qnx) qnx=1 ;;
    --append) [ $# -ge 2 ] || { echo "record.sh: --append needs a file" >&2; exit 2; }; appends+=("$2"); shift ;;
    *) echo "record.sh: unknown option $1" >&2; exit 2 ;;
    esac
    shift
done
[ "${1:-}" = "--" ] && [ $# -ge 2 ] || { echo "record.sh: no command after --" >&2; exit 2; }
shift
[ -e "$out" ] && { echo "record.sh: $out exists" >&2; exit 2; }
mkdir -p "$(dirname "$out")" || exit 2
commit=$(git rev-parse --short HEAD 2>/dev/null) || commit=none
if [ -n "$(git status --porcelain -- . ':!reports' 2>/dev/null)" ]; then commit="$commit with uncommitted changes"; fi
{
    echo "$title, $(date -u +%Y-%m-%d)"
    [ "$qnx" -eq 1 ] && echo "$LABEL"
    echo "commit: $commit"
    echo "== $*"
} | tee "$out"
"$@" 2>&1 | tee -a "$out"
rc=${PIPESTATUS[0]}
echo "== $* status $rc" | tee -a "$out"
for f in ${appends[@]+"${appends[@]}"}; do
    echo "== $f" | tee -a "$out"
    if [ -r "$f" ]; then tee -a "$out" < "$f"; else echo "missing" | tee -a "$out"; fi
done
exit "$rc"
