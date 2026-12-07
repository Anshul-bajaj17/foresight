#!/usr/bin/env python3
"""The reference data as a release asset (PLAN.md decision 54): tools/pack_build_data.py packs build/data into one
xz-compressed tar, and tools/unpack_build_data.py checks such an archive and unpacks it into build/data, so the host
tests can run without NumPy.

The packer must write only data that matches tests/data/build-data.sha256 (all of its files, no other), and the same
archive, byte for byte, each time. The unpacker must take only an archive whose SHA-256 is the one in
tests/data/build-data-archive.sha256, holding exactly the files of build-data.sha256 as plain files with those sums,
must never write outside its destination or over an existing one, and must leave nothing behind when it refuses.

The data here is made up (a few small files with sums written for the test); the real archive is checked where it
is used: tools/unpack_build_data.py checks it against tests/data/build-data-archive.sha256. The last checks read the two sums files of the repository.

    python3 -B -I tests/host/test_build_data_pack.py [PACK UNPACK]      (make data-test runs it)

PACK and UNPACK are tools/pack_build_data.py and tools/unpack_build_data.py unless given (to show the test failing
on a changed copy). Each check prints "  ok:   ..." or "  FAIL: ...: <what was found>", then
"test_build_data_pack: N passed, M failed"; the status is 1 if any failed.
"""
import hashlib
import io
import lzma
import os
import re
import subprocess
import sys
import tarfile
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
PACK = sys.argv[1] if len(sys.argv) > 2 else os.path.join(ROOT, "tools", "pack_build_data.py")
UNPACK = sys.argv[2] if len(sys.argv) > 2 else os.path.join(ROOT, "tools", "unpack_build_data.py")
ASSET = "foresight-build-data.tar.xz"

PASSED, FAILED = [0], [0]


def check(ok, what, found=""):
    if ok:
        PASSED[0] += 1
        print("  ok:   " + what)
    else:
        FAILED[0] += 1
        print("  FAIL: %s: %s" % (what, found))


def sha(b):
    return hashlib.sha256(b).hexdigest()


def file_sha(p):
    with open(p, "rb") as f:
        return sha(f.read())


# the made-up data: three files, one large enough to span several tar blocks
FILES = {
    "h3_vehicle.bin": bytes((i * 37 + (i >> 8)) & 0xFF for i in range(70000)),
    "h4_scenarios.txt": b"# made up for the test\n3000013 child\n3010001 object\n",
    "h9_runs.txt": b"",
}


def write_sums(path, files, extra=""):
    with open(path, "w") as f:
        for n in sorted(files):
            f.write("%s  build/data/%s\n" % (sha(files[n]), n))
        f.write(extra)


def make_data(d, files):
    os.makedirs(d)
    for n, b in files.items():
        with open(os.path.join(d, n), "wb") as f:
            f.write(b)


def run(*args):
    r = subprocess.run([sys.executable, "-B", "-I"] + list(args), stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    return r.returncode, r.stdout.decode(errors="replace")


def pack(out, data, sums):
    return run(PACK, out, "--data", data, "--sums", sums)


def unpack(archive, dest, sums, asums):
    return run(UNPACK, archive, "--dest", dest, "--sums", sums, "--archive-sums", asums)


def write_asums(path, archive):
    with open(path, "w") as f:
        f.write("%s  %s\n" % (file_sha(archive), ASSET))


def craft(path, members):
    """An xz tar of the members given as (name, bytes or None for a symlink, kind)."""
    buf = io.BytesIO()
    with tarfile.open(fileobj=buf, mode="w", format=tarfile.USTAR_FORMAT) as t:
        for name, data in members:
            ti = tarfile.TarInfo(name)
            ti.mode, ti.mtime = 0o644, 0
            if data is None:
                ti.type, ti.linkname = tarfile.SYMTYPE, "/etc/hostname"
                t.addfile(ti)
            else:
                ti.size = len(data)
                t.addfile(ti, io.BytesIO(data))
    with open(path, "wb") as f:
        f.write(lzma.compress(buf.getvalue(), format=lzma.FORMAT_XZ))


def listing(d):
    out = []
    for base, dirs, files in os.walk(d):
        for n in files + dirs:
            out.append(os.path.relpath(os.path.join(base, n), d))
    return sorted(out)


def expect_refused(d, tag, what, archive, sums, asums=None):
    """unpack must refuse ARCHIVE: status not 0, the destination not made, nothing left in d but the inputs."""
    if asums is None:
        asums = os.path.join(d, tag + ".asums")
        write_asums(asums, archive)
    before = listing(d)
    dest = os.path.join(d, tag + "-dest")
    st, text = unpack(archive, dest, sums, asums)
    check(st != 0, "unpack refuses %s" % what, "status %d: %s" % (st, text.strip()[-200:]))
    check(not os.path.exists(dest) and listing(d) == before,
          "unpack refusing %s makes no destination and leaves nothing behind" % what,
          sorted(set(listing(d)) - set(before)))


def main():
    with tempfile.TemporaryDirectory() as d:
        data = os.path.join(d, "data")
        make_data(data, FILES)
        sums = os.path.join(d, "build-data.sha256")
        write_sums(sums, FILES)

        # the packer
        a1, a2 = os.path.join(d, "a1.tar.xz"), os.path.join(d, "a2.tar.xz")
        st, text = pack(a1, data, sums)
        check(st == 0 and os.path.isfile(a1), "pack: data matching its sums is packed", "status %d: %s" % (st, text))
        st, text = pack(a2, data, sums)
        same = os.path.isfile(a1) and os.path.isfile(a2) and file_sha(a1) == file_sha(a2)
        check(st == 0 and same, "pack: packing the same data twice gives the same archive, byte for byte",
              "status %d" % st)
        names, plain = [], True
        try:
            with tarfile.open(a1, "r:xz") as t:
                for m in t.getmembers():
                    names.append(m.name)
                    plain = plain and m.isreg() and m.mode == 0o644 and m.uid == 0 and m.gid == 0 \
                        and m.mtime == 0 and m.uname == "" and m.gname == ""
                    if m.isreg():
                        plain = plain and t.extractfile(m).read() == FILES.get(m.name)
        except (tarfile.TarError, OSError, lzma.LZMAError) as e:
            names, plain = ["(unreadable: %s)" % e], False
        check(names == sorted(FILES), "pack: the archive holds the files by their names alone, sorted", names)
        check(plain and names != [], "pack: each member is a plain file, mode 0644, owner 0, time 0, with the "
              "file's bytes", names)
        check(("sha256 " + (file_sha(a1) if os.path.isfile(a1) else "?")) in pack(os.path.join(d, "a3.tar.xz"),
              data, sums)[1], "pack: prints the archive's SHA-256", "")

        st, text = pack(a1, data, sums)
        check(st != 0 and os.path.isfile(a2) and file_sha(a1) == file_sha(a2) if os.path.isfile(a1) else False,
              "pack: refuses to write over an existing archive", "status %d" % st)
        for tag, what, change in [
                ("changed", "a file whose sum differs", lambda p: open(os.path.join(p, "h4_scenarios.txt"), "ab")
                 .write(b"x")),
                ("extra", "a file its sums do not list", lambda p: open(os.path.join(p, "h5_net.bin"), "wb")
                 .write(b"\0")),
                ("missing", "data without one of its files", lambda p: os.remove(os.path.join(p, "h9_runs.txt")))]:
            p = os.path.join(d, "data-" + tag)
            make_data(p, FILES)
            change(p)
            out = os.path.join(d, tag + ".tar.xz")
            st, text = pack(out, p, sums)
            check(st != 0 and not os.path.exists(out), "pack: refuses %s, and writes no archive" % what,
                  "status %d" % st)
        bad_sums = os.path.join(d, "bad.sha256")
        write_sums(bad_sums, FILES, "not a sum line\n")
        out = os.path.join(d, "badsums.tar.xz")
        st, text = pack(out, data, bad_sums)
        check(st != 0 and not os.path.exists(out), "pack: refuses a sums file with a line it does not understand",
              "status %d" % st)
        sub_sums = os.path.join(d, "sub.sha256")
        with open(sub_sums, "w") as f:
            f.write("%s  build/data/x/h9_runs.txt\n" % sha(b""))
        st, text = pack(os.path.join(d, "sub.tar.xz"), data, sub_sums)
        check(st != 0, "pack: refuses a sums line naming a file below a folder of build/data", "status %d" % st)

        # the unpacker, on the good archive
        asums = os.path.join(d, "archive.sha256")
        if os.path.isfile(a1):
            write_asums(asums, a1)
        dest = os.path.join(d, "out", "build", "data")
        st, text = unpack(a1, dest, sums, asums)
        got = {n: open(os.path.join(dest, n), "rb").read() for n in listing(dest)} if os.path.isdir(dest) else {}
        check(st == 0 and got == FILES, "unpack: the archive's files, with their bytes, and no others",
              "status %d: %s; files %s" % (st, text.strip()[-200:], sorted(got)))
        check(listing(os.path.join(d, "out")) == ["build", "build/data"] + ["build/data/" + n for n in sorted(FILES)],
              "unpack: nothing but the destination is left (no temporary folder)", listing(os.path.join(d, "out")))
        st, text = unpack(a1, dest, sums, asums)
        check(st != 0 and {n: open(os.path.join(dest, n), "rb").read() for n in listing(dest)} == FILES,
              "unpack: refuses a destination that exists, and leaves it as it was", "status %d" % st)
        empty = os.path.join(d, "empty-dest")
        os.mkdir(empty)
        st, text = unpack(a1, empty, sums, asums)
        check(st != 0 and listing(empty) == [] and not os.path.exists(empty + ".unpack-tmp"),
              "unpack: refuses a destination that exists as an empty folder (a rename would replace it)",
              "status %d, %s" % (st, listing(empty)))

        # the unpacker, refusing
        wrong = os.path.join(d, "wrong.sha256")
        with open(wrong, "w") as f:
            f.write("%s  %s\n" % ("0" * 64, ASSET))
        expect_refused(d, "asum", "an archive whose SHA-256 is not the one given", a1, sums, wrong)
        for tag, what, members in [
                ("extra", "an archive with a file its sums do not list",
                 [(n, FILES[n]) for n in sorted(FILES)] + [("h5_net.bin", b"\0")]),
                ("dotdot", "a member named with \"..\"",
                 [(n, FILES[n]) for n in sorted(FILES)] + [("../h4_scenarios.txt", FILES["h4_scenarios.txt"])]),
                ("abs", "a member named with an absolute path",
                 [(n, FILES[n]) for n in sorted(FILES)] + [("/tmp/h9_runs.txt", b"")]),
                ("sub", "a member below a folder",
                 [("x/" + n, FILES[n]) for n in sorted(FILES)]),
                ("changed", "a member whose bytes do not match its sum",
                 [(n, FILES[n] + (b"x" if n == "h3_vehicle.bin" else b"")) for n in sorted(FILES)]),
                ("missing", "an archive without one of the files",
                 [(n, FILES[n]) for n in sorted(FILES) if n != "h4_scenarios.txt"]),
                ("twice", "an archive with a file twice",
                 [(n, FILES[n]) for n in sorted(FILES)] + [("h9_runs.txt", b"")]),
                ("link", "a member that is a symbolic link",
                 [(n, FILES[n]) for n in sorted(FILES) if n != "h9_runs.txt"] + [("h9_runs.txt", None)])]:
            arc = os.path.join(d, "craft-%s.tar.xz" % tag)
            craft(arc, members)
            expect_refused(d, tag, what, arc, sums)
        # a link whose target holds the very bytes the link's name should have: only the plain-file rule refuses it
        twin = {"a.bin": b"the same bytes\n", "b.bin": b"the same bytes\n"}
        twin_sums = os.path.join(d, "twin.sha256")
        write_sums(twin_sums, twin)
        arc = os.path.join(d, "craft-twinlink.tar.xz")
        buf = io.BytesIO()
        with tarfile.open(fileobj=buf, mode="w", format=tarfile.USTAR_FORMAT) as t:
            ti = tarfile.TarInfo("a.bin")
            ti.size, ti.mode = len(twin["a.bin"]), 0o644
            t.addfile(ti, io.BytesIO(twin["a.bin"]))
            ti = tarfile.TarInfo("b.bin")
            ti.type, ti.linkname = tarfile.SYMTYPE, "a.bin"
            t.addfile(ti)
        with open(arc, "wb") as f:
            f.write(lzma.compress(buf.getvalue(), format=lzma.FORMAT_XZ))
        expect_refused(d, "twinlink", "a link to a file with the same bytes", arc, twin_sums)
        notxz = os.path.join(d, "notxz.tar.xz")
        with open(notxz, "wb") as f:
            f.write(b"not an archive\n")
        expect_refused(d, "notxz", "a file that is not an xz tar", notxz, sums)
        expect_refused(d, "badsums", "with a sums file it does not understand", a1, bad_sums, asums)

    # the repository's own sums files
    real = os.path.join(ROOT, "tests", "data", "build-data.sha256")
    with open(real) as f:
        lines = f.read().splitlines()
    good = [l for l in lines if re.fullmatch(r"[0-9a-f]{64}  build/data/[A-Za-z0-9_.-]+", l)]
    check(len(lines) == 22 and good == lines, "tests/data/build-data.sha256: 22 files of build/data, one per line",
          "%d lines, %d of the form" % (len(lines), len(good)))
    asset = os.path.join(ROOT, "tests", "data", "build-data-archive.sha256")
    try:
        with open(asset) as f:
            alines = f.read().splitlines()
    except OSError as e:
        alines = ["(%s)" % e]
    check(len(alines) == 1 and re.fullmatch(r"[0-9a-f]{64}  " + re.escape(ASSET), alines[0]) is not None,
          "tests/data/build-data-archive.sha256: one line, the SHA-256 of %s" % ASSET, alines)

    print("test_build_data_pack: %d passed, %d failed" % (PASSED[0], FAILED[0]))
    return 1 if FAILED[0] else 0


if __name__ == "__main__":
    sys.exit(main())
