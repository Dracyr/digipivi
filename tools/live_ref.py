#!/usr/bin/env python3
"""Reference for src/live.c: what each step of each loop should do.

A track of `track_len` steps plays loop after loop. Loop L's pattern is the
part model (tools/parts_ref.py) over n steps, n = LEN (if set and shorter)
else the track length, repeated over the track; parts whose source is the
shift register read the register as of loop L's start, which advances n ticks
per loop. A parameter change takes effect from the next step on, with the
register as of the current loop's start.
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import gen_ref as G  # noqa: E402
import parts_ref as P  # noqa: E402

ON, LEN, MODE, LISTEN, DENS, CLU, ROT, SR_LEN, SR_PROB, SR_SEED = range(10)
EN, PDENS, PLEN, PCLU, PROT, LOGIC, INV, SRC = range(8)


class Track:
    def __init__(self, t):
        self.p = [0] * 10
        self.p[MODE] = P.BOOLEAN
        self.p[DENS] = 64
        self.p[CLU] = 128
        self.p[SR_LEN] = 16
        self.p[SR_PROB] = G.ONE
        self.p[SR_SEED] = 1 + t
        self.parts = [P.Part() for _ in range(4)]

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
