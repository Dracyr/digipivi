#!/usr/bin/env python3
"""Reference for the live generator: PV's pv.wtf rhythm algorithms on the DN2 Euclid rule.

Ported from the pv.wtf euclidean-sequencer playground (docs/ideas.md, "PV's designs"),
with two deliberate changes, both PV's decision to follow the Digitone II:
  - Euclid is the DN2 rule (tools/euclid_ref.py), not Bjorklund;
  - positive rotation moves hits later (pv.wtf's rotatePattern moves them earlier).
Everything is integer so the C port (src/gen.c) can match it bit for bit:
fractions are 0..256 (256 = 1.0).

A pattern is a list of 0/1; masks use bit i = step i.

    python3 tools/gen_ref.py        # check against tests/pvwtf_vectors.json and self-tests
"""
import json
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from euclid_ref import euclid as _euclid, rot  # noqa: E402

ONE = 256  # fixed-point 1.0


def euclid(k, n):
    return [1 if x else 0 for x in _euclid(k, n)]


def anti_start(k, n):
    """pv.wtf antiEuclideanRhythm: cluster hits after step 0, spread the rest."""
    if k < 0 or n <= 0 or k > n:
        return []
    if k == 0:
        return [0] * n
    if k == n:
        return [1] * n
    r = [0] * n
    if k == 1:
        r[0] = 1
        return r
    if k == 2:
        r[0] = r[1] = 1
        return r
    pos = [0]
    rem = k - 1
    clustered = rem // 2
    pos += [i + 1 for i in range(clustered)]
    spread = rem - clustered
    if spread > 0:
        gap = (n - 1 - clustered) // spread
        for i in range(spread):
            p = clustered + 1 + i * gap
            if p < n:
                pos.append(p)
    for p in pos:
        r[p] = 1
    return r


def anti_end(k, n):
    """pv.wtf antiEuclideanEndRhythm: anti_start mirrored around step 0."""
    if k < 0 or n <= 0 or k > n:
        return []
    if k == 0:
        return [0] * n
    if k == n:
        return [1] * n
    s = anti_start(k, n)
    r = [0] * n
    r[0] = s[0]
    for i in range(1, n):
        r[n - i] = s[i]
    return r


def _onsets(p):
    return [i for i, v in enumerate(p) if v == 1]


def _wrap(d, n):
    if abs(d) * 2 > n:  # |d| > n/2
        d = d - n if d > 0 else d + n
    return d


def interp(a, b, t):
    """pv.wtf interpolateBetweenRhythms with t in 0..256: move hits one step at a time."""
    if t <= 0:
        return list(a)
    if t >= ONE:
        return list(b)
    sa, sb = _onsets(a), _onsets(b)
    if len(sa) != len(sb):
        return list(a) if t * 2 < ONE else list(b)
    n = len(a)
    moves = []
    for i, p in enumerate(sa):
        moves.append((abs(_wrap(sb[i] - p, n)), i, sb[i]))
    moves.sort(key=lambda m: (-m[0], m[1]))
    total = sum(m[0] for m in moves)
    nmoves = (t * total + ONE // 2) // ONE  # Math.round(t * total), t*total >= 0
    r = list(a)
    made = 0
    while made < nmoves:
        moved = False
        for dist, idx, target in moves:
            if made >= nmoves:
                break
            cur = _onsets(r)[idx]
            d = _wrap(target - cur, n)
            if d != 0:
                np_ = (cur + (1 if d > 0 else -1)) % n
                if r[np_] == 0:
                    r[cur] = 0
                    r[np_] = 1
                    made += 1
                    moved = True
        if not moved:
            break
    return r


def pv_morph(k, n, c):
    """pv.wtf oneDimensionalMorphRhythm, c in 0..256: start-cluster -> Euclid (128) -> end-cluster."""
    e = euclid(k, n)
    if c * 2 < ONE:
        return interp(anti_start(k, n), e, c * 2)
    return interp(e, anti_end(k, n), c * 2 - ONE)


def morph(k, n, c):
    """The mod's (0.9): pv_morph, but above 128 from the end cluster towards Euclid, as
    below 128 from the start cluster (pv.wtf's end side clusters only near 256).
    Equal to pv_morph for c <= 128 and c = 256."""
    if c * 2 <= ONE:
        return pv_morph(k, n, c)
    return interp(anti_end(k, n), euclid(k, n), (ONE - c) * 2)


def pulses(density, n):
    """pv.wtf computePartValues: density 0..256 -> pulses, with its 0.01 / 0.99 snaps."""
    if density * 100 >= 99 * ONE:
        return n
    if density * 100 <= ONE:
        return 0
    return max(0, min(n, (density * n + ONE // 2) // ONE))


LOGIC = {
    'none': lambda p, c: c,
    'and': lambda p, c: p & c,
    'or': lambda p, c: p | c,
    'xor': lambda p, c: p ^ c,
    'nand': lambda p, c: 1 - (p & c),
    'nor': lambda p, c: 1 - (p | c),
    'mask': lambda p, c: p & (1 - c),  # = DN2 SUB: previous and not current
}


def logic(prev, cur, op):
    return [LOGIC[op](p, c) for p, c in zip(prev, cur)]


# ---- shift register (pv.wtf createShiftRegister / tickShiftRegisterState) ----
# Random numbers come from xorshift32 so a run is reproducible and the C port matches.

def xorshift32(s):
    s ^= (s << 13) & 0xffffffff
    s ^= s >> 17
    s ^= (s << 5) & 0xffffffff
    return s & 0xffffffff


class SR:
    """bits[0] is the newest. prob 0..256: 256 lock, 0 invert, 128 random."""

    def __init__(self, length=16, seed=1):
        self.length = max(1, min(32, length))
        self.seed = seed or 1
        self.bits = []
        for _ in range(32):
            self.seed = xorshift32(self.seed)
            self.bits.append(self.seed >> 31)
        self.prob = ONE
        self.tick_index = 0

    def _rand(self):  # 0..255
        self.seed = xorshift32(self.seed)
        return self.seed >> 24

    def tick(self):
        out = self.bits[self.length - 1]
        p = self.prob
        if p >= ONE:
            new = out
        elif p <= 0:
            new = 1 - out
        elif p * 2 > ONE:  # bias toward keeping
            keep = (p - ONE // 2) * 2  # 0..256
            new = out if self._rand() < keep else self._rand() >> 7
        else:  # bias toward inverting
            inv = ONE - p * 2
            new = 1 - out if self._rand() < inv else self._rand() >> 7
        for i in range(self.length - 1, 0, -1):
            self.bits[i] = self.bits[i - 1]
        self.bits[0] = new
        self.tick_index = (self.tick_index + 1) % self.length
        return new

    def pattern(self, n):
        """pv.wtf getSrPattern: compensates rotation so a locked register reads stable."""
        return [self.bits[(i + self.tick_index) % self.length] for i in range(n)]


def to_mask(p):
    return sum(1 << i for i, v in enumerate(p) if v)


def run_tests():
    fails = []

    def check(name, cond):
        if not cond:
            fails.append(name)

    s = lambda p: ''.join(str(x) for x in p)
    vpath = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'tests', 'pvwtf_vectors.json')
    v = json.load(open(vpath))
    for k, n, want in v['anti_start']:
        check('anti_start(%d,%d)' % (k, n), s(anti_start(k, n)) == want)
    for k, n, want in v['anti_end']:
        check('anti_end(%d,%d)' % (k, n), s(anti_end(k, n)) == want)
    for k, n, c, want in v['morph']:
        check('morph(%d,%d,%s)' % (k, n, c), s(pv_morph(k, n, int(round(c * ONE)))) == want)
    for a, b, t, want in v['interp']:
        A, B = [int(x) for x in a], [int(x) for x in b]
        check('interp(%s,%s,%s)' % (a, b, t), s(interp(A, B, int(t))) == want)
    nv = sum(len(v[k]) for k in ('anti_start', 'anti_end', 'morph', 'interp'))

    # morph endpoints and invariants
    for n in range(1, 33):
        for k in range(n + 1):
            check('morph(%d,%d,128) = euclid' % (k, n), morph(k, n, 128) == euclid(k, n))
            for c in (0, 64, 128, 192, 256):
                check('morph keeps k (%d,%d,%d)' % (k, n, c), sum(morph(k, n, c)) == k)
            for c in range(0, 257, 8):   # pv.wtf's below Euclid and at the end cluster
                if c <= 128 or c == 256:
                    check('morph = pv_morph (%d,%d,%d)' % (k, n, c), morph(k, n, c) == pv_morph(k, n, c))
    # density
    check('pulses snaps', pulses(0, 16) == 0 and pulses(ONE, 16) == 16 and pulses(128, 16) == 8)
    # logic: mask = DN2 SUB
    a, b = euclid(4, 8), euclid(2, 8)
    check('mask = SUB', logic(a, b, 'mask') == [x & (1 - y) for x, y in zip(a, b)])
    # shift register: lock repeats, invert flips with period 2*len, random is reproducible
    r = SR(8, seed=7); first = r.pattern(8)
    for _ in range(8): r.tick()
    check('SR locked is stable', r.pattern(8) == first)
    r = SR(8, seed=7); r.prob = 0; before = list(r.bits[:8])
    for _ in range(8): r.tick()
    check('SR invert flips', r.bits[:8] == [1 - x for x in before])
    r1, r2 = SR(16, 99), SR(16, 99)
    r1.prob = r2.prob = 128
    check('SR reproducible', [r1.tick() for _ in range(100)] == [r2.tick() for _ in range(100)])

    for f in fails[:20]:
        print('FAIL', f)
    print('%s: %d failures; %d pv.wtf vectors checked' % ('FAILED' if fails else 'OK', len(fails), nv))
    return 1 if fails else 0


if __name__ == '__main__':
    sys.exit(run_tests())
