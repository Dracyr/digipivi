#!/usr/bin/env python3
"""Drive src/live.c the way the firmware will, and compare every step with tools/live_ref.py.

    python3 tools/test_live.py

Per scenario: track and part parameters and forced steps set at random,
live_tick at every step (the UI task runs far more often than steps), the
gate's two reads per step, loop wraps, and knob turns in the middle of a loop.
Also cross-compiles live.c + parts.c + gen.c for the ColdFire.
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

SRC = os.path.join(here, '..', 'src')
FILES = ('live.c', 'parts.c', 'pitch.c', 'gen.c')


def load():
    out = os.path.join(tempfile.mkdtemp(), 'live.so')
    subprocess.check_call(['gcc', '-O2', '-Wall', '-Werror', '-shared', '-fPIC', '-o', out] +
                          [os.path.join(SRC, f) for f in FILES])
    g = ctypes.CDLL(out)
    g.live_init.argtypes = []
    g.live_set.argtypes = [ctypes.c_int] * 3
    g.live_set.restype = ctypes.c_int
    g.live_set_part.argtypes = [ctypes.c_int] * 4
    g.live_set_part.restype = ctypes.c_int
    g.live_force.argtypes = [ctypes.c_int] * 4
    g.live_tick.argtypes = [ctypes.POINTER(ctypes.c_int)]
    g.live_tick.restype = ctypes.c_uint
    g.live_gate.argtypes = [ctypes.c_int] * 3
    g.live_gate.restype = ctypes.c_int
    g.live_note.argtypes = [ctypes.c_int] * 2
    g.live_note.restype = ctypes.c_int
    g.live_set_target.argtypes = [ctypes.c_int] * 3
    g.live_set_target.restype = ctypes.c_int
    g.live_set_offset.argtypes = [ctypes.c_int] * 3
    g.live_set_offset.restype = ctypes.c_int
    g.live_set_lock.argtypes = [ctypes.c_int] * 4
    g.live_set_lock.restype = ctypes.c_int
    g.live_current_mask.argtypes = [ctypes.c_int]
    g.live_current_mask.restype = ctypes.c_ulonglong
    return g


PART_FIELDS = {L.EN: 'enabled', L.PDENS: 'density', L.PLEN: 'length', L.PCLU: 'clustering',
               L.PROT: 'rotation', L.LOGIC: 'logic', L.INV: 'invert', L.SRC: 'sr'}


def scenario(g, rnd, fails):
    t = rnd.randint(0, 7)
    track_len = rnd.choice([16, 16, 32, 64, rnd.randint(1, 64)])
    lens = (ctypes.c_int * 8)(*([16] * 8))
    lens[t] = track_len
    g.live_init()
    g.live_tick(lens)
    tr = L.Track(t)

    def setp(i, v):
        tr.p[i] = g.live_set(t, i, v)

    def setpart(k, i, v):
        kept = g.live_set_part(t, k, i, v)
        setattr(tr.parts[k], PART_FIELDS[i], bool(kept) if i in (L.EN, L.INV, L.SRC) else kept)

    def force(k, s, state):
        g.live_force(t, k, s, state)
        b = 1 << s
        tr.parts[k].force_on &= ~b
        tr.parts[k].force_off &= ~b
        if state == 1:
            tr.parts[k].force_on |= b
        elif state == 0:
            tr.parts[k].force_off |= b

    def random_pitch():
        i = rnd.choice([L.P_MODE, L.P_SCALE, L.P_ROOT, L.P_BASE, L.P_MODAL, L.P_FIFTHS, L.P_RANGE, L.P_IBITS,
                        L.P_DELTA, L.P_RHO, L.P_WINDOW, L.P_ANCHOR])
        setp(i, {L.P_MODE: rnd.randint(0, 1), L.P_SCALE: rnd.randint(0, 7), L.P_ROOT: rnd.randint(0, 11),
                 L.P_BASE: rnd.choice([24, 36, 48, 60, 72]), L.P_MODAL: rnd.randint(0, 6),
                 L.P_FIFTHS: rnd.randint(-6, 6), L.P_RANGE: rnd.choice([12, 24, 36, 48, rnd.randint(1, 60)]),
                 L.P_IBITS: rnd.randint(1, 6), L.P_DELTA: rnd.randint(0, 16), L.P_RHO: rnd.randint(0, 16),
                 L.P_WINDOW: rnd.randint(0, 2), L.P_ANCHOR: rnd.choice([0, 0, 1, 2, 3, 5])}[i])

    def offset(k, v):
        tr.koff[k] = g.live_set_offset(t, k, v)

    def lock(k, s, v):
        tr.locks[k][s] = g.live_set_lock(t, k, s, v)

    def random_offsets():
        r = rnd.random()
        if r < 0.3:
            k = rnd.randint(0, L.KN - 1)
            f = rnd.choice([L.DENS, L.CLU, L.ROT, L.LISTEN] + [L.part_field(pt, q) for pt in range(4)
                                                      for q in (L.PDENS, L.PLEN, L.PCLU, L.PROT)])
            assert g.live_set_target(t, k, f) == f
            tr.target[k] = f
        elif r < 0.6:
            offset(rnd.randint(0, L.KN - 1), rnd.choice([0, rnd.randint(-127, 127), rnd.randint(-20, 20),
                                                         rnd.randint(0, 4)]))
        else:
            k = rnd.randint(0, L.KN - 1)
            v = rnd.choice([L.NOLOCK, 0, rnd.randint(-127, 127), rnd.randint(-16, 16), rnd.randint(0, 4)])
            lock(k, rnd.randint(0, track_len - 1), v)

    def random_knob():
        if rnd.random() < 0.3:
            random_offsets()
            return
        if rnd.random() < 0.25 and tr.p[L.PITCH]:
            random_pitch()
            return
        if rnd.random() < 0.4:
            i = rnd.choice([L.MODE, L.LISTEN, L.DENS, L.CLU, L.ROT])
            setp(i, {L.MODE: rnd.randint(0, 1), L.LISTEN: rnd.randint(0, 3), L.DENS: rnd.randint(0, 256),
                     L.CLU: rnd.randint(0, 256), L.ROT: rnd.randint(-40, 40)}[i])
        else:
            i = rnd.choice(list(PART_FIELDS))
            setpart(rnd.randint(0, 3), i, {L.EN: rnd.randint(0, 1), L.PDENS: rnd.randint(-256, 256),
                                           L.PLEN: rnd.randint(-1280, 1280), L.PCLU: rnd.randint(-256, 256),
                                           L.PROT: rnd.randint(-40, 40), L.LOGIC: rnd.randint(0, 6),
                                           L.INV: rnd.randint(0, 1), L.SRC: rnd.randint(0, 1)}[i])

    setp(L.ON, 1)
    if rnd.random() < 0.3:
        setp(L.LEN, rnd.randint(1, 64))
    for _ in range(rnd.randint(2, 14)):
        random_knob()
    for _ in range(rnd.randint(0, 4)):
        force(rnd.randint(0, 3), rnd.randint(0, 63), rnd.choice([1, 0, -1]))
    if rnd.random() < 0.6:
        for _ in range(rnd.randint(1, 12)):
            random_offsets()
    if rnd.random() < 0.6:
        setp(L.PITCH, 1)
        for _ in range(rnd.randint(0, 6)):
            random_pitch()
    if rnd.random() < 0.5:
        setp(L.SR_LEN, rnd.randint(1, 32))
        setp(L.SR_SEED, rnd.randint(1, 2 ** 31 - 1))
        setp(L.SR_PROB, rnd.choice([0, 64, 128, 200, 256]))
    g.live_tick(lens)

    sr = L.new_sr(tr.p)                     # the register and contour as of the loop's start
    contour = (0, 0)
    change_at = (rnd.randint(1, 3), rnd.randint(0, track_len - 1)) if rnd.random() < 0.6 else None
    for loop in range(5):
        want = tr.loop_pattern(sr, track_len)
        notes, sr_after, contour_after = tr.loop_notes(sr, contour, track_len)
        for step in range(track_len):
            if change_at == (loop, step):     # a knob turn between steps
                random_knob()
                g.live_tick(lens)
                want = want[:step] + tr.loop_pattern(sr, track_len)[step:]
                n2, sr_after, contour_after = tr.loop_notes(sr, contour, track_len)
                notes = notes[:step] + n2[step:]
            a = g.live_gate(t, step, 1)
            b = g.live_gate(t, step, 0)
            if a != want[step] or b != a:
                fails.append('track %d len %d p %s loop %d step %d: C %d/%d, want %d'
                             % (t, track_len, tr.p, loop, step, a, b, want[step]))
                return
            if step == 0:                     # the LEDs' view: the loop the gate is in
                lm = g.live_current_mask(t)
                wm = sum(1 << s for s in range(track_len) if want[s])
                if lm != wm:
                    fails.append('track %d len %d loop %d: current mask C %x, want %x'
                                 % (t, track_len, loop, lm, wm))
                    return
            note = g.live_note(t, step)
            wn = notes[step] if tr.p[L.PITCH] else -1
            if note != wn:
                fails.append('track %d len %d p %s loop %d step %d: note C %d, want %d'
                             % (t, track_len, tr.p, loop, step, note, wn))
                return
            g.live_tick(lens)
        sr, contour = sr_after, contour_after
    other = (t + 1) % 8
    if g.live_gate(other, 0, 1) != -1:
        fails.append('ungated track %d did not return -1' % other)


def cross_size():
    cc = os.environ.get('ELEKLOADER_CROSS', 'm68k-linux-gnu-') + 'gcc'
    d = tempfile.mkdtemp()
    try:
        total = []
        und = set()
        defined = set()
        for f in FILES:
            o = os.path.join(d, f + '.o')
            subprocess.check_call([cc, '-mcpu=54455', '-O2', '-ffreestanding', '-fno-builtin', '-nostdlib',
                                   '-fno-pic', '-fno-pie', '-fomit-frame-pointer', '-Wall', '-Werror',
                                   '-c', '-o', o, os.path.join(SRC, f)])
            sz = subprocess.check_output([cc.replace('gcc', 'size'), o]).decode().splitlines()[1].split()
            total.append((f, int(sz[0]), int(sz[2])))
            nm = subprocess.check_output([cc.replace('gcc', 'nm'), o]).decode().split('\n')
            for line in nm:
                parts = line.split()
                if len(parts) == 2 and parts[0] == 'U':
                    und.add(parts[1])
                elif len(parts) == 3:
                    defined.add(parts[2])
        return 'ColdFire: %s; text %d, bss %d bytes; unresolved: %s' % (
            ', '.join('%s %d' % (f, t) for f, t, _ in total), sum(t for _, t, _ in total),
            sum(b for _, _, b in total), ', '.join(sorted(und - defined)) or 'none')
    except (OSError, subprocess.CalledProcessError) as e:
        return 'ColdFire build failed: %s' % e


def check_dirty(g, fails):
    """The glue writes every lock and offset every tick: only a change may rebuild."""
    lens = (ctypes.c_int * 8)(*([16] * 8))
    g.live_init()
    g.live_set(0, L.ON, 1)
    g.live_tick(lens)
    for k in range(L.KN):
        g.live_set_offset(0, k, 0)
        for st in range(64):
            g.live_set_lock(0, k, st, L.NOLOCK)
    if g.live_tick(lens):
        fails.append('unchanged offsets/locks marked the track dirty')
    g.live_set_lock(0, 0, 3, 5)
    if g.live_tick(lens) != 1:
        fails.append('a new lock did not rebuild')
    g.live_set_lock(0, 0, 3, 5)
    if g.live_tick(lens):
        fails.append('the same lock again rebuilt')
    if g.live_set_target(0, 0, L.P_BASE) != 0:
        fails.append('a pitch field was taken as a target')


def check_moves_parts(g, rnd, fails):
    """A DENS / CLU offset d is the main value moved by 2d: every part follows
    (part densities scale with the main one, clusterings add to it)."""
    lens = (ctypes.c_int * 8)(*([16] * 8))
    for _ in range(300):
        n = rnd.choice([8, 16, 24, 32, 64])
        lens[0] = n
        g.live_init()
        g.live_set(0, L.ON, 1)
        g.live_set(0, L.MODE, rnd.randint(0, 1))
        g.live_set(0, L.LISTEN, rnd.randint(0, 3))
        dens, clu = rnd.randint(20, 236), rnd.randint(20, 236)
        g.live_set(0, L.DENS, dens)
        g.live_set(0, L.CLU, clu)
        for k in range(4):
            g.live_set_part(0, k, L.PDENS, rnd.randint(-256, 256))
            g.live_set_part(0, k, L.PCLU, rnd.randint(-256, 256))
            g.live_set_part(0, k, L.LOGIC, rnd.randint(0, 6))
        which, d = rnd.choice([(L.DENS, 0), (L.CLU, 1)]), rnd.randint(-10, 10)
        g.live_set_offset(0, which[1], d)
        g.live_tick(lens)
        a = g.live_current_mask(0)
        g.live_set_offset(0, which[1], 0)
        g.live_set(0, which[0], (dens if which[0] == L.DENS else clu) + 2 * d)
        g.live_tick(lens)
        b = g.live_current_mask(0)
        if a != b:
            fails.append('offset %d on %d is not the main value moved: %x vs %x' % (d, which[0], a, b))
            return


def main():
    g = load()
    rnd = random.Random(2)
    fails = []
    check_dirty(g, fails)
    check_moves_parts(g, rnd, fails)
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
