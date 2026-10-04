#!/usr/bin/env python3
"""Reference for src/live.c: what each step of each loop should do.

A track of `track_len` steps plays loop after loop. Loop L's pattern is
live_pattern(p, register after L loops, n), with n = LEN (if set and shorter)
else the track length, repeated over the track. The shift register advances n
ticks per loop. A parameter change takes effect from the next step on, with
the register as of the current loop's start.
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import gen_ref as G  # noqa: E402
from euclid_ref import rot, clamp_rot  # noqa: E402

ON, K1, R1, K2, R2, OP, TRO, LEN, CLU1, CLU2, SRC2, SR_LEN, SR_PROB, SR_SEED = range(14)
OPS = ['or', 'xor', 'and', 'mask', 'nand', 'nor']


def defaults(t):
    p = [0] * 14
    p[K1] = 4
    p[CLU1] = p[CLU2] = 128
    p[SR_LEN] = 16
    p[SR_PROB] = G.ONE
    p[SR_SEED] = 1 + t
    return p


def pattern(p, sr, n):
    clamp = lambda v, lo, hi: max(lo, min(hi, v))
    a = rot(G.morph(clamp(p[K1], 0, n), n, p[CLU1]), clamp_rot(p[R1], n))
    if p[SRC2]:
        b = rot(sr.pattern(n), clamp_rot(p[R2], n))
    else:
        b = rot(G.morph(clamp(p[K2], 0, n), n, p[CLU2]), clamp_rot(p[R2], n))
    return rot(G.logic(a, b, OPS[clamp(p[OP], 0, 5)]), clamp_rot(p[TRO], n))


def loop_len(p, track_len):
    return p[LEN] if p[LEN] and p[LEN] < track_len else track_len


def loop_pattern(p, sr, track_len):
    n = loop_len(p, track_len)
    m = pattern(p, sr, n)
    return [m[i % n] for i in range(track_len)]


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
