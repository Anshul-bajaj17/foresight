#!/usr/bin/env python3
"""Which scene stream is the newest (viewer/DESIGN.md 3.8). Python standard library only.

    viewer/newest.py [--dir <reports/scenes>]

Prints the newest stream in reports/scenes/, named <where>-<YYYYMMDD>-<commit>[-wip].jsonl[.gz]
(<where> host or qnx), relative to the current directory. Ends 1 when there is none.

"Newest" is by the run, not by the file's own time alone (Trimaran's newest.py found why: a clone
or a checkout writes every file at one moment, in the order of the names):

1. the date in the file's name (the UTC day of the run);
2. then the time of the commit in its name, as git has it; a commit git does not know counts by the
   time the file was last written;
3. then a recording that is not -wip before one that is, then the time the file was last written,
   then the name.
"""
import glob
import os
import re
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
NAME = re.compile(r"^(host|qnx)-(\d{8})-([0-9a-f]{4,40})(-wip)?\.jsonl(\.gz)?$")


def commit_time(commit):
    """The commit's time as git has it in this repository, or None."""
    try:
        out = subprocess.run(["git", "show", "-s", "--format=%ct", commit + "^{commit}"], cwd=ROOT,
                             capture_output=True, text=True, timeout=20)
        if out.returncode != 0 or not out.stdout.strip():
            return None
        return float(out.stdout.strip().splitlines()[-1])
    except (OSError, subprocess.SubprocessError, ValueError):
        return None


def streams(directory):
    """The streams in a directory, newest first."""
    found = []
    for path in glob.glob(os.path.join(directory, "*.jsonl*")):
        m = NAME.match(os.path.basename(path))
        if not m:
            continue
        mtime = os.path.getmtime(path)
        t = commit_time(m.group(3))
        found.append((m.group(2), mtime if t is None else t, m.group(4) is None, mtime, path))
    found.sort(key=lambda f: f[4])
    found.sort(key=lambda f: f[:4], reverse=True)
    return [f[4] for f in found]


def newest(directory=None):
    s = streams(directory or os.path.join(ROOT, "reports", "scenes"))
    return s[0] if s else None


def main():
    args = sys.argv[1:]
    directory = None
    if args[:1] == ["--dir"] and len(args) == 2:
        directory = args[1]
    elif args:
        print(__doc__, file=sys.stderr)
        return 2
    path = newest(directory)
    if path is None:
        return 1
    print(os.path.relpath(path))
    return 0


if __name__ == "__main__":
    sys.exit(main())
