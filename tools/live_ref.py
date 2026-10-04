#!/usr/bin/env python3
"""Reference for src/live.c: what each step of each loop should do.

A track of `track_len` steps plays loop after loop. Loop L's pattern is the
part model (tools/parts_ref.py) over n steps, n = LEN (if set and shorter)
else the track length, repeated over the track; parts whose source is the
shift register read the register as of loop L's start. The register ticks
once per track step (as pv.wtf's), so a loop advances it track_len ticks, and
with pitch on each step's note comes from it (tools/pitch_ref.py: anchor at
the loop start, tick, contour, note). A parameter change takes effect from
the next step on, with the register and contour as of the current loop's start.

TRIG (LP_TRIG, docs/findings/trig-combine.md): the gate's last stage. Step s
fires iff combine(TRIG, generated bit, stored note trig bit), REPL = generated
only (0.6), OR, AND, XOR; the stored bit is read at the gate, so trigs
recorded while playing count at once. The register and the notes do not
depend on it.

0.8 defaults (docs/findings/seqpage08.md): MODE LOCKED (four equal parts),
no seed until the first ON (the register runs on 1 + t until then; the glue
takes one from a free-running counter), root and base from the track's
NOTE (note % 12, note - root; 60 by default), FIFT on top. Track(t,
v07=True) gives 0.7's defaults (BOOLEAN, seed 1 + t), as a 0.7 save loads.

Offsets (docs/findings/plocks.md): KN offsets per track, each moving one
target field (DENS, CLU, LISTEN by default; any part-model field) by whole
steps of its unit; LISTEN is an override instead (v > 0: hear part v). The kit's offset moves the whole track; a lock on step s
replaces that offset for step s only: step s fires iff the pattern built with
step s's values has a hit at s.
"""
import copy
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import gen_ref as G  # noqa: E402
import parts_ref as P  # noqa: E402
import pitch_ref as Q  # noqa: E402

(ON, LEN, MODE, LISTEN, DENS, CLU, ROT, SR_LEN, SR_PROB, SR_SEED, PITCH, P_MODE, P_SCALE, P_ROOT, P_BASE,
 P_MODAL, P_FIFTHS, P_RANGE, P_IBITS, P_DELTA, P_RHO, P_WINDOW, P_ANCHOR, TRIG) = range(24)
REPL, OR, AND, XOR = range(4)          # TRIG's values (enum live_trig)
TRIG_NAMES = ('REPL', 'OR', 'AND', 'XOR')
EN, PDENS, PLEN, PCLU, PROT, LOGIC, INV, SRC = range(8)
KN = 3
NOLOCK = -128


def part_field(part, param):
    return 23 + part * 8 + param


TRIG_FIELD = part_field(4, 0)          # 55: LP_TRIG in the save/target numbering


def combine(mode, gen, stored):
    """The gate's last stage: does a step fire, given the generated and stored bits (0/1)."""
    return {REPL: gen, OR: gen | stored, AND: gen & stored, XOR: gen ^ stored}[mode]


def target_unit(field):
    if field in (DENS, CLU):
        return 2
    if field in (ROT, LISTEN):
        return 1
    if 23 <= field < part_field(4, 0):
        return {PDENS: 2, PCLU: 2, PLEN: 10, PROT: 1}.get((field - 23) % 8, 0)
    return 0


def clamp(v, lo, hi):
    return max(lo, min(hi, v))


DEFAULT_NOTE = 60
# the Digitone's keyboard scales (track_t + 0x3ce: -1 chromatic, 0..34), as masks (src/live.c)
KBD_MASKS = [0xab5, 0x6ad, 0x5ab, 0xad5, 0x6b5, 0x5ad, 0x56b, 0x4a9, 0x295, 0xaad, 0x9ad, 0x555,
             0x4e9, 0xdad, 0x973, 0x463, 0x4a3, 0x18d, 0x18b, 0x5b3, 0xb6d, 0x6db, 0x57b, 0x575,
             0x55b, 0x6ab, 0xb55, 0x6d5, 0x9b3, 0xcd9, 0x39b, 0x9cd, 0x673, 0xb39, 0x367]
KBD_NAMES = ['CHRO', 'ION', 'DOR', 'PHRY', 'LYD', 'MIXO', 'AEOL', 'LOCR', 'PNMI', 'PNMA', 'MLMI', 'HRMI', 'WHTN',
             'BLUE', 'COMB', 'PERS', 'IWAT', 'INSN', 'HIRJ', 'PELG', 'PHYD', 'WHDI', 'HWDI', 'SPAN', 'MAJL', 'SPRL',
             'DOR2', 'LYAU', 'LYDO', 'DBLH', 'LY26', 'ULTR', 'HUNG', 'ORIE', 'IO25', 'LO37']   # [scale + 1]


class Track:
    def __init__(self, t, v07=False):
        self.t = t
        self.p = [0] * 24
        self.p[MODE] = P.BOOLEAN if v07 else P.LOCKED
        self.p[DENS] = 64
        self.p[CLU] = 128
        self.p[SR_LEN] = 16
        self.p[SR_PROB] = G.ONE
        self.p[SR_SEED] = 1 + t if v07 else 0
        self.p[P_MODE] = Q.INTERVALS
        self.p[P_SCALE] = 4 if v07 else Q.MASK   # 0.7 pentatonic; 0.8 KBD
        self.note, self.kscale, self.kroot = DEFAULT_NOTE, -1, DEFAULT_NOTE
        self.set_note(DEFAULT_NOTE)
        self.p[P_RANGE] = 24
        self.p[P_IBITS] = 6
        self.p[P_DELTA] = self.p[P_RHO] = 8
        self.parts = [P.Part() for _ in range(4)]
        self.koff = [0] * KN
        self.locks = [[NOLOCK] * 64 for _ in range(KN)]
        self.target = [DENS, CLU, LISTEN]

    def set_note(self, note):
        """The track's NOTE: base = its octave, root = its pitch class (or the keyboard's)."""
        self.note = clamp(note, 0, 127)
        self.apply_key()

    def set_kbd(self, scale, root):
        """The track's keyboard SCALE (-1 chromatic, 0..34) and ROOT (a MIDI note)."""
        self.kscale, self.kroot = clamp(scale, -1, 34), clamp(root, 0, 127)
        self.apply_key()

    def apply_key(self):
        root = self.note % 12
        if self.p[P_SCALE] == Q.MASK and self.kscale >= 0:
            root = self.kroot % 12
        self.p[P_ROOT], self.p[P_BASE] = root, self.note - self.note % 12

    def kmask(self):
        return KBD_MASKS[self.kscale] if self.p[P_SCALE] == Q.MASK and self.kscale >= 0 else 0

    def qcfg(self):
        p = self.p
        return Q.Cfg(scale=p[P_SCALE], root=p[P_ROOT], base=p[P_BASE], modal=p[P_MODAL], fifths=p[P_FIFTHS],
                     range=p[P_RANGE], mode=p[P_MODE], ibits=p[P_IBITS], delta=p[P_DELTA], rho=p[P_RHO],
                     window=p[P_WINDOW], anchor=p[P_ANCHOR], kmask=self.kmask())

    def loop_notes(self, sr, contour, track_len):
        """-> notes for the loop's steps, the register and contour (pitch, cycle) at the next loop."""
        q = self.qcfg()
        s = copy_sr(sr)
        pitch, cycle = contour
        if q.anchor and cycle % q.anchor == 0:
            pitch = 0
        notes = []
        for _ in range(track_len):
            s.tick()
            b = sum(x << i for i, x in enumerate(s.bits))
            if q.mode == Q.INTERVALS:
                pitch = Q.contour_tick(q, pitch, b)
            notes.append(max(0, min(127, Q.note(q, b, s.length, pitch))))
        return notes, s, (pitch, cycle + 1)

    def loop_len(self, track_len):
        return self.p[LEN] if self.p[LEN] and self.p[LEN] < track_len else track_len

    def moved(self, offs):
        """-> (dens, clu, rot, parts) with each target moved by its offset."""
        d, c, r, lst = self.p[DENS], self.p[CLU], self.p[ROT], self.p[LISTEN]
        parts = copy.deepcopy(self.parts)
        for f, o in zip(self.target, offs):
            x = o * target_unit(f)
            if f == DENS:
                d = clamp(d + x, 0, G.ONE)
            elif f == CLU:
                c = clamp(c + x, 0, G.ONE)
            elif f == ROT:
                r = clamp(r + x, -127, 127)
            elif f == LISTEN:
                if o > 0:
                    lst = clamp(o - 1, 0, 3)
            else:
                pt, prm = parts[(f - 23) // 8], (f - 23) % 8
                if prm == PDENS:
                    pt.density = clamp(pt.density + x, -G.ONE, G.ONE)
                elif prm == PCLU:
                    pt.clustering = clamp(pt.clustering + x, -G.ONE, G.ONE)
                elif prm == PLEN:
                    pt.length = clamp(pt.length + x, -1280, 1280)
                elif prm == PROT:
                    pt.rotation = clamp(pt.rotation + x, -127, 127)
        return d, c, r, lst, parts

    def plain_pattern(self, sr, track_len, offs):
        n = self.loop_len(track_len)
        sr_pat = sr.pattern(n)
        d, c, r, lst, parts = self.moved(offs)
        lens, outs = P.compute(self.p[MODE], n, d, c, r, parts, sr_pat)
        g = P.gates(self.p[MODE], n, lens, outs, lst)[:n]
        return [g[i % n] for i in range(track_len)]

    def loop_pattern(self, sr, track_len):
        out = self.plain_pattern(sr, track_len, self.koff)
        for s in range(track_len):
            offs = [self.koff[k] if self.locks[k][s] == NOLOCK else self.locks[k][s] for k in range(KN)]
            if offs != self.koff:
                out[s] = self.plain_pattern(sr, track_len, offs)[s]
        return out


def seed_of(p, t=0):
    """The register's seed: SR_SEED, or 1 + t while none was taken."""
    return p[SR_SEED] or 1 + t


def entropy_seed(v):
    """The seed the first ON takes from the free-running value v."""
    return v % 32767 + 1


def new_sr(p, t=0):
    sr = G.SR(p[SR_LEN], seed_of(p, t) & 0xffffffff)
    sr.prob = p[SR_PROB]
    return sr


def copy_sr(sr):
    c = G.SR.__new__(G.SR)
    c.__dict__.update(sr.__dict__)
    c.bits = list(sr.bits)
    return c


def advanced(sr, n):
    c = copy_sr(sr)
    for _ in range(n):
        c.tick()
    return c
