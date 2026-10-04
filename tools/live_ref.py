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
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import gen_ref as G  # noqa: E402
import parts_ref as P  # noqa: E402
import pitch_ref as Q  # noqa: E402

(ON, LEN, MODE, LISTEN, DENS, CLU, ROT, SR_LEN, SR_PROB, SR_SEED, PITCH, P_MODE, P_SCALE, P_ROOT, P_BASE,
 P_MODAL, P_FIFTHS, P_RANGE, P_IBITS, P_DELTA, P_RHO, P_WINDOW, P_ANCHOR) = range(23)
EN, PDENS, PLEN, PCLU, PROT, LOGIC, INV, SRC = range(8)


class Track:
    def __init__(self, t):
        self.p = [0] * 23
        self.p[MODE] = P.BOOLEAN
        self.p[DENS] = 64
        self.p[CLU] = 128
        self.p[SR_LEN] = 16
        self.p[SR_PROB] = G.ONE
        self.p[SR_SEED] = 1 + t
        self.p[P_MODE] = Q.INTERVALS
        self.p[P_SCALE] = 4                 # pentatonic
        self.p[P_BASE] = 48
        self.p[P_RANGE] = 24
        self.p[P_IBITS] = 6
        self.p[P_DELTA] = self.p[P_RHO] = 8
        self.parts = [P.Part() for _ in range(4)]

    def qcfg(self):
        p = self.p
        return Q.Cfg(scale=p[P_SCALE], root=p[P_ROOT], base=p[P_BASE], modal=p[P_MODAL], fifths=p[P_FIFTHS],
                     range=p[P_RANGE], mode=p[P_MODE], ibits=p[P_IBITS], delta=p[P_DELTA], rho=p[P_RHO],
                     window=p[P_WINDOW], anchor=p[P_ANCHOR])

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

    def loop_pattern(self, sr, track_len):
        n = self.loop_len(track_len)
        sr_pat = sr.pattern(n)
        lens, outs = P.compute(self.p[MODE], n, self.p[DENS], self.p[CLU], self.p[ROT], self.parts, sr_pat)
        g = P.gates(self.p[MODE], n, lens, outs, self.p[LISTEN])[:n]
        return [g[i % n] for i in range(track_len)]


def new_sr(p):
    sr = G.SR(p[SR_LEN], p[SR_SEED])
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
