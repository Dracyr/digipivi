#!/usr/bin/env python3
"""Check src/pitch.c against PV's own code (tests/pvwtf_pitch_vectors.json) and tools/pitch_ref.py.

    python3 tools/test_pitch.py

Builds pitch.c + gen.c for the host (gcc), loads them with ctypes, replays every pv.wtf
vector and compares random states (wider than the vectors) with the Python port; then
cross-compiles pitch.c with the ColdFire flags and prints its size and undefined symbols.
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
import pitch_ref as P  # noqa: E402
import gen_ref as G  # noqa: E402

SRC = os.path.join(here, '..', 'src')
C = ctypes.c_byte


class Cfg(ctypes.Structure):
    _fields_ = [(n, C) for n in ('scale', 'root', 'base', 'modal', 'fifths', 'range', 'mode', 'ibits',
                                 'delta', 'rho', 'window', 'anchor', 'invert', 'stretch')] + [('kmask', ctypes.c_ushort)]


class Contour(ctypes.Structure):
    _fields_ = [('pitch', ctypes.c_short), ('cycle', ctypes.c_short)]


class SR(ctypes.Structure):
    _fields_ = [('bits', ctypes.c_uint), ('seed', ctypes.c_uint), ('length', ctypes.c_int),
                ('prob', ctypes.c_int), ('tick_index', ctypes.c_int)]


def load():
    out = os.path.join(tempfile.mkdtemp(), 'pitch.so')
    subprocess.check_call([os.environ.get('CC', 'cc'), '-O2', '-Wall', '-Wextra', '-Werror', '-shared', '-fPIC', '-o', out,
                           os.path.join(SRC, 'pitch.c'), os.path.join(SRC, 'gen.c'), os.path.join(SRC, 'gensr.c')])
    g = ctypes.CDLL(out)
    pc, pk, ps = ctypes.POINTER(Cfg), ctypes.POINTER(Contour), ctypes.POINTER(SR)
    for name, args, res in (('pitch_degrees', [pc], ctypes.c_int),
                            ('pitch_interval', [ctypes.c_int] * 3 + [ctypes.c_uint], ctypes.c_int),
                            ('pitch_contour_reset', [pk], None), ('pitch_contour_cycle', [pc, pk], None),
                            ('pitch_contour_tick', [pc, pk, ctypes.c_uint], None),
                            ('pitch_note', [pc, ctypes.c_uint, ctypes.c_int, pk], ctypes.c_int),
                            ('pitch_step', [pc, ps, pk], ctypes.c_int),
                            ('pitch_loop', [pc, ps, pk, ctypes.c_int, ctypes.POINTER(ctypes.c_ubyte)], None),
                            ('gen_sr_init', [ps, ctypes.c_int, ctypes.c_uint], None)):
        f = getattr(g, name)
        f.argtypes, f.restype = args, res
    return g


def ccfg(q):
    return Cfg(*q.fields())


def cross_size():
    cc = os.environ.get('ELEKLOADER_CROSS', 'm68k-linux-gnu-') + 'gcc'
    obj = os.path.join(tempfile.mkdtemp(), 'pitch.o')
    try:
        subprocess.check_call([cc, '-mcpu=54455', '-O2', '-ffreestanding', '-fno-builtin', '-nostdlib',
                               '-fno-pic', '-fno-pie', '-fomit-frame-pointer', '-Wall', '-Werror',
                               '-c', '-o', obj, os.path.join(SRC, 'pitch.c')])
        out = subprocess.check_output([cc.replace('gcc', 'size'), obj]).decode().splitlines()[1].split()
        sec = subprocess.check_output([cc.replace('gcc', 'size'), '-A', obj]).decode()
        ro = sum(int(l.split()[1]) for l in sec.splitlines() if l.startswith('.rodata'))
        und = subprocess.check_output([cc.replace('gcc', 'nm'), '-u', obj]).decode().split()
        return ('ColdFire: text %s (of which .rodata %d: interval table %d, scales %d), data %s, bss %s bytes; '
                'undefined symbols: %s' % (out[0], ro, P.GRID * P.GRID * 9 * 2, 8 * 12 + 8, out[1], out[2],
                                           ', '.join(u + (' (gen.c)' if u.startswith('gen_') else '') for u in und if u != 'U') or 'none'))
    except (OSError, subprocess.CalledProcessError) as e:
        return 'ColdFire build failed: %s' % e


def main():
    g = load()
    v = json.load(open(P.VPATH))
    fails = []
    counts = {}

    def check(kind, name, got, want):
        counts[kind] = counts.get(kind, 0) + 1
        if got != want:
            fails.append('%s %s: C %s, want %s' % (kind, name, got, want))

    if open(P.TPATH).read() != P.table_source():
        fails.append('src/pitch_table.h is stale: python3 tools/pitch_ref.py --write-table')

    # pv.wtf vectors
    for d, r, nb, s in v['interval']:
        got = ''.join(str(g.pitch_interval(d, r, nb, x) + 4) for x in range(1 << nb))
        check('interval', (d, r, nb), got, s)
    for row in v['absolute']:
        q = P.cfg_from(row[:6], (row[7], row[8]), mode=P.ABSOLUTE)
        check('absolute', row, g.pitch_note(ctypes.byref(ccfg(q)), row[9], row[6], None), row[10])
    for n, cv in enumerate(v['contour']):
        q = P.cfg_from(cv['q'], cv['d'], mode=P.INTERVALS, ibits=cv['ibits'], delta=cv['delta'], rho=cv['rho'],
                       window=cv['window'], anchor=cv['anchor'])
        cq, c = ccfg(q), Contour()
        g.pitch_contour_reset(ctypes.byref(c))
        bits, length, got = cv['bits0'], cv['length'], []
        for beat, nb in enumerate(cv['newBits']):
            if beat % cv['cycle'] == 0:
                g.pitch_contour_cycle(ctypes.byref(cq), ctypes.byref(c))
            bits = P.shift(bits, length, int(nb))
            g.pitch_contour_tick(ctypes.byref(cq), ctypes.byref(c), bits)
            got.append(g.pitch_note(ctypes.byref(cq), bits, length, ctypes.byref(c)))
        check('contour', '#%d' % n, got, [int(x) for x in cv['notes'].split()])

    # random states, wider than the vectors, against the Python port
    rnd = random.Random(11)

    def rand_cfg(mode):
        return P.Cfg(scale=rnd.randrange(9), kmask=rnd.choice([0, rnd.getrandbits(12), rnd.getrandbits(16)]), root=rnd.randrange(12), base=rnd.randint(0, 80),
                     modal=rnd.randint(-60, 60), fifths=rnd.randint(-6, 6), range=rnd.randint(1, 120), mode=mode,
                     ibits=rnd.randint(1, 6), delta=rnd.randrange(17), rho=rnd.randrange(17),
                     window=rnd.randrange(3), anchor=rnd.choice([0, 0, 1, 2, 3, 5, 8, 12]),
                     invert=rnd.randint(0, 1) if rnd.random() < 0.4 else 0,
                     stretch=rnd.randint(-7, 7) if rnd.random() < 0.4 else 0)
    for _ in range(40000):
        q = rand_cfg(P.ABSOLUTE)
        length = rnd.choice([rnd.randint(1, 32), rnd.randint(24, 32)])
        bits = rnd.getrandbits(32)
        if rnd.random() < 0.1:
            bits = rnd.choice([0, 0xffffffff, (1 << length) - 1])
        check('random absolute', (q.fields(), length, bits),
              g.pitch_note(ctypes.byref(ccfg(q)), bits, length, None), P.note(q, bits, length))
    for _ in range(40000):
        q = rand_cfg(P.INTERVALS)
        r = P.degrees(q)
        c = Contour(pitch=rnd.randint(-40, r + 40))
        bits = rnd.getrandbits(32)
        want = P.contour_tick(q, c.pitch, bits)
        g.pitch_contour_tick(ctypes.byref(ccfg(q)), ctypes.byref(c), bits)
        check('random contour tick', (q.fields(), bits), c.pitch, want)
        check('random contour note', (q.fields(), c.pitch),
              g.pitch_note(ctypes.byref(ccfg(q)), bits, 16, ctypes.byref(c)), P.note(q, bits, 16, want))
    # whole loops through gen_sr (pitch_loop), against gen_ref.SR + pitch_ref
    for _ in range(1500):
        q = rand_cfg(rnd.choice([P.ABSOLUTE, P.INTERVALS]))
        length, seed, prob = rnd.randint(1, 32), rnd.randint(1, 2 ** 32 - 1), rnd.choice([0, 64, 128, 200, 256])
        steps, loops = rnd.randint(1, 64), 3
        cs, cc = SR(), Contour()
        g.gen_sr_init(ctypes.byref(cs), length, seed)
        cs.prob = prob
        g.pitch_contour_reset(ctypes.byref(cc))
        ps = G.SR(length, seed)
        ps.prob = prob
        pitch, want, got = 0, [], []
        for loop in range(loops):
            buf = (ctypes.c_ubyte * steps)()
            g.pitch_loop(ctypes.byref(ccfg(q)), ctypes.byref(cs), ctypes.byref(cc), steps, buf)
            got += list(buf)
            if q.anchor and loop % q.anchor == 0:
                pitch = 0
            for _s in range(steps):
                ps.tick()
                b = sum(x << i for i, x in enumerate(ps.bits))
                if q.mode == P.INTERVALS:
                    pitch = P.contour_tick(q, pitch, b)
                want.append(max(0, min(127, P.note(q, b, length, pitch))))
        check('random loop', (q.fields(), length, seed, prob, steps), got, want)

    for f in fails[:20]:
        print('FAIL', f)
    print('%s: %d failures; %s' % ('FAILED' if fails else 'OK', len(fails),
                                   ', '.join('%s %d' % kv for kv in counts.items())))
    print(cross_size())
    return 1 if fails else 0


if __name__ == '__main__':
    sys.exit(main())
