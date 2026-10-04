#!/usr/bin/env python3
"""Drive src/live.c the way the firmware will, and compare every step with tools/live_ref.py.

    python3 tools/test_live.py

Per scenario: parameters set, live_tick at every step (the UI task runs far
more often than steps), the gate's two reads per step, loop wraps, and
parameter changes in the middle of a loop. Also cross-compiles live.c + gen.c
for the ColdFire and prints the size.
"""
import ctypes
import os
import random
import subprocess
import sys
import tempfile

here = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, here)
import live_ref as L  # noqa: E402
import gen_ref as G  # noqa: E402

SRC = os.path.join(here, '..', 'src')


def load():
    out = os.path.join(tempfile.mkdtemp(), 'live.so')
    subprocess.check_call(['gcc', '-O2', '-Wall', '-Werror', '-shared', '-fPIC', '-o', out,
                           os.path.join(SRC, 'live.c'), os.path.join(SRC, 'gen.c')])
    g = ctypes.CDLL(out)
    g.live_init.argtypes = []
    g.live_set.argtypes = [ctypes.c_int] * 3
    g.live_set.restype = ctypes.c_int
    g.live_tick.argtypes = [ctypes.POINTER(ctypes.c_int)]
    g.live_tick.restype = ctypes.c_uint
    g.live_gate.argtypes = [ctypes.c_int] * 3
    g.live_gate.restype = ctypes.c_int
    return g


def scenario(g, rnd, fails):
    t = rnd.randint(0, 7)
    track_len = rnd.choice([16, 16, 32, 64, rnd.randint(1, 64)])
    lens = (ctypes.c_int * 8)(*([16] * 8))
    lens[t] = track_len
    g.live_init()
    g.live_tick(lens)                       # the engine learns the track lengths first
    p = L.defaults(t)

    def setp(i, v):
        p[i] = g.live_set(t, i, v)          # the engine's clamp is the truth

    setp(L.ON, 1)
    if rnd.random() < 0.4:
        setp(L.LEN, rnd.randint(1, 64))
    n = L.loop_len(p, track_len)
    setp(L.K1, rnd.randint(0, n)); setp(L.K2, rnd.randint(0, n))
    setp(L.R1, rnd.randint(-n, n)); setp(L.R2, rnd.randint(-n, n)); setp(L.TRO, rnd.randint(-n, n))
    setp(L.OP, rnd.randint(0, 5))
    setp(L.CLU1, rnd.choice([0, 64, 128, 192, 256, rnd.randint(0, 256)]))
    setp(L.CLU2, rnd.choice([128, rnd.randint(0, 256)]))
    if rnd.random() < 0.5:
        setp(L.SRC2, 1)
        setp(L.SR_LEN, rnd.randint(1, 32))
        setp(L.SR_SEED, rnd.randint(1, 2 ** 31 - 1))
        setp(L.SR_PROB, rnd.choice([0, 64, 128, 200, 256]))
    g.live_tick(lens)

    sr = L.new_sr(p)                         # the register as of the current loop's start
    change_at = (rnd.randint(1, 3), rnd.randint(0, track_len - 1)) if rnd.random() < 0.5 else None
    for loop in range(5):
        want = L.loop_pattern(p, sr, track_len)
        for step in range(track_len):
            if change_at == (loop, step):     # a knob turn between steps
                which = rnd.choice([L.K1, L.R1, L.OP, L.CLU1, L.TRO])
                n = L.loop_len(p, track_len)
                setp(which, {L.K1: rnd.randint(0, n), L.R1: rnd.randint(-n, n), L.OP: rnd.randint(0, 5),
                             L.CLU1: rnd.randint(0, 256), L.TRO: rnd.randint(-n, n)}[which])
                g.live_tick(lens)
                want = want[:step] + L.loop_pattern(p, sr, track_len)[step:]
            a = g.live_gate(t, step, 1)
            b = g.live_gate(t, step, 0)
            if a != want[step] or b != a:
                fails.append('track %d len %d p %s loop %d step %d: C %d/%d, want %d'
                             % (t, track_len, p, loop, step, a, b, want[step]))
                return
            g.live_tick(lens)
        sr = L.advanced(sr, L.loop_len(p, track_len))
    # an ungated track leaves the stored trigs alone
    other = (t + 1) % 8
    if g.live_gate(other, 0, 1) != -1:
        fails.append('ungated track %d did not return -1' % other)


def cross_size():
    cc = os.environ.get('ELEKLOADER_CROSS', 'm68k-linux-gnu-') + 'gcc'
    d = tempfile.mkdtemp()
    try:
        for f in ('live', 'gen'):
            subprocess.check_call([cc, '-mcpu=54455', '-O2', '-ffreestanding', '-fno-builtin', '-nostdlib',
                                   '-fno-pic', '-fno-pie', '-fomit-frame-pointer', '-Wall', '-Werror',
                                   '-c', '-o', os.path.join(d, f + '.o'), os.path.join(SRC, f + '.c')])
        out = subprocess.check_output([cc.replace('gcc', 'size'), os.path.join(d, 'live.o')]).decode()
        und = subprocess.check_output([cc.replace('gcc', 'nm'), '-u', os.path.join(d, 'live.o')]).decode().split()
        text, data, bss = out.splitlines()[1].split()[:3]
        return 'ColdFire live.o: text %s, data %s, bss %s bytes; undefined: %s' % (
            text, data, bss, ', '.join(u for u in und if u != 'U'))
    except (OSError, subprocess.CalledProcessError) as e:
        return 'ColdFire build failed: %s' % e


def main():
    g = load()
    rnd = random.Random(2)
    fails = []
    for _ in range(1500):
        scenario(g, rnd, fails)
        if len(fails) > 5:
            break
    for f in fails[:6]:
        print('FAIL', f)
    print('%s: %d failures in 1500 scenarios (5 loops each, every step, both gate reads)'
          % ('FAILED' if fails else 'OK', len(fails)))
    print(cross_size())
    return 1 if fails else 0


if __name__ == '__main__':
    sys.exit(main())
