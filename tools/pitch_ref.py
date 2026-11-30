#!/usr/bin/env python3
"""Reference for the pitch generator: PV's pv.wtf shift-register pitch, in integers.

Ported from the pv.wtf euclidean-sequencer playground (docs/findings/pitch.md):
SCALES + getRotatedScale (modal shift), the Quantizer (root, base note, circle of fifths,
range), SR.getPitch in both modes (absolute: _getStandardPitch; intervals: _updateContourPitch
+ _getContourPitch, with the invert and stretch deltas), mapNumberToInterval, the
wrap/fold/clamp windows and the anchor; the interval shares are our own (interval_probs:
pv.wtf's generateIntervalProbs is uneven along delta and jumps at its centre).

Registers are ints, bit i = bits[i] (bit 0 newest), as in src/gen.c.

Integer units (where pv.wtf uses floats):
  - absolute: normalized = value / (2^length - 1), degree = floor(normalized * degrees)
    -> floor(value * degrees / (2^length - 1)), exact rational arithmetic; invert uses
    (2^length - 1 - value). Float rounding in pv.wtf can land one degree lower when the
    product is (or is within an ulp of) an integer: counted by run_tests.
  - degrees in range: floor((range / 12) * notes) -> range * notes // 12 (identical for
    every range 1..120 and scale size, checked below).
  - intervals: delta and rho on a 17-step grid. delta's is a size spaced evenly in the mean
    step size (grid_delta, interval_probs: pv.wtf's curve on (k - 8) / 8 puts most of the
    change between 7 and 9, and jumps at 8); rho's the share of moves going up, 2.5% to 97.5%
    evenly, the sizes' shares kept (grid_up: pv.wtf's pulled harder the bigger the steps and
    changed how far the walk went). The register's low 6 bits (pv.wtf's sequencer's
    intervalBits) pick one of 64 rungs, rung k at its middle, (k + 1/2) / 64 (pv.wtf:
    k / 63, which gives rungs 0 and 63 the -4 and +4 at any delta); generateIntervalProbs
    gives the 9 intervals -4..+4 their shares of 0..1, and a rung takes the interval whose
    share holds it (mapNumberToInterval). Defined symmetric, as the formula is (pv.wtf's
    floats and its tie rule are not quite): a rung on a boundary goes to the interval nearer
    0, so rho and -rho mirror rung for rung, and only rho >= 0 is stored: per row, the rungs
    below each of the 8 upper boundaries (u8, src/pitch_table.h, written by --write-table).
    docs/findings/pitch.md.

    python3 tools/pitch_ref.py                 # check (absolute mode against tests/pvwtf_pitch_vectors.json)
    python3 tools/pitch_ref.py --write-table   # regenerate src/pitch_table.h
"""
import json
import math
import os
import random
import sys

here = os.path.dirname(os.path.abspath(__file__))
VPATH = os.path.join(here, '..', 'tests', 'pvwtf_pitch_vectors.json')
TPATH = os.path.join(here, '..', 'src', 'turing', 'pitch_table.h')

# pv.wtf SCALE_KEYS (the prime forms its UI offers), in that order
SCALES = [
    [0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11],  # chromatic
    [0, 2, 4, 5, 7, 9, 11],                  # major
    [0, 2, 3, 5, 7, 8, 11],                  # harmonic-min
    [0, 2, 3, 5, 7, 9, 11],                  # melodic-min
    [0, 2, 4, 7, 9],                         # pentatonic
    [0, 3, 5, 6, 7, 10],                     # blues
    [0, 2, 4, 6, 8, 10],                     # whole-tone
    [0, 2, 3, 5, 6, 8, 9, 11],               # diminished
]
MASK = 8            # PITCH_MASK: the scale in kmask (bit i = semitone i; bit 0 implied, 0 = chromatic)
ABSOLUTE, INTERVALS = 0, 1
WRAP, FOLD, CLAMP = 0, 1, 2
GRID = 17           # delta / rho steps over -1..1
CENTRE = 8          # delta / rho 0
IBITS = 6           # the register bits that pick an interval
RUNGS = 1 << IBITS


class Cfg:
    """A track's quantizer; field names as struct pitch_cfg in src/pitch.h."""

    def __init__(self, scale=4, root=0, base=48, modal=0, fifths=0, range=24, mode=INTERVALS,
                 delta=8, rho=8, window=WRAP, anchor=0, invert=0, stretch=0, kmask=0):
        self.scale, self.root, self.base, self.modal, self.fifths, self.range = scale, root, base, modal, fifths, range
        self.mode, self.delta, self.rho, self.window, self.anchor = mode, delta, rho, window, anchor
        self.invert, self.stretch, self.kmask = invert, stretch, kmask

    def fields(self):
        return [self.scale, self.root, self.base, self.modal, self.fifths, self.range, self.mode,
                self.delta, self.rho, self.window, self.anchor, self.invert, self.stretch, self.kmask]


def scale_notes(q):
    if q.scale == MASK:
        m = (q.kmask & 0xfff) | 1
        m = 0xfff if m == 1 else m
        return [i for i in range(12) if m >> i & 1]
    return SCALES[q.scale if 0 <= q.scale < len(SCALES) else 0]


def scale_len(q):
    return len(scale_notes(q))


def semis(q, deg):
    """getRotatedScale(SCALES[scale], modal)[deg], deg in 0..len-1 (the rotation is already sorted)."""
    s = scale_notes(q)
    n = len(s)
    sh = q.modal % n
    return (s[(deg + sh) % n] - s[sh]) % 12


def degrees(q):
    """floor((range / 12) * notes), at least 1 (pv.wtf's absolute mode clamps; its contour loops on 0)."""
    return max(1, abs(q.range) * scale_len(q) // 12)


def home(q):
    """The degree that plays the root, where WALK starts: the top of a range below it."""
    return degrees(q) - 1 if q.range < 0 else 0


def to_note(q, deg):
    n = scale_len(q)
    deg -= home(q)
    return q.base + q.root + 12 * (deg // n) + semis(q, deg % n) + (q.fifths * 7) % 12


def stretch(deg, top, s):
    """pv.wtf stretchDegrees: away from (s > 0) or toward the centre top/2, clamped to 0..top-1."""
    dev = 2 * deg - top
    if s and dev:
        deg += s if dev > 0 else -s
        deg = max(0, min(top - 1, deg))
    return deg


def absolute_degree(q, bits, length):
    m = (1 << length) - 1
    v = bits & m
    if q.invert:
        v = m - v
    t = degrees(q)
    d = v * t // m
    if q.stretch:
        d = stretch(d, t, q.stretch)
    return d


def contour_degree(q, pitch):
    r = degrees(q)
    p = pitch
    if q.invert:
        p = max(0, r - 1 - p)
    if q.stretch and p != 0:
        p = stretch(p, r, q.stretch)
    return p


def note(q, bits, length, pitch=0):
    """SR.getPitch: the MIDI note for the register as it stands (after this step's tick)."""
    if q.mode == INTERVALS:
        return to_note(q, contour_degree(q, pitch))
    return to_note(q, absolute_degree(q, bits, length))


# ---- intervals ----

SIZE_MAX = 2.2      # interval_probs' size at the grid's ends: about pv.wtf's shares at delta -1 and 1


def interval_probs(size, up):
    """The 9 shares of -4..+4. size in -SIZE_MAX..SIZE_MAX: each step size m = |s| weighs
    exp(size * m), so below 0 small steps win, at 0 all weigh the same, above 0 leaps win;
    continuous through 0 (pv.wtf's generateIntervalProbs, a power law on |s| / 4 with
    exponent |delta|^0.7 * 8, drops the hold to 0 at any delta above 0). up: the share of
    each move that goes up, 0..1; the hold and the sizes keep their shares (pv.wtf's rho
    weighs s by exp(bias * s / 4), so it also changed how far the walk goes)."""
    w = [math.exp(size * abs(s)) * (1 if s == 0 else 2 * (up if s > 0 else 1 - up)) for s in range(-4, 5)]
    t = sum(w)
    return [x / t for x in w]


TIE = 1e-9          # a rung this close to a boundary is on it (only rational shares get there)
BISECT = 60         # grid_delta's halvings: far below a rung's width
LEAN_MAX = 0.95     # RHO's ends: 97.5% of the moves one way


def step_size(size):
    """The mean |interval| at size (rho 0)."""
    return sum(abs(i - 4) * x for i, x in enumerate(interval_probs(size, 0.5)))


def grid_up(r):
    """Grid index r (0..16) -> the share of moves going up: 1/2 at 8, LEAN_MAX's ends at 0
    and 16, evenly spaced (pv.wtf's rho pulled harder the bigger the steps)."""
    return (1 + LEAN_MAX * (r - CENTRE) / CENTRE) / 2


def grid_delta(d):
    """Grid index d (0..16) -> interval_probs' size, with the mean step size evenly spaced
    from -SIZE_MAX's to SIZE_MAX's (it rises with size: bisection)."""
    lo_s, hi_s = step_size(-SIZE_MAX), step_size(SIZE_MAX)
    want, lo, hi = lo_s + (hi_s - lo_s) * d / (GRID - 1), -SIZE_MAX, SIZE_MAX
    for _ in range(BISECT):
        mid = (lo + hi) / 2
        if step_size(mid) < want:
            lo = mid
        else:
            hi = mid
    return (lo + hi) / 2


def rung_intervals(d, r):
    """Grid point (d, r) -> the interval index (0..8 = -4..+4) of each rung. The boundaries
    below 0 summed from the bottom, those above from the top, so a symmetric row stays exactly
    symmetric; a rung on a boundary goes to the side nearer 0."""
    p = interval_probs(grid_delta(d), grid_up(r))
    low = [sum(p[:i + 1]) for i in range(4)]            # the tops of -4..-1
    high = [1 - sum(p[i + 1:]) for i in range(4, 8)]    # the tops of 0..+3
    out = []
    for k in range(RUNGS):
        x, i = (k + 0.5) / RUNGS, 0
        for i, c in enumerate(low + high):
            if abs(x - c) < TIE:
                if i >= 4:          # a boundary above 0: the lower side is nearer 0
                    break
                continue            # below 0: the upper side is nearer 0
            if x < c:
                break
        else:
            i = 8
        out.append(i)
    return out


_TABLE = None


def table():
    """[delta][rho - CENTRE][i]: for rho >= 0, the rungs below interval i + 1's (i = 0..7)."""
    global _TABLE
    if _TABLE is None:
        _TABLE = [[[sum(1 for x in rung_intervals(d, r) if x <= i) for i in range(8)]
                   for r in range(CENTRE, GRID)] for d in range(GRID)]
    return _TABLE


def interval(delta, rho, bits):
    """The interval (-4..+4) the register's low 6 bits pick at grid point (delta, rho)."""
    k, sign = bits & (RUNGS - 1), 1
    if rho < CENTRE:                    # the mirror of -rho
        rho, k, sign = 2 * CENTRE - rho, RUNGS - 1 - k, -1
    th = table()[delta][rho - CENTRE]
    i = 0
    while i < 8 and k >= th[i]:
        i += 1
    return sign * (i - 4)


def window(q, p):
    r = degrees(q)
    if q.window == FOLD:
        while p < 0 or p >= r:  # as pv.wtf: mirror about 0 and about r - 1/2
            if p < 0:
                p = -p
            if p >= r:
                p = 2 * r - p - 1
        return p
    if q.window == CLAMP:
        return max(0, min(r - 1, p))
    return p % r


def contour_tick(q, pitch, bits):
    """_updateContourPitch, after the register's tick."""
    return window(q, pitch + interval(q.delta, q.rho, bits))


def shift(bits, length, new):
    """The register after a tick that shifted in `new` (bits at and above length keep)."""
    m = (1 << length) - 1
    return (bits & ~m & 0xffffffff) | (((bits << 1) | new) & m)


def run(q, length, bits, newbits, cycle):
    """scheduleNote's pitch steps: anchor at a cycle start every `anchor` cycles, tick, note."""
    pitch, notes = 0, []
    for beat, nb in enumerate(newbits):
        if q.anchor and beat % cycle == 0 and (beat // cycle) % q.anchor == 0:
            pitch = 0
        bits = shift(bits, length, nb)
        if q.mode == INTERVALS:
            pitch = contour_tick(q, pitch, bits)
        notes.append(note(q, bits, length, pitch))
    return notes


# ---- pv.wtf's float arithmetic, for counting where exact integers differ ----

def js_absolute_degree(q, bits, length):
    v = bits & ((1 << length) - 1)
    norm = v / ((1 << length) - 1)
    if q.invert:
        norm = 1 - norm
    t = max(1, math.floor(scale_len(q) * (q.range / 12)))
    d = math.floor(norm * t)
    if q.stretch:
        d = stretch(d, t, q.stretch)
    return d


def cfg_from(qv, dv=(0, 0), **kw):
    scale, root, base, modal, fifths, rng = qv
    return Cfg(scale, root, base, modal, fifths, rng, invert=dv[0], stretch=dv[1], **kw)


def table_source():
    """src/pitch_table.h as --write-table writes it."""
    t = table()
    lines = ['/* SPDX-License-Identifier: GPL-2.0-or-later */',
             '/* Generated by tools/pitch_ref.py --write-table: interval_probs(size, up), the size spaced',
             ' * evenly in the mean step size (grid_delta), up evenly (grid_up), for rho >= 0 (rho < 0 is',
             ' * its mirror), as the rungs of 6 register bits (at their middles) below each of the 8 upper',
             ' * interval boundaries (see tools/pitch_ref.py). Do not edit. */',
             '#define PITCH_RUNGS %d' % RUNGS,
             'static const unsigned char pitch_rungs[%d][%d][8] = {' % (GRID, GRID - CENTRE)]
    for d in range(GRID):
        lines.append('  { /* delta %d: size %+.3f */' % (d, grid_delta(d)))
        for r in range(GRID - CENTRE):
            lines.append('    { %s },' % ', '.join('%d' % x for x in t[d][r]))
        lines.append('  },')
    lines.append('};')
    return '\n'.join(lines) + '\n'


def write_table():
    open(TPATH, 'w').write(table_source())
    print('wrote', TPATH)


def run_tests():
    fails = []
    v = json.load(open(VPATH))

    def check(name, got, want):
        if got != want:
            fails.append('%s: got %s, want %s' % (name, got, want))

    # 1. the intervals: rho and -rho mirror rung for rung; rho 0 is its own mirror; each
    # interval's rungs are within one of its share of the 64 (point sampling: no more apart);
    # the mean step size rises evenly with delta
    n_int = 0
    for d in range(GRID):
        for r in range(GRID):
            got = [interval(d, r, k) for k in range(RUNGS)]
            check('mirror d%d r%d' % (d, r), got, [-interval(d, 2 * CENTRE - r, RUNGS - 1 - k) for k in range(RUNGS)])
            p = interval_probs(grid_delta(d), grid_up(r))
            for i in range(9):
                n = got.count(i - 4)
                if abs(n - p[i] * RUNGS) > 1.0 + TIE:
                    check('share d%d r%d interval %d' % (d, r, i - 4), n, round(p[i] * RUNGS))
            n_int += RUNGS
    for d in range(GRID):
        check('monotone d%d' % d, all(row == sorted(row) for row in table()[d]), True)
    for d in range(GRID):                       # the stored mirror = computing rho < 8 directly
        for r in range(CENTRE):
            check('direct d%d r%d' % (d, r), [interval(d, r, k) for k in range(RUNGS)],
                  [x - 4 for x in rung_intervals(d, r)])
    for d in range(GRID):                       # RHO moves no share between sizes (the shares)
        p0 = interval_probs(grid_delta(d), 0.5)
        for r in range(GRID):
            p = interval_probs(grid_delta(d), grid_up(r))
            sz = [p[4]] + [p[4 - m] + p[4 + m] for m in range(1, 5)]
            if max(abs(a - b) for a, b in zip(sz, [p0[4]] + [2 * p0[4 + m] for m in range(1, 5)])) > 1e-9:
                check('sizes kept d%d r%d' % (d, r), sz, p0)
    sizes = [sum(abs(interval(d, CENTRE, k)) for k in range(RUNGS)) / RUNGS for d in range(GRID)]
    even = (sizes[-1] - sizes[0]) / (GRID - 1)
    for d in range(1, GRID):
        if abs(sizes[d] - sizes[d - 1] - even) > even * 0.5:
            check('even step size d%d' % d, round(sizes[d] - sizes[d - 1], 3), round(even, 3))

    # 2. absolute mode
    n_abs = abs_float = 0
    for row in v['absolute']:
        qv, length, inv, st, bits, want = row[:6], row[6], row[7], row[8], row[9], row[10]
        q = cfg_from(qv, (inv, st), mode=ABSOLUTE)
        got = note(q, bits, length)
        if got != want:
            # explained only if pv.wtf's float arithmetic gives its answer
            if to_note(q, js_absolute_degree(q, bits, length)) == want:
                abs_float += 1
            else:
                check('absolute %s' % row, got, want)
        n_abs += 1

    # 5. the integer degree count equals pv.wtf's float forms for every range and scale
    for rng in range(1, 121):
        for s in range(len(SCALES)):
            q = Cfg(scale=s, range=rng)
            n = scale_len(q)
            check('degrees r%d s%d' % (rng, s), rng * n // 12, math.floor(n * (rng / 12)))
            check('rangeInDegrees r%d s%d' % (rng, s), rng * n // 12, math.floor((rng / 12) * n))

    # 6. where exact absolute degrees differ from pv.wtf's float ones. floor(v * t / m) can only
    # differ from Math.floor((v / m) * t) where v * t / m is a whole number (elsewhere it is
    # at least 1/m >= 2^-32 from one, far more than the rounding error), so enumerating every
    # such v (multiples of m / gcd(m, t)) over every length, range and scale is complete.
    ties = {}   # (invert, whole octaves) -> [values, differing]
    for length in range(1, 33):
        m = (1 << length) - 1
        for rng in range(1, 49):
            for s in range(len(SCALES)):
                for inv in (0, 1):
                    q = Cfg(scale=s, range=rng, mode=ABSOLUTE, invert=inv)
                    t = degrees(q)
                    step = m // math.gcd(m, t)
                    for x in range(0, m + 1, step):
                        b = m - x if inv else x
                        k = ties.setdefault((inv, rng % 12 == 0), [0, 0])
                        k[0] += 1
                        if absolute_degree(q, b, length) != js_absolute_degree(q, b, length):
                            k[1] += 1

    for f in fails[:20]:
        print('FAIL', f)
    print('%s: %d failures; %d interval lookups (every grid point and rung: mirrored, shares); '
          'pv.wtf vectors: %d absolute notes (%d differ by pv.wtf float rounding)'
          % ('FAILED' if fails else 'OK', len(fails), n_int, n_abs, abs_float))
    print('absolute mode, register values where pv.wtf\'s float degree is one below the exact one '
          '(of the values where value * degrees / (2^length - 1) is whole; all others agree), lengths 1..32, '
          'all scales:')
    for (inv, octs), (n, d) in sorted(ties.items()):
        print('  %-6s ranges %-17s %4d of %d' % ('invert' if inv else 'plain', 'in whole octaves' if octs
                                                   else '1..48 not octaves', d, n))
    check('plain whole-octave ties agree', ties[(0, True)][1], 0)
    return 1 if fails else 0


if __name__ == '__main__':
    if '--write-table' in sys.argv:
        write_table()
        sys.exit(0)
    sys.exit(run_tests())
