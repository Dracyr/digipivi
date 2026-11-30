#!/usr/bin/env python3
"""Host tests of the macros and scenes engine (src/perform.c, pvperform).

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
SRC = os.path.join(here, '..', 'src', 'perform', 'perform.c')
FULL, SLOTS, VOICES, FX = 4096, 79, 8, 4
SCENES, MACROS, DESTS = 16, 8, 4
fails = []


def check(name, got, want):
    if got != want:
        fails.append(name)
        print('FAIL %s:\n  got  %s\n  want %s' % (name, got, want))
    else:
        print('ok   %s' % name)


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
    for f, a, r in (('perform_init', [], None), ('perform_scene_value', [I] * 3, None),
                    ('perform_scene_clear', [I], None),
                    ('perform_assign', [I] * 2, None), ('perform_dest_set', [I] * 5, None),
                    ('perform_compile', [], None),
                    ('perform_apply', [ctypes.POINTER(ctypes.c_short), ctypes.POINTER(I), ctypes.c_uint], None),
                    ('perform_plan', [], ctypes.c_uint)):
        getattr(g, f).argtypes = a
        getattr(g, f).restype = r
    g.fader = I.in_dll(g, 'perform_fader')
    g.glide = I.in_dll(g, 'perform_glide')
    g.knob = (ctypes.c_ubyte * MACROS).in_dll(g, 'perform_knob')
    g.knob_glide = (I * MACROS).in_dll(g, 'perform_knob_glide')
    g.low = ((ctypes.c_short * SLOTS) * 2).in_dll(g, 'perform_low')
    g.high = ((ctypes.c_short * SLOTS) * 2).in_dll(g, 'perform_high')
    g.scene = ((ctypes.c_ubyte * MACROS) * SCENES).in_dll(g, 'perform_scene')
    g.scene_set = (ctypes.c_ubyte * SCENES).in_dll(g, 'perform_scene_set')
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


def offset(depth, value):
    """a destination's offset at a macro value << 8 (perform.c plan)"""
    v = depth * value
    return abs(v) // 127 * (1 if v >= 0 else -1)


def scenes(g):
    """a scene sets macro values; the fader morphs each macro from its knob (the base) to B's"""
    g.perform_init()
    blk = Block()
    blk.vt[0], blk.vt[1], blk.vt[2] = 0, 0, 1      # voices 0, 1 play track 1; voice 2 track 2
    g.perform_dest_set(0, 0, 0, 55, 40)            # macro 1: track 1 slot 55, +40 at the top
    g.perform_dest_set(1, 0, 1, 60, -20)           # macro 2: track 2 slot 60, -20
    g.knob[0], g.knob[1] = 32, 100
    g.perform_scene_value(3, 0, 127)               # scene 4: macro 1 at the top, macro 2 not set
    g.perform_assign(-1, 3)
    g.perform_compile()
    run(g, blk, 0)
    check('fader 0: the knobs', (blk.word(0, 55), blk.word(2, 60)),
          (0x4000 + offset(40, 32 << 8), 0x4000 + offset(-20, 100 << 8)))
    run(g, blk, FULL)
    check('fader 1: B\'s value on every voice of the track', (blk.word(0, 55), blk.word(1, 55)),
          (0x4000 + 40 * 256, 0x4000 + 40 * 256))
    check('a macro B does not set: its knob', blk.word(2, 60), 0x4000 + offset(-20, 100 << 8))
    check('another slot, a voice with no track untouched', (blk.word(0, 56), blk.word(5, 55)), (0x4000, 0x4000))
    run(g, blk, FULL // 2)
    mid = (32 << 8) + ((((127 - 32) << 8) * (FULL // 2)) >> 12)
    check('fader half: halfway from the knob', blk.word(0, 55), 0x4000 + offset(40, mid))
    g.knob[0] = 0
    run(g, blk, FULL)
    check('the knob moved, fader 1: B still', blk.word(0, 55), 0x4000 + 40 * 256)
    g.perform_scene_value(1, 0, 0)                 # scene 2 (A): macro 1 at 0
    g.perform_assign(1, 3)
    g.perform_compile()
    g.knob[0] = 64
    run(g, blk, 0)
    check('a fade\'s A at 0: A\'s value, not the knob', blk.word(0, 55), 0x4000)
    run(g, blk, FULL // 4)
    check('A to B, fader 1/4', blk.word(0, 55), 0x4000 + offset(40, ((127 << 8) * (FULL // 4)) >> 12))
    g.perform_scene_value(3, 0, -1)                # macro 1 cleared from scene 4
    g.perform_compile()
    run(g, blk, FULL)
    check('a value cleared: the knob at B\'s end', blk.word(0, 55), 0x4000 + offset(40, 64 << 8))
    g.perform_assign(-1, -1)
    g.perform_compile()
    run(g, blk, FULL)
    check('nothing assigned: the knobs', blk.word(0, 55), 0x4000 + offset(40, 64 << 8))
    check('compiled: which scenes set a macro', ctypes.c_ushort.in_dll(g, 'perform_used').value, 1 << 1)
    g.perform_scene_clear(1)
    g.perform_compile()
    check('a scene cleared', (ctypes.c_ushort.in_dll(g, 'perform_used').value, g.scene_set[1]), (0, 0))
    g.perform_scene_value(0, 0, 300)
    g.perform_scene_value(16, 0, 1)
    g.perform_scene_value(0, 8, 1)
    check('a value clamped to 127; out of range ignored', (g.scene[0][0], sum(g.scene_set)), (127, 1))


def plans(g):
    """the interrupt works out each offset once a change: a list compiled twice between two
    blocks (the same index again) is still seen"""
    g.perform_init()
    g.perform_dest_set(0, 0, 0, 55, 40)
    g.perform_scene_value(0, 0, 32); g.perform_assign(-1, 0); g.perform_compile()
    b = Block(); b.vt[0] = 0
    run(g, b, FULL)
    g.perform_scene_value(0, 0, 64); g.perform_compile()
    g.perform_scene_value(0, 0, 127); g.perform_compile()
    run(g, b, None, 1)
    check('two compiles between blocks: the second plays', b.word(0, 55), 0x4000 + 40 * 256)
    g.perform_dest_set(0, 0, 0, 55, 20); g.perform_compile()
    run(g, b, None, 1)
    check('a depth changed with the knobs still: the new offset', b.word(0, 55), 0x4000 + 20 * 256)


def fader_glide(g):
    g.perform_init()
    g.perform_dest_set(0, 0, 0, 55, 127)
    g.perform_scene_value(0, 0, 127); g.perform_assign(-1, 0); g.perform_compile()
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
          (FULL // 2 < g.glide.value < FULL,
           b.word(0, 55) == offset(127, ((127 << 8) * g.glide.value) >> 12)), (True, True))
    run(g, b, None, 300)
    g.knob[3] = 90
    b.refill(); g.perform_apply(b.w, b.vt, b.sounding)
    check('settled, then a knob moves (no compile): it glides, the fader stays',
          (0 < g.knob_glide[3] < 90 << 8, g.glide.value), (True, FULL // 2))
    g.knob[3] = 0
    run(g, b, None, 300)


def macros(g):
    g.perform_init()
    g.perform_dest_set(0, 0, 0, 55, -20)           # macro 1: track 1 FREQ -20
    g.perform_dest_set(0, 1, 2, 73, 60)            # and track 3 slot 73 +60
    g.perform_dest_set(1, 0, 0, 1, 300)
    check('a depth is clamped to -128..127', g.dests[1][0].depth, 127)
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
    g.low[0][57], g.high[0][57] = 0, 0x700         # a small range: 0..7
    g.perform_dest_set(2, 1, 1, 57, 127)
    g.perform_compile()
    run(g, b9)
    check("clamped to the parameter's own range", b9.word(4, 57), 0x700)
    g.perform_dest_set(2, 0, 0, -1, 0)
    g.perform_dest_set(2, 1, 0, -1, 0)
    g.perform_compile()
    run(g, b9)
    check('an emptied destination: nothing', b9.word(4, 56), 0x7000)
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
    g.perform_dest_set(0, 0, FX, 32, 40)           # macro 1: the reverb's pre-delay +40
    g.perform_dest_set(0, 1, FX, 25, 127)          # and ping-pong, past its range
    g.perform_compile()
    g.knob[0] = 127
    b2 = Block(0x80)                               # no voice playing: the FX still move
    run(g, b2)
    check('a macro on the FX record, clamped to the FX range, voices or none',
          (b2.fx(32), b2.fx(25), b2.word(0, 32)), (0x80 + 40 * 256, 0x100, 0x80))


def silent(g):
    """the glue's sounding mask: a silent voice keeps the firmware's words, the glides and the
    FX go on, a voice that sounds again gets the plan from its first block"""
    g.perform_init()
    g.perform_dest_set(0, 0, 0, 55, -40)           # macro 1: track 1 slot 55
    g.perform_dest_set(0, 1, FX, 32, 40)           # and the reverb's pre-delay
    g.perform_scene_value(3, 0, 127)
    g.perform_assign(-1, 3); g.perform_compile()
    check('a compiled list: records with ops', g.perform_plan(), 1 << 0 | 1 << FX)
    b = Block(); b.vt[0], b.vt[1] = 0, 0
    b.sounding = 1 << 0                            # voice 1 silent
    run(g, b, FULL)
    check('a silent voice keeps its words; the sounding one and the FX move',
          (b.word(0, 55), b.word(1, 55), b.fx(32)), (0x4000 - 40 * 256, 0x4000, 0x4000 + 40 * 256))
    b.sounding = 0                                 # every voice silent: the glides go on
    g.fader.value = 0
    run(g, b, None, 1)
    moving = g.glide.value
    run(g, b, None, 300)
    check('all silent: the fader still glides, the FX follow the knob', (0 < moving < FULL, g.glide.value, b.fx(32)),
          (True, 0, 0x4000))
    g.fader.value = FULL
    run(g, b, None, 300)
    b.sounding = 1 << 1                            # voice 1 starts: its first block is the plan's
    b.refill(); g.perform_apply(b.w, b.vt, b.sounding)
    check('a voice that sounds again: the plan from its first block', (b.word(1, 55), b.word(0, 55)),
          (0x4000 - 40 * 256, 0x4000))
    g.perform_init(); g.perform_scene_value(0, 0, 127); g.perform_assign(-1, 0); g.perform_compile()
    check('a scene but nothing routed: no record to write', g.perform_plan(), 0)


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
    scenes(g)
    plans(g)
    fader_glide(g)
    macros(g)
    fx(g)
    silent(g)
    print(cross_size())
    print('%d failure(s)' % len(fails))
    sys.exit(1 if fails else 0)


if __name__ == '__main__':
    main()
