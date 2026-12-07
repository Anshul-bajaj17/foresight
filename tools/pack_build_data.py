#!/usr/bin/env python3
"""Packs the reference data (build/data) into one xz-compressed tar, the release asset of PLAN.md decision 54.

    python3 -B -I tools/pack_build_data.py OUT [--data DIR] [--sums FILE]

DIR is build/data and FILE tests/data/build-data.sha256 unless given. DIR must hold exactly the files FILE lists
(lines "<sha256>  build/data/<name>"), each with its sum; then OUT, which must not exist, is written: a tar of
those files by their names alone, sorted, each a plain file of mode 0644, owner 0 and time 0, compressed with xz
at preset 9. The same data gives the same archive, byte for byte, with the same Python and liblzma. Prints the
archive's size and SHA-256 (the line tests/data/build-data-archive.sha256 holds). Python's standard library only:
no NumPy. Exit status 1, and no OUT, if anything does not match.

tools/unpack_build_data.py does the reverse, with the checks; tests/host/test_build_data_pack.py tests both.
"""
import argparse
import hashlib
import io
import lzma
import os
import re
import sys
import tarfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
LINE = re.compile(r"([0-9a-f]{64})  build/data/([A-Za-z0-9_.-]+)")
CHUNK = 1 << 20


def read_sums(path):
    """{name: sha256} from a build-data.sha256 file; exits on a line of another form or a name given twice."""
    sums = {}
    with open(path, encoding="utf-8") as f:
        for i, line in enumerate(f.read().splitlines(), 1):
            m = LINE.fullmatch(line)
            if not m or m.group(2) in (".", ".."):
                sys.exit("%s: line %d is not \"<sha256>  build/data/<name>\": %r" % (path, i, line[:100]))
            if m.group(2) in sums:
                sys.exit("%s: %s is listed twice" % (path, m.group(2)))
            sums[m.group(2)] = m.group(1)
    if not sums:
        sys.exit("%s: lists no file" % path)
    return sums


def file_sha(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for b in iter(lambda: f.read(CHUNK), b""):
            h.update(b)
    return h.hexdigest()


def main(argv):
    ap = argparse.ArgumentParser(description="Pack build/data into the release asset (PLAN.md decision 54).")
    ap.add_argument("out")
    ap.add_argument("--data", default=os.path.join(ROOT, "build", "data"))
    ap.add_argument("--sums", default=os.path.join(ROOT, "tests", "data", "build-data.sha256"))
    a = ap.parse_args(argv[1:])
    if os.path.lexists(a.out):
        sys.exit("pack_build_data: %s exists; it is not written over" % a.out)
    sums = read_sums(a.sums)
    try:
        present = sorted(os.listdir(a.data))
    except OSError as e:
        sys.exit("pack_build_data: %s" % e)
    extra = [n for n in present if n not in sums]
    missing = [n for n in sorted(sums) if n not in present]
    if extra or missing:
        sys.exit("pack_build_data: %s does not hold exactly the files of %s: not listed %s, missing %s"
                 % (a.data, a.sums, extra, missing))
    for n in sorted(sums):
        p = os.path.join(a.data, n)
        if os.path.islink(p) or not os.path.isfile(p):
            sys.exit("pack_build_data: %s is not a plain file" % p)
        got = file_sha(p)
        if got != sums[n]:
            sys.exit("pack_build_data: %s has SHA-256 %s, not %s (%s)" % (p, got, sums[n], a.sums))
    tmp = a.out + ".pack-tmp"
    if os.path.lexists(tmp):
        sys.exit("pack_build_data: %s exists (left by an earlier run?); remove it first" % tmp)
    total = 0
    try:
        with lzma.open(tmp, "wb", format=lzma.FORMAT_XZ, check=lzma.CHECK_CRC64, preset=9) as xz:
            with tarfile.open(fileobj=xz, mode="w", format=tarfile.USTAR_FORMAT) as t:
                for n in sorted(sums):
                    p = os.path.join(a.data, n)
                    ti = tarfile.TarInfo(n)
                    ti.size = os.path.getsize(p)
                    ti.mode, ti.uid, ti.gid, ti.uname, ti.gname, ti.mtime = 0o644, 0, 0, "", "", 0
                    with open(p, "rb") as f:
                        t.addfile(ti, f)
                    total += ti.size
        # the data must not have changed while it was packed
        with tarfile.open(tmp, "r:xz") as t:
            for m in t.getmembers():
                h = hashlib.sha256()
                f = t.extractfile(m)
                for b in iter(lambda: f.read(CHUNK), b""):
                    h.update(b)
                if h.hexdigest() != sums.get(m.name):
                    raise ValueError("%s in the archive does not match its sum" % m.name)
        os.rename(tmp, a.out)
    except (OSError, ValueError, tarfile.TarError, lzma.LZMAError) as e:
        if os.path.isfile(tmp):
            os.remove(tmp)
        sys.exit("pack_build_data: %s" % e)
    print("pack_build_data: %d files, %d bytes, into %s: %d bytes, sha256 %s"
          % (len(sums), total, a.out, os.path.getsize(a.out), file_sha(a.out)))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
