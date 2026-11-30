#!/usr/bin/env python3
"""Check src/gen.c against tools/gen_ref.py and tools/euclid_ref.py, bit for bit.

    python3 tools/test_gen.py

Builds gen.c for the host (gcc), loads it with ctypes, and compares every
function: exhaustively over n <= 64 where that is small, randomly elsewhere.
Also cross-compiles gen.c with the ColdFire flags and prints its code size.
"""
import ctypes
import os
import random
import subprocess
import sys
import tempfile

here = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, here)
import gen_ref as R  # noqa: E402
import euclid_ref as E  # noqa: E402

SRC = os.path.join(here, '..', 'src')
HARNESS = os.path.join(here, '..', 'tests', 'harness')
M = ctypes.c_ulonglong


class SR(ctypes.Structure):
    _fields_ = [('bits', ctypes.c_uint), ('seed', ctypes.c_uint), ('length', ctypes.c_int),
                ('prob', ctypes.c_int)]


def load():
    out = os.path.join(tempfile.mkdtemp(), 'gen.so')
    subprocess.check_call([os.environ.get('CC', 'cc'), '-O2', '-Wall', '-Werror', '-shared', '-fPIC',
                           '-I', SRC, '-o', out,
                           os.path.join(SRC, 'rhythm', 'pattern.c'),
                           os.path.join(SRC, 'turing', 'shiftreg.c'),
                           os.path.join(HARNESS, 'gentest.c')])
    g = ctypes.CDLL(out)
    for name, args in (('gen_euclid', [ctypes.c_int] * 2), ('gen_anti_start', [ctypes.c_int] * 2),
                       ('gen_anti_end', [ctypes.c_int] * 2), ('gen_morph', [ctypes.c_int] * 3),
                       ('gen_rotate', [M, ctypes.c_int, ctypes.c_int]),
                       ('gen_interp', [M, M, ctypes.c_int, ctypes.c_int]),
                       ('gen_logic', [M, M, ctypes.c_int, ctypes.c_int]),
                       ('gen_dn2', [ctypes.c_int] * 7)):
        f = getattr(g, name); f.argtypes = args; f.restype = M
    g.gen_pulses.argtypes = [ctypes.c_int] * 2; g.gen_pulses.restype = ctypes.c_int
    g.gen_sr_init.argtypes = [ctypes.POINTER(SR), ctypes.c_int, ctypes.c_uint]; g.gen_sr_init.restype = None
    g.gen_sr_tick.argtypes = [ctypes.POINTER(SR)]; g.gen_sr_tick.restype = ctypes.c_int
    return g


def cross_size():
    cc = os.environ.get('ELEKLOADER_CROSS', 'm68k-linux-gnu-') + 'gcc'
    obj = os.path.join(tempfile.mkdtemp(), 'gen.o')
    try:
        subprocess.check_call([cc, '-mcpu=54455', '-O2', '-ffreestanding', '-fno-builtin', '-nostdlib',
                               '-fno-pic', '-fno-pie', '-fomit-frame-pointer', '-Wall', '-Werror',
                               '-I', SRC, '-c', '-o', obj, os.path.join(SRC, 'rhythm', 'pattern.c')])
        out = subprocess.check_output([cc.replace('gcc', 'size'), obj]).decode().splitlines()[1].split()
        und = subprocess.check_output([cc.replace('gcc', 'nm'), '-u', obj]).decode().split()
        return 'ColdFire: text %s, data %s, bss %s bytes; undefined symbols: %s' % (
            out[0], out[1], out[2], ', '.join(u for u in und if u != 'U') or 'none')
    except (OSError, subprocess.CalledProcessError) as e:
        return 'ColdFire build failed: %s' % e


def main():
    g = load()
    rnd = random.Random(1)
    fails = []
    n_checks = 0

    def check(name, got, want):
        nonlocal n_checks
        n_checks += 1
        if got != want:
            fails.append('%s: C %#x, Python %#x' % (name, got, want))

    m = R.to_mask
    for n in range(1, 65):
        for k in range(0, n + 1):
            check('euclid(%d,%d)' % (k, n), g.gen_euclid(k, n), m(R.euclid(k, n)))
            check('anti_start(%d,%d)' % (k, n), g.gen_anti_start(k, n), m(R.anti_start(k, n)))
            check('anti_end(%d,%d)' % (k, n), g.gen_anti_end(k, n), m(R.anti_end(k, n)))
            for c in range(0, 257, 16):
                check('morph(%d,%d,%d)' % (k, n, c), g.gen_morph(k, n, c), m(R.morph(k, n, c)))
        for d in range(0, 257):
            if g.gen_pulses(d, n) != R.pulses(d, n):
                fails.append('pulses(%d,%d)' % (d, n))
    for _ in range(20000):
        n = rnd.randint(1, 64)
        a = [rnd.randint(0, 1) for _ in range(n)]
        b = list(a); rnd.shuffle(b)
        if rnd.random() < 0.2:
            b = [rnd.randint(0, 1) for _ in range(n)]
        t = rnd.randint(0, 256)
        check('interp n=%d t=%d' % (n, t), g.gen_interp(m(a), m(b), n, t), m(R.interp(a, b, t)))
        r = rnd.randint(-200, 200)
        check('rotate n=%d r=%d' % (n, r), g.gen_rotate(m(a), n, r), m(E.rot(a, r)) if n else 0)
        for op, name in enumerate(['none', 'and', 'or', 'xor', 'nand', 'nor', 'mask']):
            check('logic %s' % name, g.gen_logic(m(a), m(b), n, op), m(R.logic(a, b, name)))
        k1, k2 = rnd.randint(0, n), rnd.randint(0, n)
        r1, r2, tro = (rnd.randint(-80, 80) for _ in range(3))
        op = rnd.randint(0, 3)
        check('dn2 %s' % ((n, k1, r1, k2, r2, op, tro),), g.gen_dn2(n, k1, r1, k2, r2, op, tro),
              E.to_mask(E.generate(n, k1, r1, k2, r2, op, tro)))
    for _ in range(300):
        length, seed, prob = rnd.randint(1, 32), rnd.randint(1, 2 ** 32 - 1), rnd.choice([0, 1, 64, 128, 200, 255, 256])
        cs = SR(); g.gen_sr_init(ctypes.byref(cs), length, seed); cs.prob = prob
        ps = R.SR(length, seed); ps.prob = prob
        check('sr init', cs.bits, sum(b << i for i, b in enumerate(ps.bits)))
        for step in range(70):
            check('sr tick %d' % step, g.gen_sr_tick(ctypes.byref(cs)), ps.tick())
            check('sr bits %d' % step, cs.bits, sum(b << i for i, b in enumerate(ps.bits)))

    for f in fails[:20]:
        print('FAIL', f)
    print('%s: %d failures in %d checks (plus pulses for every density and n)' % (
        'FAILED' if fails else 'OK', len(fails), n_checks))
    print(cross_size())
    return 1 if fails else 0


if __name__ == '__main__':
    sys.exit(main())
