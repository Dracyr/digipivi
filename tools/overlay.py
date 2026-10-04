#!/usr/bin/env python3
"""Decode a probe mod's debug overlay (pixel bits in the bottom rows) from snap PNGs.

    python3 tools/overlay.py DIR SNAP [SNAP ...]

Reads DIR/<snap>-custom.png (tools/snapcompare.py output). Layout (bit 0 leftmost, 2 px apart):
  y=0: last key id (8) | last flags (8) | key events (8) | combo matches (8)
  y=2: active track's step-1 word (16) | track index (8) | setTrig calls (8)
"""
import struct, sys, zlib


def readpng(p):
    d = open(p, 'rb').read(); i = 8; idat = b''
    while i < len(d):
        n, = struct.unpack('>I', d[i:i + 4]); t = d[i + 4:i + 8]; c = d[i + 8:i + 8 + n]; i += 12 + n
        if t == b'IHDR': w, h, bd, ct = struct.unpack('>IIBB', c[:10])
        elif t == b'IDAT': idat += c
    raw = zlib.decompress(idat); bpp = {0: 1, 2: 3, 6: 4, 4: 2}[ct]; stride = w * bpp
    rows = []; prev = bytearray(stride); o = 0
    for y in range(h):
        f = raw[o]; line = bytearray(raw[o + 1:o + 1 + stride]); o += 1 + stride
        for x in range(stride):
            a = line[x - bpp] if x >= bpp else 0; b = prev[x]; c = prev[x - bpp] if x >= bpp else 0
            if f == 1: line[x] = (line[x] + a) & 255
            elif f == 2: line[x] = (line[x] + b) & 255
            elif f == 3: line[x] = (line[x] + (a + b) // 2) & 255
            elif f == 4:
                pp = a + b - c; pa, pb, pc = abs(pp - a), abs(pp - b), abs(pp - c)
                line[x] = (line[x] + (a if pa <= pb and pa <= pc else b if pb <= pc else c)) & 255
        rows.append(line); prev = line
    return w, h, bpp, rows


if __name__ == '__main__':
    d = sys.argv[1]
    for snap in sys.argv[2:]:
        w, h, bpp, rows = readpng('%s/%s-custom.png' % (d, snap)); sc = w // 128
        px = lambda x, y: rows[(63 - y) * sc + sc // 2][(x * sc + sc // 2) * bpp] > 128
        val = lambda x, y, n: sum(1 << i for i in range(n) if px(x + 2 * i, y))
        print('%-12s id=%3d flags=%#04x ev=%3d match=%3d | step1=%#06x trk=%d set=%d' % (
            snap, val(0, 0, 8), val(16, 0, 8), val(32, 0, 8), val(48, 0, 8), val(0, 2, 16), val(32, 2, 8), val(48, 2, 8)))
