#!/usr/bin/env python3
"""Check src/parts.c against PV's own code (tests/pvwtf_parts_vectors.json) and tools/parts_ref.py.

    python3 tools/test_parts.py
"""
import ctypes
import json
import os
import random
import subprocess
import sys
import tempfile

here = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, here)
import parts_ref as P  # noqa: E402

SRC = os.path.join(here, '..', 'src')
M = ctypes.c_ulonglong


class CPart(ctypes.Structure):
    _fields_ = [('enabled', ctypes.c_byte), ('logic', ctypes.c_byte), ('invert', ctypes.c_byte), ('sr', ctypes.c_byte),
                ('density', ctypes.c_short), ('length', ctypes.c_short), ('clustering', ctypes.c_short),
                ('rotation', ctypes.c_short), ('force_on', M), ('force_off', M)]


class CCfg(ctypes.Structure):
    _fields_ = [('mode', ctypes.c_byte), ('listen', ctypes.c_byte), ('density', ctypes.c_short),
                ('clustering', ctypes.c_short), ('rotation', ctypes.c_short), ('p', CPart * 4)]


def load():
    out = os.path.join(tempfile.mkdtemp(), 'parts.so')
    subprocess.check_call(['gcc', '-O2', '-Wall', '-Werror', '-shared', '-fPIC', '-o', out,
                           os.path.join(SRC, 'parts.c'), os.path.join(SRC, 'gen.c')])
    g = ctypes.CDLL(out)
    g.parts_pattern.argtypes = [ctypes.POINTER(CCfg), M, ctypes.c_int]
    g.parts_pattern.restype = M
    g.parts_lengths.argtypes = [ctypes.POINTER(CCfg), ctypes.c_int, ctypes.POINTER(ctypes.c_int)]
    return g


def ccfg(mode, gd, gc, gr, listen, parts):
    c = CCfg(mode=mode, listen=listen, density=gd, clustering=gc, rotation=gr)
    for i, p in enumerate(parts):
        c.p[i] = CPart(int(p.enabled), p.logic, int(p.invert), int(p.sr), p.density, p.length, p.clustering,
                       p.rotation, p.force_on, p.force_off)
    return c


def mask(bits, n=64):
    """The first n steps: in locked mode with more enabled parts than steps, each part
    still gets a step, so pv.wtf's pattern is longer than the track; a Digitone track
    keeps its length, so the parts past it do not play (documented in parts.h)."""
    return sum(1 << i for i, b in enumerate(bits) if b and i < n)


def main():
    g = load()
    fails = []
    vs = json.load(open(os.path.join(here, '..', 'tests', 'pvwtf_parts_vectors.json')))['vectors']
    for n, v in enumerate(vs):
        mode = P.BOOLEAN if v['mode'] == 'boolean' else P.LOCKED
        L, sr = v['L'], v['sr']
        bits = [int(x) for x in sr['bits']]
        sr_pat = [bits[(i + sr['tickIndex']) % sr['length']] for i in range(L)]
        parts = []
        for p in v['parts']:
            on = sum(1 << int(i) for i, f in p['forcedBeats'].items() if f == 'on')
            off = sum(1 << int(i) for i, f in p['forcedBeats'].items() if f == 'off')
            parts.append(P.Part(p['enabled'], p['density'], p['length'], p['clustering'], p['rotation'],
                                P.LOGIC.index(p['logic']), p['invert'], p['source'] == 'shift-reg', on, off))
        c = ccfg(mode, int(v['globalDensity']), int(v['globalClustering']), v['globalRotation'], v['listen'], parts)
        got = g.parts_pattern(ctypes.byref(c), mask(sr_pat), L)
        if got != mask((int(x) for x in v['gates']), L):
            fails.append('pv vector #%d (%s, L=%d)' % (n, v['mode'], L))
    # random configurations beyond the vectors' ranges, against the Python port
    rnd = random.Random(3)
    for n in range(6000):
        mode, L = rnd.randint(0, 1), rnd.randint(1, 64)
        parts = [P.Part(i == 0 or rnd.random() < 0.8, rnd.randint(-256, 256), rnd.randint(-1280, 1280),
                        rnd.randint(-256, 256), rnd.randint(-80, 80), rnd.randint(0, 6), rnd.random() < 0.2,
                        rnd.random() < 0.3, rnd.getrandbits(64) & rnd.getrandbits(64) & rnd.getrandbits(64),
                        rnd.getrandbits(64) & rnd.getrandbits(64) & rnd.getrandbits(64)) for i in range(4)]
        for p in parts:
            p.force_off &= ~p.force_on
        gd, gc, gr, listen = rnd.randint(0, 256), rnd.randint(0, 256), rnd.randint(-80, 80), rnd.randint(0, 3)
        sr_pat = [rnd.randint(0, 1) for _ in range(L)]
        lens, outs = P.compute(mode, L, gd, gc, gr, parts, sr_pat)
        want = mask(P.gates(mode, L, lens, outs, listen), L)
        c = ccfg(mode, gd, gc, gr, listen, parts)
        got = g.parts_pattern(ctypes.byref(c), mask(sr_pat), L)
        if got != want:
            fails.append('random #%d mode %d L %d: C %#x Python %#x' % (n, mode, L, got, want))
    for f in fails[:10]:
        print('FAIL', f)
    print('%s: %d failures (%d pv.wtf vectors, 6000 random)' % ('FAILED' if fails else 'OK', len(fails), len(vs)))
    return 1 if fails else 0


if __name__ == '__main__':
    sys.exit(main())
