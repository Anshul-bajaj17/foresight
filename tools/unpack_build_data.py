#!/usr/bin/env python3
"""Checks the reference data's release asset (PLAN.md decision 54) and unpacks it into build/data, so that the
host tests can run without NumPy.

    python3 -B -I tools/unpack_build_data.py ARCHIVE [--dest DIR] [--sums FILE] [--archive-sums FILE]

DIR is build/data, FILE tests/data/build-data.sha256 and the archive's sum tests/data/build-data-archive.sha256
unless given. In order:
- ARCHIVE's SHA-256 must be the one of the archive's sums file (one line, "<sha256>  <asset's name>");
- DIR must not exist (nothing is written over);
- ARCHIVE must be an xz-compressed tar holding exactly the files the sums list, each once, as a plain file named
  by its name alone (no folder, "..", absolute path or link), with the SHA-256 the sums give it.
The files are written into a temporary folder beside DIR, which is renamed DIR when every check has passed; when
one fails, the temporary folder is removed and DIR is not made. Python's standard library only. Exit status 1 if
any check fails.

tools/pack_build_data.py makes the archive; tests/host/test_build_data_pack.py tests both.
"""
import argparse
import hashlib
import os
import re
import shutil
import sys
import tarfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
LINE = re.compile(r"([0-9a-f]{64})  build/data/([A-Za-z0-9_.-]+)")
ALINE = re.compile(r"([0-9a-f]{64})  ([A-Za-z0-9_.-]+)")
CHUNK = 1 << 20


class Refused(Exception):
    pass


def read_sums(path):
    sums = {}
    with open(path, encoding="utf-8") as f:
        for i, line in enumerate(f.read().splitlines(), 1):
            m = LINE.fullmatch(line)
            if not m or m.group(2) in (".", ".."):
                raise Refused("%s: line %d is not \"<sha256>  build/data/<name>\": %r" % (path, i, line[:100]))
            if m.group(2) in sums:
                raise Refused("%s: %s is listed twice" % (path, m.group(2)))
            sums[m.group(2)] = m.group(1)
    if not sums:
        raise Refused("%s: lists no file" % path)
    return sums


def read_archive_sum(path):
    with open(path, encoding="utf-8") as f:
        lines = f.read().splitlines()
    m = ALINE.fullmatch(lines[0]) if len(lines) == 1 else None
    if not m:
        raise Refused("%s: not one line \"<sha256>  <asset's name>\"" % path)
    return m.group(1), m.group(2)


def file_sha(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for b in iter(lambda: f.read(CHUNK), b""):
            h.update(b)
    return h.hexdigest()


def unpack(archive, tmp, sums):
    seen = set()
    with tarfile.open(archive, "r:xz") as t:
        for m in t:
            if m.name not in sums:
                raise Refused("the archive holds %r, which %s does not list (a name alone is expected)"
                              % (m.name, "the sums"))
            if not m.isreg():
                raise Refused("%s in the archive is not a plain file" % m.name)
            if m.name in seen:
                raise Refused("%s is in the archive twice" % m.name)
            seen.add(m.name)
            src = t.extractfile(m)
            h = hashlib.sha256()
            # the name is one of the sums' names: letters, digits, "_", "." and "-", and not "." or ".."
            with open(os.path.join(tmp, m.name), "xb") as out:
                for b in iter(lambda: src.read(CHUNK), b""):
                    h.update(b)
                    out.write(b)
            if h.hexdigest() != sums[m.name]:
                raise Refused("%s in the archive has SHA-256 %s, not %s" % (m.name, h.hexdigest(), sums[m.name]))
    missing = sorted(set(sums) - seen)
    if missing:
        raise Refused("the archive lacks %s" % ", ".join(missing))
    return len(seen)


def main(argv):
    ap = argparse.ArgumentParser(description="Check the reference data's release asset and unpack it into "
                                             "build/data (PLAN.md decision 54).")
    ap.add_argument("archive")
    ap.add_argument("--dest", default=os.path.join(ROOT, "build", "data"))
    ap.add_argument("--sums", default=os.path.join(ROOT, "tests", "data", "build-data.sha256"))
    ap.add_argument("--archive-sums", default=os.path.join(ROOT, "tests", "data", "build-data-archive.sha256"))
    a = ap.parse_args(argv[1:])
    dest = os.path.abspath(a.dest)
    tmp = dest + ".unpack-tmp"
    made = False
    try:
        sums = read_sums(a.sums)
        want, asset = read_archive_sum(a.archive_sums)
        got = file_sha(a.archive)
        if got != want:
            raise Refused("%s has SHA-256 %s, not %s (%s, %s)" % (a.archive, got, want, asset, a.archive_sums))
        if os.path.lexists(dest):
            raise Refused("%s exists; it is not written over (move it away first)" % dest)
        if os.path.lexists(tmp):
            raise Refused("%s exists (left by an earlier run?); remove it first" % tmp)
        os.makedirs(os.path.dirname(dest), exist_ok=True)
        os.mkdir(tmp)
        made = True
        n = unpack(a.archive, tmp, sums)
        os.rename(tmp, dest)
        made = False
    except (Refused, OSError, tarfile.TarError, EOFError) as e:
        if made:
            shutil.rmtree(tmp)
        sys.exit("unpack_build_data: refused: %s" % e)
    except Exception as e:          # lzma.LZMAError and anything else a damaged archive raises
        if made:
            shutil.rmtree(tmp)
        sys.exit("unpack_build_data: refused: %s: %s" % (type(e).__name__, e))
    print("unpack_build_data: %s (sha256 %s, as %s gives it): %d files into %s, each with the SHA-256 %s gives it"
          % (a.archive, got, os.path.relpath(a.archive_sums, ROOT) if a.archive_sums.startswith(ROOT)
             else a.archive_sums, n, a.dest, os.path.relpath(a.sums, ROOT) if a.sums.startswith(ROOT) else a.sums))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
