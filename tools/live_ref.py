#!/usr/bin/env python3
"""Reference for src/live.c: what each step of each loop should do.

A track of `track_len` steps plays loop after loop. Loop L's pattern is the
part model (tools/parts_ref.py) over n steps, n = LEN (if set and shorter)
else the track length, repeated over the track. The register is live (0.9,
the mod's own rule, not pv.wtf's loop snapshot): it ticks once per track
step as the step plays (Track.run_step), a part whose source is the register
plays its bit at a tap (the part's rotation) at that step, and with pitch on
the step's note comes from the same tick (tools/pitch_ref.py: the anchor at
the loop's start, tick, contour, note). A parameter change takes effect from
the next step on: the steps played keep what they played, and the rest is
run on from the register and contour as of the last step played.

0.8 defaults (docs/findings/seqpage08.md): MODE LOCKED (four equal parts),
no seed until the first ON (the register runs on 1 + t until then; the glue
takes one from a free-running counter), root and base from the track's
NOTE (note % 12, note - root; 60 by default), FIFT on top. 0.9: with SCAL
KBD the root is the keyboard's ROOT, chromatic too. Step s fires iff the
loop's generated pattern has a hit at s (a stored trig does not count; a
part with source TRK plays the stored trigs).
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import gen_ref as G  # noqa: E402
import parts_ref as P  # noqa: E402
import pitch_ref as Q  # noqa: E402

(ON, LEN, MODE, LISTEN, DENS, CLU, ROT, SR_LEN, SR_PROB, SR_SEED, PITCH, P_MODE, P_SCALE, P_ROOT, P_BASE,
 P_MODAL, P_FIFTHS, P_RANGE, P_IBITS, P_DELTA, P_RHO, P_WINDOW, P_ANCHOR) = range(23)
NP = 23                                 # LP_COUNT
PITCH_OFF, PITCH_TRIG, PITCH_REPL = range(3)   # PITCH's (enum live_pitch): the same notes for TRIG and REPL
EN, PDENS, PLEN, PCLU, PROT, LOGIC, INV, SRC = range(8)


def part_field(part, param):
    return NP + part * 8 + param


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
    def __init__(self, t):
        self.t = t
        self.p = [0] * NP
        self.p[MODE] = P.LOCKED
        self.p[DENS] = 64
        self.p[CLU] = 128
        self.p[SR_LEN] = 16
        self.p[SR_PROB] = G.ONE
        self.p[SR_SEED] = 0
        self.p[P_MODE] = Q.INTERVALS
        self.p[P_SCALE] = Q.MASK        # KBD
        self.note, self.kscale, self.kroot = DEFAULT_NOTE, -1, DEFAULT_NOTE
        self.set_note(DEFAULT_NOTE)
        self.p[P_RANGE] = 24
        self.p[P_IBITS] = 6
        self.p[P_DELTA] = self.p[P_RHO] = 8
        self.parts = [P.Part() for _ in range(4)]
        self.stored = [0] * 64          # the track's stored note trigs: parts with source TRK
        self.write0 = False             # live_set_write: each tick writes 0 at the head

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
        if self.p[P_SCALE] == Q.MASK:   # 0.9: the keyboard's ROOT, also when chromatic
            root = self.kroot % 12
        self.p[P_ROOT], self.p[P_BASE] = root, self.note - self.note % 12

    def kmask(self):
        return KBD_MASKS[self.kscale] if self.p[P_SCALE] == Q.MASK and self.kscale >= 0 else 0

    def qcfg(self):
        p = self.p
        return Q.Cfg(scale=p[P_SCALE], root=p[P_ROOT], base=p[P_BASE], modal=p[P_MODAL], fifths=p[P_FIFTHS],
                     range=p[P_RANGE], mode=p[P_MODE], ibits=p[P_IBITS], delta=p[P_DELTA], rho=p[P_RHO],
                     window=p[P_WINDOW], anchor=p[P_ANCHOR], kmask=self.kmask())

    def run_step(self, s, contour, i):
        """One step of the live register (0.9): the loop's anchor at step 0, a tick at SR_PROB,
        the contour (pitch on). Mutates s. -> (note or None, contour)."""
        s.prob = self.p[SR_PROB]
        if not self.p[PITCH]:
            s.tick()
            if self.write0:
                s.bits[0] = 0
            return None, contour
        q = self.qcfg()
        pitch, cycle = contour
        if i == 0:
            if q.anchor and cycle % q.anchor == 0:
                pitch = 0
            cycle = 0 if cycle + 1 >= 27720 else cycle + 1
        s.tick()
        if self.write0:                 # the write switch (PROB's encoder held): the new bit is 0
            s.bits[0] = 0
        b = bits_of(s)
        if q.mode == Q.INTERVALS:
            pitch = Q.contour_tick(q, pitch, b)
        return max(0, min(127, Q.note(q, b, s.length, pitch))), (pitch, cycle)

    def run(self, sr, contour, start, track_len):
        """Steps start..track_len-1 from the register and contour as of step start - 1 (start 0:
        the loop's start). -> (bits per step: the register as the step plays, 0 before start;
        notes per step, None before start or pitch off; states: (register, contour) after
        each step, None before start; the register and contour at the loop's end)."""
        s, c = copy_sr(sr), contour
        bits, notes, states = [0] * track_len, [None] * track_len, [None] * track_len
        for i in range(start, track_len):
            notes[i], c = self.run_step(s, c, i)
            bits[i] = bits_of(s)
            states[i] = (copy_sr(s), c)
        return bits, notes, states, s, c

    def loop_len(self, track_len):
        return self.p[LEN] if self.p[LEN] and self.p[LEN] < track_len else track_len

    def cfg(self):
        p = self.p
        return p[DENS], p[CLU], p[ROT], p[LISTEN], self.parts

    def loop_pattern(self, bits, track_len):
        """The loop's gates: a pattern of n steps (LEN or the track's) repeated, each repeat
        reading the register bits and stored trigs of its own steps (bits: the register as
        each step plays, an int per step; Track.run's)."""
        n = self.loop_len(track_len)
        d, c, r, lst, parts = self.cfg()
        b2, st = list(bits) + [0] * 128, list(self.stored) + [0] * 64
        out = []
        for i in range(0, track_len, n):
            lens, outs = P.compute(self.p[MODE], n, d, c, r, parts, None, st[i:i + n], b2[i:i + n],
                                   self.p[SR_LEN])
            out += P.gates(self.p[MODE], n, lens, outs, lst)[:n][:track_len - i]
        return out

    def plain_rows(self, bits, track_len):
        """Boolean mode: each part's own pattern over the loop (the page's rows), parts
        1..LISTEN+1."""
        n = self.loop_len(track_len)
        d, c, r, lst, parts = self.cfg()
        b2, st = list(bits) + [0] * 128, list(self.stored) + [0] * 64
        rows = [[] for _ in range(4)]
        for i in range(0, track_len, n):
            lens, outs = P.compute(self.p[MODE], n, d, c, r, parts, None, st[i:i + n], b2[i:i + n],
                                   self.p[SR_LEN])
            for k in range(4):
                rows[k] += (list(outs[k]) + [0] * n)[:n][:track_len - i]
        return rows[:lst + 1]

    def counts(self, track_len):
        """-> (part lengths, part pulses) (the page's part DENS)."""
        n = self.loop_len(track_len)
        d, c, r, _, parts = self.cfg()
        lens = P.part_lengths(self.p[MODE], n, parts)
        return lens, [P.part_values(d, c, r, parts[i], lens[i])[0] if lens[i] else 0 for i in range(4)]

    def loop(self, sr, contour, track_len):
        """A whole loop from its start. -> (gates, notes, register and contour at its end)."""
        bits, notes, _, s, c = self.run(sr, contour, 0, track_len)
        return self.loop_pattern(bits, track_len), notes, s, c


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


def bits_of(sr):
    return sum(x << i for i, x in enumerate(sr.bits))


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
