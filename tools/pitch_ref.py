#!/usr/bin/env python3
"""Reference for the pitch generator: PV's pv.wtf shift-register pitch, in integers.

Ported from the pv.wtf euclidean-sequencer playground (docs/findings/pitch.md):
SCALES + getRotatedScale (modal shift), the Quantizer (root, base note, circle of fifths,
range), SR.getPitch in both modes (absolute: _getStandardPitch; intervals: _updateContourPitch
+ _getContourPitch, with the invert and stretch deltas), generateIntervalProbs /
mapNumberToInterval / bitsToNormalized, the wrap/fold/clamp windows and the anchor. The
standalone createContourSR/tickContourSR (not called by the sequencer) are in legacy_run.

Registers are ints, bit i = bits[i] (bit 0 newest), as in src/gen.c.

Integer units (where pv.wtf uses floats):
  - absolute: normalized = value / (2^length - 1), degree = floor(normalized * degrees)
    -> floor(value * degrees / (2^length - 1)), exact rational arithmetic; invert uses
    (2^length - 1 - value). Float rounding in pv.wtf can land one degree lower when the
    product is (or is within an ulp of) an integer: counted by run_tests.
  - degrees in range: floor((range / 12) * notes) -> range * notes // 12 (identical for
    every range 1..120 and scale size, checked below).
  - intervals: delta and rho on a 17-step grid, index 0..16 = (k - 8) / 8. Per grid point,
    the 9 cumulative probabilities of generateIntervalProbs (computed by PV's own JS, in the
    vectors) become thresholds in units of 1/9765 (9765 = lcm(2^k - 1, k = 1..6), so every
    bitsToNormalized value v / (2^k - 1) of up to 6 interval bits is a whole number of
    units): THRESH[d][r][i] = the least j with float(j / 9765) >= cumulative_i. Then
    "normalized < cumulative_i" is exactly "j < THRESH" for every value, ties included,
    because j / 9765 and v / (2^k - 1) are the same rational and so the same double.
    The values fit u16 (src/pitch_table.h, written by --write-table).

    python3 tools/pitch_ref.py                 # check against tests/pvwtf_pitch_vectors.json
    python3 tools/pitch_ref.py --write-table   # regenerate src/pitch_table.h from the vectors
"""
import json
import math
import os
import random
import sys

here = os.path.dirname(os.path.abspath(__file__))
VPATH = os.path.join(here, '..', 'tests', 'pvwtf_pitch_vectors.json')
TPATH = os.path.join(here, '..', 'src', 'pitch_table.h')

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
UNITS = 9765        # lcm(1, 3, 7, 15, 31, 63)
MAX_IBITS = 6


class Cfg:
    """A track's quantizer; field names as struct pitch_cfg in src/pitch.h."""

    def __init__(self, scale=4, root=0, base=48, modal=0, fifths=0, range=24, mode=INTERVALS,
                 ibits=6, delta=8, rho=8, window=WRAP, anchor=0, invert=0, stretch=0, kmask=0):
        self.scale, self.root, self.base, self.modal, self.fifths, self.range = scale, root, base, modal, fifths, range
        self.mode, self.ibits, self.delta, self.rho, self.window, self.anchor = mode, ibits, delta, rho, window, anchor
        self.invert, self.stretch, self.kmask = invert, stretch, kmask

    def fields(self):
        return [self.scale, self.root, self.base, self.modal, self.fifths, self.range, self.mode, self.ibits,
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
    return max(1, q.range * scale_len(q) // 12)


def to_note(q, deg):
    n = scale_len(q)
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

def thresholds(probs):
    """9 cumulative probabilities (summed as mapNumberToInterval does) -> units of 1/UNITS."""
    out, cum = [], 0.0
    for p in probs:
        cum += p
        j = max(0, int(cum * UNITS) - 2)
        while j / UNITS < cum and j <= UNITS:
            j += 1
        out.append(j)
    return out


_TABLE = None


def table():
    global _TABLE
    if _TABLE is None:
        v = json.load(open(VPATH))
        _TABLE = [[None] * GRID for _ in range(GRID)]
        for d, r, probs in v['probs']:
            _TABLE[d][r] = thresholds(probs)
    return _TABLE


def interval(delta, rho, ibits, bits):
    """mapNumberToInterval(bitsToNormalized(bits, ibits), generateIntervalProbs(delta, rho))."""
    m = (1 << ibits) - 1
    j = (bits & m) * (UNITS // m)
    for i, t in enumerate(table()[delta][rho]):
        if j < t:
            return i - 4
    return 0  # past the last cumulative (it can sum to just under 1): pv.wtf's "stay"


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
    return window(q, pitch + interval(q.delta, q.rho, q.ibits, bits))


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


def legacy_run(q, length, bits, newbits, anchor_beats):
    """pv.wtf tickContourSR (createContourSR's register; not used by the sequencer): the anchor
    counts beats and replaces that beat's interval, fifths add 7 per step without mod 12."""
    pitch, count, notes = 0, 0, []
    n = scale_len(q)
    for nb in newbits:
        bits = shift(bits, length, nb)
        count += 1
        if anchor_beats > 0 and count >= anchor_beats:
            pitch, count = 0, 0
        else:
            pitch += interval(q.delta, 8, q.ibits, bits)
        pitch = window(q, pitch)
        notes.append(q.base + q.root + 12 * (pitch // n) + semis(q, pitch % n) + q.fifths * 7)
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
             '/* Generated by tools/pitch_ref.py --write-table from tests/pvwtf_pitch_vectors.json:',
             ' * pv.wtf generateIntervalProbs(delta, rho) on the grid (k - 8) / 8, as 9 cumulative',
             ' * thresholds in units of 1/%d (see tools/pitch_ref.py). Do not edit. */' % UNITS,
             '#define PITCH_UNITS %d' % UNITS,
             'static const unsigned short pitch_thresh[%d][%d][9] = {' % (GRID, GRID)]
    for d in range(GRID):
        lines.append('  { /* delta %+d/8 */' % (d - 8))
        for r in range(GRID):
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

    # 1. the interval table at every grid point, every value of 1..6 bits (exhaustive)
    n_int = 0
    for d, r, nb, s in v['interval']:
        got = ''.join(str(interval(d, r, nb, x) + 4) for x in range(1 << nb))
        check('interval d%d r%d nb%d' % (d, r, nb), got, s)
        n_int += len(s)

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

    # 3. intervals mode, sequences of beats
    n_con = n_con_notes = 0
    for c in v['contour']:
        q = cfg_from(c['q'], c['d'], mode=INTERVALS, ibits=c['ibits'], delta=c['delta'], rho=c['rho'],
                     window=c['window'], anchor=c['anchor'])
        want = [int(x) for x in c['notes'].split()]
        got = run(q, c['length'], c['bits0'], [int(x) for x in c['newBits']], c['cycle'])
        check('contour #%d' % n_con, got, want)
        n_con += 1
        n_con_notes += len(want)

    # 4. the standalone tickContourSR
    n_leg = 0
    for c in v['legacy']:
        q = cfg_from(c['q'], mode=INTERVALS, ibits=c['ibits'], delta=c['delta'], window=c['window'])
        want = [int(x) for x in c['notes'].split()]
        got = legacy_run(q, c['length'], c['bits0'], [int(x) for x in c['newBits']], c['anchor'])
        check('legacy #%d' % n_leg, got, want)
        n_leg += 1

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
    print('%s: %d failures; pv.wtf vectors: %d interval lookups (exhaustive over the 17x17 grid, 1..6 bits), '
          '%d absolute notes (%d differ by pv.wtf float rounding), %d interval sequences (%d notes), '
          '%d tickContourSR sequences' % ('FAILED' if fails else 'OK', len(fails), n_int, n_abs, abs_float,
                                          n_con, n_con_notes, n_leg))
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
