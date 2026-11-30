#!/usr/bin/env python3
"""Host tests of the punch engine (src/punch.c, pvpunch): every effect and the combos.

    python3 tools/test_punch.py

Drives punch.c the way pvbase's fire filters do (src/pv.h): punch_step once per step per
track (plus the same step built again now and then, which must not advance anything), the
word's two reads, the notes, velocity, lock and condition filters. Also cross-compiles
punch.c for the ColdFire ($ELEKLOADER_CROSS) and prints its size. tools/punchcheck.py
holds the emulator to this engine, fire by fire.
"""
import ctypes, os, subprocess, sys, tempfile

here = os.path.dirname(os.path.abspath(__file__))
INC = os.path.join(here, '..', 'src')
SRC = os.path.join(INC, 'punch', 'punch.c')
(REPEAT, FRAGMENT, REVERSE, HALF, GATE, THIN, THICKEN, COND,
 OCT_UP, OCT_DOWN, CAMELOT, SCALE, HARMONIZE, VRAMP, DUB, DEVICE) = range(16)


def B(*es):
    return sum(1 << e for e in es)


class Conf(ctypes.Structure):
    """struct punch_conf (src/punch.h)"""
    _fields_ = [('tracks', ctypes.c_ubyte), ('quant', ctypes.c_ubyte), ('repeat_len', ctypes.c_ubyte),
                ('thin_pct', ctypes.c_ubyte), ('gate_pattern', ctypes.c_ushort), ('thicken_pct', ctypes.c_ubyte),
                ('harmonize', ctypes.c_byte), ('dub_slot', ctypes.c_ubyte), ('dub_value', ctypes.c_ubyte),
                ('dev_slot', ctypes.c_ubyte), ('dev_value', ctypes.c_ubyte)]


def load():
    out = os.path.join(tempfile.mkdtemp(), 'punch.so')
    subprocess.check_call([os.environ.get('CC', 'cc'), '-O2', '-Wall', '-Wextra', '-Werror', '-shared', '-fPIC',
                           '-I', INC, '-o', out, SRC])
    g = ctypes.CDLL(out)
    for f, a, r in (('punch_step', [ctypes.c_int] * 3, ctypes.c_int),
                    ('punch_word', [ctypes.c_int, ctypes.c_uint, ctypes.c_int], ctypes.c_uint),
                    ('punch_notes', [ctypes.c_int, ctypes.c_char_p, ctypes.c_int], ctypes.POINTER(ctypes.c_byte)),
                    ('punch_velocity', [ctypes.c_int] * 2, ctypes.c_int),
                    ('punch_lock', [ctypes.c_int] * 3, ctypes.c_int),
                    ('punch_cond', [ctypes.c_int] * 2, ctypes.c_int), ('punch_init', [], None),
                    ('punch_reset', [], None), ('punch_stop', [], None)):
        getattr(g, f).argtypes = a
        getattr(g, f).restype = r
    g.conf = Conf.in_dll(g, 'punch_conf')
    g.want = ctypes.c_ushort.in_dll(g, 'punch_want')
    return g


fails = []


def check(name, got, want):
    if got != want:
        fails.append(name)
        print('FAIL %s:\n  got  %s\n  want %s' % (name, got, want))
    else:
        print('ok   %s' % name)


def reset(g, **conf):
    """the defaults, every track in the mask (the tests' tracks 0 and 1) unless conf says"""
    g.punch_init()
    g.punch_reset()
    g.conf.tracks = 0xff
    for k, v in conf.items():
        setattr(g.conf, k, v)
    g.want.value = 0


def play(g, effects, steps, t=0, start=0, length=64, engage_at=0, release_at=None, dup=True):
    """-> [(real, read, muted)] per fire; effects held from fire engage_at to release_at."""
    out = []
    for i in range(steps):
        real = (start + i) % length
        g.want.value = effects if engage_at <= i and (release_at is None or i < release_at) else 0
        read = g.punch_step(t, real, length)
        if dup and i % 5 == 2:          # the same step built again: no advance
            if g.punch_step(t, real, length) != read:
                fails.append('duplicate build moved the read step')
        w = g.punch_word(t, 1, 1)
        g.punch_word(t, 1, 0)
        out.append((real, read, int(w & 3 == 0)))
    return out


def notes_of(p):
    """an 8-note list -> absolute notes ([-1]: nothing playable)"""
    out = [p[i] for i in range(8)]
    if out[0] < 0:
        return [out[0]]
    return [out[0]] + [out[0] + d for d in out[1:] if d != 0]


def position(g):
    reset(g)
    check('repeat R=4 reads a..a+3 then loops', [x[1] for x in play(g, B(REPEAT), 12, start=20)],
          [20, 21, 22, 23] * 3)
    reset(g, repeat_len=2)
    check('repeat R=2', [x[1] for x in play(g, B(REPEAT), 6, start=5)], [5, 6] * 3)
    reset(g)
    check('engage on the next fire, release back on the real playhead',
          [x[1] for x in play(g, B(REPEAT), 10, start=20, engage_at=2, release_at=7)],
          [20, 21, 22, 23, 24, 25, 22, 27, 28, 29])
    reset(g)
    check('reverse reads backwards, wrapping at the length',
          [x[1] for x in play(g, B(REVERSE), 6, start=2, length=16)], [2, 1, 0, 15, 14, 13])
    reset(g)
    check('half-time: each step twice as long (odd fires muted)',
          [(x[1], x[2]) for x in play(g, B(HALF), 8, start=8)],
          [(8, 0), (8, 1), (9, 0), (9, 1), (10, 0), (10, 1), (11, 0), (11, 1)])
    reset(g)
    check('repeat + half-time: the 4-step slice at half speed',
          [x[1] for x in play(g, B(REPEAT, HALF), 12, start=8) if not x[2]], [8, 9, 10, 11, 8, 9])
    reset(g)
    reads = [x[1] for x in play(g, B(FRAGMENT), 16, start=20)]
    slices = [reads[i:i + 4] for i in range(0, 16, 4)]
    check('fragment: 4-step slices of the anchor bar (16..31), each in order',
          all(16 <= s[0] <= 31 and s[0] % 4 == 0 and s == list(range(s[0], s[0] + 4)) for s in slices), True)
    reset(g)
    reads = [x[1] for x in play(g, B(FRAGMENT, REVERSE), 8, start=20)]
    check('fragment + reverse: each slice read backwards',
          all(reads[i:i + 4] == list(range(reads[i], reads[i] - 4, -1)) and reads[i] % 4 == 3 for i in (0, 4)), True)
    reset(g)
    reads = [x[1] for x in play(g, B(FRAGMENT, REPEAT), 12, start=20)]
    check('fragment + repeat: one slice, repeated', reads[:4] * 3 == reads and reads[0] % 4 == 0, True)
    reset(g)
    check('a step past the length is left alone', g.punch_step(0, 20, 16), 20)


def density(g):
    reset(g, gate_pattern=0x00ff)
    check('gate pattern by real step', [x[2] for x in play(g, B(GATE), 16, start=0, length=16)], [0] * 8 + [1] * 8)
    reset(g, thin_pct=50)
    g.want.value = B(THIN)
    kept = 0
    for i in range(400):
        g.punch_step(0, i % 64, 64)
        kept += g.punch_word(0, 1, 1) & 1
    check('thin 50%: about half of the note trigs fire', 160 < kept < 240, True)
    reset(g, thicken_pct=35)
    g.want.value = B(THICKEN)
    forced = 0
    for i in range(400):
        g.punch_step(0, i % 64, 64)
        w = g.punch_word(0, 0x10, 1)
        if g.punch_word(0, 0x10, 0) != w:
            fails.append('thicken: the two reads disagree')
        forced += w & 1
    check('thicken 35%: about a third of the empty steps fire', 100 < forced < 180, True)
    reset(g, thin_pct=50, thicken_pct=50)
    g.want.value = B(THIN, THICKEN)
    n = 0
    for i in range(800):
        g.punch_step(0, i % 64, 64)
        n += g.punch_word(0, 1 if i % 2 else 0x10, 1) & 1
    check('thin + thicken: trigs move, density about the same (half the steps)', 330 < n < 470, True)
    reset(g)
    g.want.value = B(GATE)
    g.punch_step(0, 2, 64)
    check('gate mutes a lock trig too', g.punch_word(0, 2, 1) & 3, 0)
    reset(g, thicken_pct=100)
    g.want.value = B(THICKEN)
    g.punch_step(0, 0, 64)
    check('thicken leaves a lock trig a lock trig', g.punch_word(0, 2, 1) & 3, 2)
    reset(g)
    g.want.value = B(COND)
    g.punch_step(0, 0, 64)
    check('force conditions: a failed condition passes, a probability passes; '
          'a track whose fire has not taken it yet keeps its outcome',
          (g.punch_cond(0, 0), g.punch_cond(0, -1), g.punch_cond(1, 0)), (1, 1, 0))
    reset(g)
    g.punch_step(0, 0, 64)
    check('no effect: the outcome as it was', (g.punch_cond(0, 0), g.punch_cond(0, -1)), (0, -1))


def notes(g, effects, ns=(60, 64), t=0, root=0):
    reset(g)
    g.want.value = effects
    g.punch_step(t, 0, 64)
    g.punch_word(t, 1, 1)
    enc = [ns[0]] + [n - ns[0] for n in ns[1:]]      # byte 0 a note, then intervals
    b = bytes(((n & 0xff) for n in enc + [0] * (8 - len(enc))))
    p = g.punch_notes(t, b, root)
    return notes_of(p) if p else None


def pitch(g):
    check('no pitch effect: the notes as they were', notes(g, 0), None)
    check('octave up', notes(g, B(OCT_UP)), [72, 76])
    check('octave down', notes(g, B(OCT_DOWN)), [48, 52])
    check('both octave keys: doubled at the octave', notes(g, B(OCT_UP, OCT_DOWN)), [60, 72, 64, 76])
    check('camelot: a fifth up', notes(g, B(CAMELOT)), [67, 71])
    check('camelot + octave up: up the wheel', notes(g, B(CAMELOT, OCT_UP)), [67, 71])
    check('camelot + octave down: down the wheel', notes(g, B(CAMELOT, OCT_DOWN)), [53, 57])
    check('scale swap: major third -> minor third (root C)', notes(g, B(SCALE)), [60, 63])
    check('scale swap is its own inverse on a minor third', notes(g, B(SCALE), ns=(63,)), [64])
    check('scale swap around root D', notes(g, B(SCALE), ns=(66,), root=2), [65])
    check('harmonize: + a fifth', notes(g, B(HARMONIZE), ns=(60,)), [60, 67])
    check('octave up + harmonize', notes(g, B(OCT_UP, HARMONIZE), ns=(60,)), [72, 79])
    check('out of range dropped', notes(g, B(OCT_UP), ns=(120,)), [-1])
    check('no note (-1) stays none', notes(g, B(OCT_UP), ns=(-1,)), [-1])
    reset(g, tracks=0)
    g.want.value = B(OCT_UP, REPEAT)
    check('no track in the mask: nothing happens',
          (g.punch_step(0, 5, 64), g.punch_step(0, 6, 64), bool(g.punch_notes(0, bytes([60] + [0] * 7), 0))),
          (5, 6, False))
    g.punch_init()
    check('the default mask is empty', g.conf.tracks, 0)
    reset(g, tracks=0b1)
    g.want.value = B(OCT_UP)
    g.punch_step(0, 0, 64)
    g.conf.tracks = 0
    g.punch_step(0, 1, 64)
    check('a track leaving the mask drops its effects at its next fire',
          bool(g.punch_notes(0, bytes([60] + [0] * 7), 0)), False)


def expression(g):
    reset(g)
    vs = []
    for i in range(20):
        g.want.value = B(VRAMP)
        g.punch_step(0, i, 64)
        vs.append(g.punch_velocity(0, 100))
    check('velocity ramp: 25% -> 100% over 16 fires', (vs[0], vs[15] == 100, vs[19], vs == sorted(vs)),
          (29, True, 100, True))
    reset(g, dub_slot=70, dub_value=127, dev_slot=12, dev_value=99)
    g.want.value = B(DUB)
    g.punch_step(0, 0, 64)
    check('dub throw locks its slot, leaves others',
          (g.punch_lock(0, 70, -1), g.punch_lock(0, 71, -1), g.punch_lock(0, 69, 0x1000)), (127 << 8, -1, 0x1000))
    g.want.value = B(DEVICE)
    g.punch_step(0, 1, 64)
    check('device slot locks its slot', (g.punch_lock(0, 12, 0x2000), g.punch_lock(0, 70, -1)), (99 << 8, -1))


def timing(g):
    reset(g, quant=1)
    check('beat quantize: engages at the next multiple of 4',
          [x[1] for x in play(g, B(REPEAT), 12, start=1, engage_at=0)], [1, 2, 3, 4, 5, 6, 7, 4, 5, 6, 7, 4])
    reset(g, tracks=0b10)
    r0 = play(g, B(REPEAT), 6, t=0, start=10)
    reset(g, tracks=0b10)
    r1 = play(g, B(REPEAT), 6, t=1, start=10)
    check('track mask: track 0 untouched, track 1 repeats',
          ([x[1] for x in r0], [x[1] for x in r1]), (list(range(10, 16)), [10, 11, 12, 13, 10, 11]))
    reset(g)
    play(g, B(REPEAT), 6, start=10)
    g.punch_stop()
    check('stop resets the anchor', [x[1] for x in play(g, B(REPEAT), 3, start=0)], [0, 1, 2])


def cross_size():
    cc = os.environ.get('ELEKLOADER_CROSS', 'm68k-linux-gnu-') + 'gcc'
    o = os.path.join(tempfile.mkdtemp(), 'punch.o')
    try:
        subprocess.check_call([cc, '-mcpu=54455', '-O2', '-ffreestanding', '-fno-builtin', '-nostdlib', '-fno-pic',
                               '-fno-pie', '-fomit-frame-pointer', '-Wall', '-Wextra', '-Werror', '-I', INC, '-c', '-o', o, SRC])
        sz = subprocess.check_output([cc.replace('gcc', 'size'), o]).decode().splitlines()[1].split()
        und = [ln.split()[1] for ln in subprocess.check_output([cc.replace('gcc', 'nm'), o]).decode().splitlines()
               if ln.split()[:1] == ['U']]
        if und:
            fails.append('punch.c calls outside itself: %s' % und)
        return 'ColdFire: punch.c text %s, bss %s bytes; unresolved: %s' % (sz[0], sz[2], und or 'none')
    except (OSError, subprocess.CalledProcessError) as e:
        return 'ColdFire cross-compile skipped (%s)' % e


def main():
    g = load()
    position(g)
    density(g)
    pitch(g)
    expression(g)
    timing(g)
    print(cross_size())
    print('%d failure(s)' % len(fails))
    sys.exit(1 if fails else 0)


if __name__ == '__main__':
    main()
