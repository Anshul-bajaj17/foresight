"""Copies build/data/h6_reflex.bin without the futures' samples (Z, Y), which fs_m3 does not read: every
record as tools/record_traces.py wrote it (see tests/host/reflex_data.h), with has_zy and nzy set to 0.

    python3 tools/strip_reflex.py IN OUT
"""
import struct
import sys

MAGIC = 0x3130585253465346
NE, NF, NW = 72, 9, 74


def main(src, dst):
    data = open(src, 'rb').read()
    out, off, n = [], 0, 0
    while off < len(data):
        h = list(struct.unpack_from('<16q', data, off))
        if h[0] != MAGIC:
            sys.exit(f'{src}: bad record at byte {off}')
        nsched, rows, has_o, has_known, has_model, has_zy, nzy = h[4], h[5], h[6], h[8], h[11], h[12], h[13]
        keep = (18 + 18 + nsched * 3 + rows * (8 + 18 + 2 + 4 + 2 * NE) + (rows * 2 * NE if has_o else 0)
                + (rows * 2 if has_known else 0) + (NW * 2 + 4 * NF + 6 if has_model else 0))
        drop = nzy * (NF + 2) if has_zy else 0
        h[12], h[13] = 0, 0
        out.append(struct.pack('<16q', *h))
        out.append(data[off + 128:off + 192 + 8 * keep])
        off += 192 + 8 * (keep + drop)
        n += 1
    if off != len(data):
        sys.exit(f'{src}: truncated')
    with open(dst, 'wb') as f:
        f.write(b''.join(out))
    print(f'{dst}: {n} cycles, {sum(len(p) for p in out)} bytes')


if __name__ == '__main__':
    main(sys.argv[1], sys.argv[2])
