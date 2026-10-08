#!/usr/bin/env python3
"""Host tests of the scenes and macros engine (src/perform.c, pvperform).

    python3 tools/test_perform.py

Drives perform_apply the way pvbase's audio-block event does (src/pv.h): 8 voices x 79
parameter words and the global FX record after them, a voice -> track table, one call per
block, the block refilled from the pattern's values before each (the firmware rebuilds it
from its smoothing every block). Also cross-compiles perform.c for the ColdFire
($ELEKLOADER_CROSS) and prints its size. tools/performcheck.py holds the emulator's blocks
to this engine. Ported from the scenes spike's test_scenes.py.
"""
import ctypes, os, subprocess, sys, tempfile

here = os.path.dirname(os.path.abspath(__file__))
SRC = os.path.join(here, '..', 'src', 'perform.c')
LINEAR, START, MID, END = range(4)
FULL, SLOTS, VOICES, FX = 4096, 79, 8, 4
LOCKS, MACROS, DESTS, ROOM, LOCK_BYTES, DEST_BYTES = 32, 8, 4, 188, 4, 3
fails = []


def check(name, got, want):
    if got != want:
        fails.append(name)
        print('FAIL %s:\n  got  %s\n  want %s' % (name, got, want))
    else:
        print('ok   %s' % name)


class Lock(ctypes.Structure):
    """struct perform_lock (src/perform.h)"""
    _fields_ = [('scene1', ctypes.c_ubyte), ('track', ctypes.c_ubyte), ('slot', ctypes.c_ubyte),
                ('mode', ctypes.c_ubyte), ('value', ctypes.c_short)]


class Dest(ctypes.Structure):
    """struct perform_dest (src/perform.h)"""
    _fields_ = [('track', ctypes.c_ubyte), ('slot1', ctypes.c_ubyte), ('depth', ctypes.c_byte),
                ('unused', ctypes.c_ubyte)]


def load():
    out = os.path.join(tempfile.mkdtemp(), 'perform.so')
    subprocess.check_call([os.environ.get('CC', 'cc'), '-O2', '-Wall', '-Wextra', '-Werror', '-shared', '-fPIC',
                           '-I', os.path.join(here, '..', 'src'), '-o', out, SRC])
    g = ctypes.CDLL(out)
    I = ctypes.c_int
    for f, a, r in (('perform_init', [], None), ('perform_lock_set', [I] * 4, I),
                    ('perform_lock_clear_scene', [I], None), ('perform_lock_count', [I], I),
                    ('perform_lock_index', [I] * 2, I), ('perform_lock_mode', [I] * 2, None),
                    ('perform_assign', [I] * 2, None), ('perform_dest_set', [I] * 5, I),
                    ('perform_room', [], I), ('perform_compile', [], None),
                    ('perform_apply', [ctypes.POINTER(ctypes.c_short), ctypes.POINTER(I), ctypes.c_uint], None),
                    ('perform_plan', [], ctypes.c_uint),
                    ('perform_interp', [I] * 4, I), ('perform_default_mode', [I] * 2, I)):
        getattr(g, f).argtypes = a
        getattr(g, f).restype = r
    g.fader = I.in_dll(g, 'perform_fader')
    g.glide = I.in_dll(g, 'perform_glide')
    g.knob = (ctypes.c_ubyte * MACROS).in_dll(g, 'perform_knob')
    g.knob_glide = (I * MACROS).in_dll(g, 'perform_knob_glide')
    g.low = ((ctypes.c_short * SLOTS) * 2).in_dll(g, 'perform_low')
    g.high = ((ctypes.c_short * SLOTS) * 2).in_dll(g, 'perform_high')
    g.locks = (Lock * LOCKS).in_dll(g, 'perform_locks')
    g.dests = ((Dest * DESTS) * MACROS).in_dll(g, 'perform_dests')
    g.a1 = ctypes.c_ubyte.in_dll(g, 'perform_a1')
    g.b1 = ctypes.c_ubyte.in_dll(g, 'perform_b1')
    return g


class Block:
    """A block's words: 8 voices and the FX record, refilled with base before each apply."""
    def __init__(self, base=0x4000):
        self.base = base
        self.w = (ctypes.c_short * (SLOTS * (VOICES + 1)))()
        self.vt = (ctypes.c_int * VOICES)(*([-1] * VOICES))
        self.sounding = (1 << VOICES) - 1   # bit v: voice v sounds (the glue's mask)
        self.refill()

    def refill(self):
        for i in range(len(self.w)):
            self.w[i] = self.base

    def word(self, v, s):
        return self.w[SLOTS * v + s]

    def fx(self, s):
        return self.w[SLOTS * VOICES + s]


def run(g, blk, fader=None, n=400):
    if fader is not None:
        g.fader.value = fader
    for _ in range(n):
        blk.refill()
        g.perform_apply(blk.w, blk.vt, blk.sounding)


def interpolation(g):
    check('linear midpoint', g.perform_interp(0, 0x7f00, FULL // 2, LINEAR), 0x3f80)
    check('linear ends', (g.perform_interp(100, 900, 0, LINEAR), g.perform_interp(100, 900, FULL, LINEAR)), (100, 900))
    check('start: jumps as soon as the fader moves',
          (g.perform_interp(1, 2, 0, START), g.perform_interp(1, 2, 1, START)), (1, 2))
    check('mid: jumps at the middle',
          (g.perform_interp(1, 2, FULL // 2 - 1, MID), g.perform_interp(1, 2, FULL // 2, MID)), (1, 2))
    check('end: only at the end', (g.perform_interp(1, 2, FULL - 1, END), g.perform_interp(1, 2, FULL, END)), (1, 2))


def scenes(g):
    g.perform_init()
    blk = Block()
    blk.vt[0], blk.vt[1], blk.vt[2] = 0, 0, 1      # voices 0, 1 play track 1; voice 2 track 2
    g.perform_lock_set(3, 0, 55, 0x1000)           # scene 4: track 1 slot 55 (filter freq)
    g.perform_assign(-1, 3)
    g.perform_compile()
    run(g, blk, 0)
    check('fader 0, a B-only lock: the pattern value', blk.word(0, 55), 0x4000)
    run(g, blk, FULL)
    check('fader 1: B on every voice of the track', (blk.word(0, 55), blk.word(1, 55)), (0x1000, 0x1000))
    check('another track untouched', blk.word(2, 55), 0x4000)
    check('another slot untouched', blk.word(0, 56), 0x4000)
    check('a voice with no track untouched', blk.word(5, 55), 0x4000)
    b2 = Block(); b2.vt[0] = 0
    run(g, b2, FULL // 2)
    check('B-only, fader half: halfway from the pattern value', b2.word(0, 55), 0x2800)
    g.perform_lock_set(1, 0, 55, 0x7000)           # scene 2: track 1 slot 55
    g.perform_assign(1, 3)
    g.perform_compile()
    b3 = Block(); b3.vt[0] = 0
    run(g, b3, 0)
    check('A and B, fader 0: A', b3.word(0, 55), 0x7000)
    run(g, b3, FULL)
    check('A and B, fader 1: B', b3.word(0, 55), 0x1000)
    run(g, b3, FULL // 4)
    check('A and B, fader 1/4', b3.word(0, 55), 0x7000 + ((0x1000 - 0x7000) * (FULL // 4) >> 12))
    g.perform_lock_set(1, 1, 60, 0x0100)           # scene 2 (A): track 2 slot 60
    g.perform_compile()
    b4 = Block(0x3000); b4.vt[5] = 1
    run(g, b4, 0)
    a0 = b4.word(5, 60)
    run(g, b4, FULL)
    check('an A-only lock: A at 0, the pattern at 1', (a0, b4.word(5, 60)), (0x0100, 0x3000))
    g.perform_assign(3, 3)
    g.perform_compile()
    b5 = Block(); b5.vt[0] = 0
    run(g, b5, FULL // 2)
    check('one scene on both sides: its value all the way', b5.word(0, 55), 0x1000)
    g.perform_assign(-1, -1)
    g.perform_compile()
    run(g, b5, FULL)
    check('nothing assigned: nothing written', b5.word(0, 55), 0x4000)


def plans(g):
    """the interrupt works out what each entry plays once a change: a list compiled twice
    between two blocks (the same index again) is still seen"""
    g.perform_init()
    g.perform_lock_set(0, 0, 55, 0x1000); g.perform_assign(-1, 0); g.perform_compile()
    b = Block(); b.vt[0] = 0
    run(g, b, FULL)
    g.perform_lock_set(0, 0, 55, 0x2000); g.perform_compile()
    g.perform_lock_set(0, 0, 55, 0x3000); g.perform_compile()
    run(g, b, None, 1)
    check('two compiles between blocks: the second plays', b.word(0, 55), 0x3000)
    g.perform_dest_set(0, 0, 0, 56, 10); g.perform_compile()
    g.knob[0] = 127
    run(g, b, None, 400)
    g.perform_dest_set(0, 0, 0, 56, 20); g.perform_compile()
    run(g, b, None, 1)
    check('a depth changed with the knob still: the new offset', b.word(0, 56), 0x4000 + 20 * 256)


def ranges(g):
    g.perform_init()
    g.low[0][17], g.high[0][17] = 0, 0x700         # the algorithm: 0..7
    check('a small range defaults to mid', (g.perform_default_mode(0, 17), g.perform_default_mode(0, 55)),
          (MID, LINEAR))
    g.high[1][25] = 0x100                          # the delay's ping-pong: 0..1
    check('the FX record has its own ranges', (g.perform_default_mode(FX, 25), g.perform_default_mode(0, 25)),
          (MID, LINEAR))
    g.perform_lock_set(0, 2, 17, 0x7f00)           # out of range: clamped
    check('a new lock takes its default mode', g.locks[g.perform_lock_index(0, 0)].mode, MID)
    g.perform_assign(-1, 0); g.perform_compile()
    b = Block(0x200); b.vt[3] = 2
    run(g, b, FULL)
    check('clamped to the parameter max', b.word(3, 17), 0x700)
    run(g, b, FULL // 2 - 200)
    check('discrete: still the A side below the middle', b.word(3, 17), 0x200)
    g.perform_lock_set(0, 2, 17, 0x600)
    g.perform_lock_mode(g.perform_lock_index(0, 0), LINEAR)
    g.perform_compile()
    run(g, b, FULL // 2)
    check('a lock\'s mode changed: linear', b.word(3, 17), 0x400)


def fader_glide(g):
    g.perform_init()
    g.perform_lock_set(0, 0, 55, 0x7f00); g.perform_assign(-1, 0); g.perform_compile()
    b = Block(0); b.vt[0] = 0
    g.glide.value = 0
    g.fader.value = FULL
    g.perform_apply(b.w, b.vt, b.sounding)
    first = g.glide.value
    run(g, b, None, 300)
    check('glide: the first block moves part of the way, then lands', (0 < first < FULL, g.glide.value),
          (True, FULL))
    g.fader.value = FULL + 999
    run(g, b, None, 10)
    check('a fader past the end: the end', g.glide.value, FULL)
    g.fader.value = FULL // 2
    b.refill(); g.perform_apply(b.w, b.vt, b.sounding)
    check('settled, then the fader moves (no compile): it glides, the words follow',
          (FULL // 2 < g.glide.value < FULL, b.word(0, 55) == g.perform_interp(0, 0x7f00, g.glide.value, LINEAR)),
          (True, True))
    run(g, b, None, 300)
    g.knob[3] = 90
    b.refill(); g.perform_apply(b.w, b.vt, b.sounding)
    check('settled, then a knob moves (no compile): it glides, the fader stays',
          (0 < g.knob_glide[3] < 90 << 8, g.glide.value), (True, FULL // 2))
    g.knob[3] = 0
    run(g, b, None, 300)


def pool(g):
    g.perform_init()
    n = sum(g.perform_lock_set(i % 16, i % 4, i % 79, i) for i in range(200))
    check('pool: 32 locks, then full', n, LOCKS)
    check('room: 32 locks take 128 bytes', g.perform_room(), ROOM - LOCKS * LOCK_BYTES)
    g.perform_lock_clear_scene(0)
    check('clearing a scene frees its locks', g.perform_lock_set(15, 3, 78, 1), 1)
    g.perform_init()
    g.perform_lock_set(2, 0, 10, 5); g.perform_lock_set(2, 0, 10, 6); g.perform_lock_set(2, 1, 10, 7)
    check('set twice updates; count per scene', (g.perform_lock_count(2), g.locks[g.perform_lock_index(2, 0)].value),
          (2, 6))
    check('the k-th lock of a scene, or -1', (g.perform_lock_index(2, 1) >= 0, g.perform_lock_index(2, 2)), (True, -1))
    g.perform_lock_set(15, 0, 1, 1)
    g.perform_compile()
    check('compiled: which scenes hold locks', ctypes.c_ushort.in_dll(g, 'perform_locked').value, 1 << 2 | 1 << 15)
    check('out of range: refused', (g.perform_lock_set(16, 0, 1, 1), g.perform_lock_set(0, 5, 1, 1),
                                    g.perform_lock_set(0, 0, 79, 1)), (0, 0, 0))


def room(g):
    """locks (4 bytes) and destinations (3) share the project block's PERFORM_ROOM"""
    g.perform_init()
    for m in range(MACROS):
        for d in range(DESTS):
            g.perform_dest_set(m, d, m % 4, d, 1)
    check('32 destinations take 96 bytes', g.perform_room(), ROOM - 96)
    n = sum(g.perform_lock_set(i % 16, i % 4, i % 79, i) for i in range(40))
    check('then 23 locks fit, not 32', (n, g.perform_room()), (23, 0))
    check('a lock already there still changes', g.perform_lock_set(0, 0, 0, 77), 1)
    g.perform_dest_set(0, 0, 0, -1, 0)
    check('an emptied destination frees 3 bytes', g.perform_room(), 3)
    check('a new lock still does not fit', g.perform_lock_set(15, 3, 70, 1), 0)
    check('a destination does', g.perform_dest_set(0, 0, 1, 40, 10), 1)
    check('changing a routed destination needs no room', g.perform_dest_set(0, 0, 2, 41, -10), 1)


def macros(g):
    g.perform_init()
    g.perform_dest_set(0, 0, 0, 55, -20)           # macro 1: track 1 FREQ -20
    g.perform_dest_set(0, 1, 2, 73, 60)            # and track 3 slot 73 +60
    check('a depth is clamped to -128..127', (g.perform_dest_set(1, 0, 0, 1, 300), g.dests[1][0].depth), (1, 127))
    g.perform_dest_set(1, 0, 0, -1, 0)
    g.perform_compile()
    b = Block(0x4000); b.vt[0], b.vt[1] = 0, 2
    g.knob[0] = 0
    run(g, b)
    check('a knob at 0: nothing', (b.word(0, 55), b.word(1, 73)), (0x4000, 0x4000))
    g.knob[0] = 127
    run(g, b)
    check('a knob at the top: depth units added', (b.word(0, 55), b.word(1, 73)), (0x4000 - 20 * 256, 0x4000 + 60 * 256))
    check('other tracks and slots untouched', (b.word(0, 73), b.word(1, 55)), (0x4000, 0x4000))
    g.knob[0] = 64
    run(g, b)
    check('a knob halfway', b.word(1, 73), 0x4000 + 60 * (64 << 8) // 127)
    g.perform_dest_set(2, 0, 1, 56, 127)
    g.perform_compile()
    b9 = Block(0x7000); b9.vt[4] = 1
    g.knob[2] = 127
    run(g, b9)
    check('clamped to the parameter max', b9.word(4, 56), 0x7f00)
    g.perform_dest_set(2, 0, 0, -1, 0)
    g.perform_compile()
    run(g, b9)
    check('an emptied destination: nothing', b9.word(4, 56), 0x7000)
    g.perform_init()
    g.perform_lock_set(0, 0, 55, 0x2000); g.perform_assign(-1, 0)
    g.perform_dest_set(0, 0, 0, 55, 16)
    g.perform_compile()
    g.knob[0] = 127
    b10 = Block(0x4000); b10.vt[0] = 0
    run(g, b10, FULL)
    check('a macro rides on the scene', b10.word(0, 55), 0x2000 + 16 * 256)
    g.perform_init()
    g.perform_dest_set(0, 0, 0, 55, 100)
    g.perform_compile()
    for i in range(MACROS):
        g.knob_glide[i] = 0
    g.knob[0] = 127
    b11 = Block(0); b11.vt[0] = 0
    b11.refill(); g.perform_apply(b11.w, b11.vt, b11.sounding)
    first = b11.word(0, 55)
    run(g, b11)
    check('a knob glides (no zipper) and lands', (0 < first < 100 * 256, b11.word(0, 55)), (True, 100 * 256))
    g.perform_dest_set(0, 0, 0, 55, 0)
    g.perform_compile()
    run(g, b11)
    check('a destination with depth 0: nothing', b11.word(0, 55), 0)


def fx(g):
    g.perform_init()
    g.high[1][25] = 0x100                          # the delay's ping-pong: 0..1
    g.perform_lock_set(0, FX, 27, 0x7000)          # scene 1: the delay's FDBK
    g.perform_lock_set(0, FX, 25, 0x7f00)          # and ping-pong, out of its range
    g.perform_assign(-1, 0); g.perform_compile()
    b = Block(0x2000); b.vt[0] = 0
    run(g, b, FULL)
    check('a scene on the FX record, clamped to the FX range', (b.fx(27), b.fx(25), b.word(0, 27)),
          (0x7000, 0x100, 0x2000))
    g.perform_init()
    g.perform_dest_set(0, 0, FX, 32, 40)           # macro 1: the reverb's pre-delay +40
    g.perform_compile()
    g.knob[0] = 127
    b2 = Block(0x1000)                             # no voice playing: the FX still move
    run(g, b2)
    check('a macro on the FX record, voices or none', (b2.fx(32), b2.word(0, 32)), (0x1000 + 40 * 256, 0x1000))


def silent(g):
    """the glue's sounding mask: a silent voice keeps the firmware's words, the glides and the
    FX go on, a voice that sounds again gets the plan from its first block"""
    g.perform_init()
    g.perform_lock_set(3, 0, 55, 0x1000)           # scene 4 on B: track 1 slot 55
    g.perform_dest_set(0, 0, FX, 32, 40)           # macro 1: the reverb's pre-delay
    g.perform_assign(-1, 3); g.perform_compile()
    g.knob[0] = 127
    check('a compiled list: records with ops', g.perform_plan(), 1 << 0 | 1 << FX)
    b = Block(); b.vt[0], b.vt[1] = 0, 0
    b.sounding = 1 << 0                            # voice 1 silent
    run(g, b, FULL)
    check('a silent voice keeps its words; the sounding one and the FX move',
          (b.word(0, 55), b.word(1, 55), b.fx(32)), (0x1000, 0x4000, 0x4000 + 40 * 256))
    b.sounding = 0                                 # every voice silent: the glides go on
    g.fader.value = 0
    run(g, b, None, 1)
    moving = g.glide.value
    run(g, b, None, 300)
    check('all silent: the fader still glides, the FX still play', (0 < moving < FULL, g.glide.value, b.fx(32)),
          (True, 0, 0x4000 + 40 * 256))
    g.fader.value = FULL
    run(g, b, None, 300)
    b.sounding = 1 << 1                            # voice 1 starts: its first block is the plan's
    b.refill(); g.perform_apply(b.w, b.vt, b.sounding)
    check('a voice that sounds again: the plan from its first block', (b.word(1, 55), b.word(0, 55)),
          (0x1000, 0x4000))
    g.perform_init(); g.perform_compile()
    check('nothing compiled: no record to write', g.perform_plan(), 0)


def cross_size():
    cc = os.environ.get('ELEKLOADER_CROSS', 'm68k-linux-gnu-') + 'gcc'
    o = os.path.join(tempfile.mkdtemp(), 'perform.o')
    try:
        subprocess.check_call([cc, '-mcpu=54455', '-Os', '-ffreestanding', '-fno-builtin', '-nostdlib', '-fno-pic',
                               '-fno-pie', '-fomit-frame-pointer', '-Wall', '-Wextra', '-Werror',
                               '-I', os.path.join(here, '..', 'src'), '-c', '-o', o, SRC])
        sz = subprocess.check_output([cc.replace('gcc', 'size'), o]).decode().splitlines()[1].split()
        und = [ln.split()[1] for ln in subprocess.check_output([cc.replace('gcc', 'nm'), o]).decode().splitlines()
               if ln.split()[:1] == ['U']]
        if und:
            fails.append('perform.c calls outside itself: %s' % und)
        if sz[1] != '0':
            fails.append('perform.c has writable initialized data: %s bytes' % sz[1])
        return 'ColdFire: perform.c text %s, data %s, bss %s bytes; unresolved: %s' % (sz[0], sz[1], sz[2], und or 'none')
    except (OSError, subprocess.CalledProcessError) as e:
        return 'ColdFire cross-compile skipped (%s)' % e


def main():
    g = load()
    interpolation(g)
    scenes(g)
    plans(g)
    ranges(g)
    fader_glide(g)
    pool(g)
    room(g)
    macros(g)
    fx(g)
    silent(g)
    print(cross_size())
    print('%d failure(s)' % len(fails))
    sys.exit(1 if fails else 0)


if __name__ == '__main__':
    main()
