#!/usr/bin/env python3
"""Diff DDR between two runs of one settled folder that differ only in a few keys.

    ref/digiemumac/.venv/bin/python tools/ramdiff.py FOLDER CONTROL.keys TEST.keys

Sessions are deterministic, so at the same emulated time every differing byte is
the test keys' doing. Prints the differing ranges (merged across 64-byte gaps).
"""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import snapcompare as sc
from emu import fwcompare as fc
from emu.session import run_script

BASE, SIZE, CHUNK = 0x40000000, 128 << 20, 1 << 20


def dump(folder, text):
    s = sc.session(folder)
    run_script(s, fc.parse_script(text))
    mem = bytearray()
    for a in range(BASE, BASE + SIZE, CHUNK):
        try:
            mem += s.m.uc.mem_read(a, CHUNK)
        except Exception:
            mem += b'\0' * CHUNK
    ms = s.ms
    s.close()
    return mem, ms


if __name__ == '__main__':
    folder, ck, tk = sys.argv[1:4]
    a, ta = dump(folder, open(ck).read())
    b, tb = dump(folder, open(tk).read())
    print('emulated ms: control %.1f, test %.1f' % (ta, tb))
    ranges, i = [], 0
    while i < SIZE:
        if a[i:i + 4096] == b[i:i + 4096]:
            i += 4096
            continue
        for j in range(i, min(i + 4096, SIZE)):
            if a[j] != b[j]:
                if ranges and j - ranges[-1][1] <= 64:
                    ranges[-1][1] = j + 1
                else:
                    ranges.append([j, j + 1])
        i += 4096
    for lo, hi in ranges[:80]:
        print('%08x-%08x %4d  %s -> %s' % (BASE + lo, BASE + hi, hi - lo, a[lo:min(hi, lo + 12)].hex(), b[lo:min(hi, lo + 12)].hex()))
    print(len(ranges), 'ranges,', sum(h - l for l, h in ranges), 'bytes')
