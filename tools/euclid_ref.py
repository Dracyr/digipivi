#!/usr/bin/env python3
"""Reference Euclidean generator for digi-euclid, and its tests.

The handover's placeholder convention (section 4, Phase 3), with each
rotation term clamped to +-(len-1) before use, in the spirit of the
Digitone II's Euclid page.

Step i of a pattern maps to bit i of a mask (step 1 = bit 0), as the C port
will store it.

    python tools/euclid_ref.py           # run the tests
    python tools/euclid_ref.py 16 4 0 3 2 1 0   # print one pattern
"""
import json
import os
import sys

MAX_STEPS = 64  # Digitakt mk1 track length is 1-64


def euclid(k, n):
    """k pulses spread as evenly as possible over n steps; step 0 is a pulse when k > 0."""
    if n <= 0:
        return []
    k = max(0, min(k, n))
    return [((i * k) % n) < k for i in range(n)]


def rot(p, r):
    """Rotate later by r steps: positive r moves pulses to higher steps."""
    n = len(p)
    return [p[(i - r) % n] for i in range(n)] if n else p


OPS = {
    0: lambda a, b: a or b,        # OR
    1: lambda a, b: a != b,        # XOR
    2: lambda a, b: a and b,       # AND
    3: lambda a, b: a and not b,   # SUB = gen1 AND NOT gen2
}
OP_NAMES = {0: 'OR', 1: 'XOR', 2: 'AND', 3: 'SUB'}


def clamp_rot(r, n):
    """Keep each rotation in +-(len-1)."""
    return max(-(n - 1), min(n - 1, r)) if n else 0


def generate(n, k1, r1, k2, r2, op, tro):
    r1, r2, tro = (clamp_rot(r, n) for r in (r1, r2, tro))
    a, b = rot(euclid(k1, n), r1), rot(euclid(k2, n), r2)
    return rot([OPS[op](x, y) for x, y in zip(a, b)], tro)


def to_mask(p):
    return sum(1 << i for i, on in enumerate(p) if on)


def to_str(p):
    return ''.join('x' if on else '.' for on in p)


# --- an independent oracle: Bjorklund's algorithm, as in Toussaint (2005) ---

def bjorklund(k, n):
    if k <= 0:
        return [False] * n
    if k >= n:
        return [True] * n
    a = [[True] for _ in range(k)]
    b = [[False] for _ in range(n - k)]
    while len(b) > 1:
        m = min(len(a), len(b))
        a, b = [a[i] + b[i] for i in range(m)], (a[m:] if len(a) > m else b[m:])
    return [x for g in a + b for x in g]


def is_rotation(p, q):
    return len(p) == len(q) and (not p or any(rot(q, r) == p for r in range(len(q))))


def is_maximally_even(p):
    """Every pair of pulses d pulses apart is either floor or ceil of d*n/k steps apart."""
    n, idx = len(p), [i for i, on in enumerate(p) if on]
    k = len(idx)
    if k < 2:
        return True
    for d in range(1, k):
        gaps = {(idx[(j + d) % k] - idx[j]) % n for j in range(k)}
        if len(gaps) > 2 or max(gaps) - min(gaps) > 1:
            return False
    return True


def run_tests():
    fails = []

    def check(name, cond):
        if not cond:
            fails.append(name)

    # Known patterns (Toussaint), up to rotation, and exact under our convention.
    known = {(3, 8): 'x..x..x.', (5, 8): 'x.xx.xx.', (4, 16): 'x...x...x...x...',
             (2, 5): 'x.x..', (3, 7): 'x.x.x..', (5, 16): 'x..x..x..x..x...'}
    for (k, n), s in known.items():
        check(f'known E({k},{n}) is a rotation of {s}', is_rotation(euclid(k, n), [c == 'x' for c in s]))
    check('E(3,8) exact', to_str(euclid(3, 8)) == 'x..x..x.')

    for n in range(1, MAX_STEPS + 1):
        for k in range(0, n + 1):
            p = euclid(k, n)
            check(f'E({k},{n}) length', len(p) == n)
            check(f'E({k},{n}) count', sum(p) == k)
            check(f'E({k},{n}) first step', p[0] == (k > 0))
            check(f'E({k},{n}) maximally even', is_maximally_even(p))
            check(f'E({k},{n}) rotation of Bjorklund', is_rotation(p, bjorklund(k, n)))

    # Edge cases.
    check('k > n clamps', euclid(20, 16) == [True] * 16)
    check('k < 0 clamps', euclid(-1, 16) == [False] * 16)
    check('n = 0', euclid(3, 0) == [] and generate(0, 3, 1, 2, 1, 0, 1) == [])
    check('rot by n is identity', rot(euclid(3, 8), 8) == euclid(3, 8))
    check('rot +1 moves later', to_str(rot(euclid(3, 8), 1)) == '.x..x..x')
    check('rot -1 == rot n-1', rot(euclid(5, 13), -1) == rot(euclid(5, 13), 12))

    # Operators against a second generator.
    for op in range(4):
        p = generate(16, 4, 0, 3, 0, op, 0)
        a, b = euclid(4, 16), euclid(3, 16)
        want = [OPS[op](x, y) for x, y in zip(a, b)]
        check(f'op {OP_NAMES[op]}', p == want)
    check('SUB = A and not B', to_str(generate(8, 4, 0, 2, 0, 3, 0)) == '..x...x.')
    check('XOR self = empty', not any(generate(16, 5, 2, 5, 2, 1, 0)))
    check('track rotation applies last', generate(8, 3, 0, 0, 0, 0, 2) == rot(euclid(3, 8), 2))
    check('mask bit order', to_mask(euclid(3, 8)) == 0b01001001)

    # Rotation clamp: len 16, k1 = 3.
    for r1, tro, want in ((16, 0, 0x8420), (20, 0, 0x8420), (-20, 0, 0x1082), (0, 17, 0x8420)):
        check(f'clamp r1={r1} tro={tro}', to_mask(generate(16, 3, r1, 0, 0, 0, tro)) == want)

    # Vectors, if present.
    vpath = os.path.join(os.path.dirname(__file__), '..', 'tests', 'vectors.json')
    nvec = 0
    if os.path.exists(vpath):
        with open(vpath) as f:
            for v in json.load(f)['vectors']:
                got = to_mask(generate(v['len'], v['k1'], v['r1'], v['k2'], v['r2'], v['op'], v['tro']))
                check(f"vector {v.get('name', v)}: {got:#x} != {int(v['mask'], 16):#x}", got == int(v['mask'], 16))
                nvec += 1

    for f in fails[:20]:
        print('FAIL', f)
    print(f'{"FAILED" if fails else "OK"}: {len(fails)} failures; {nvec} vectors checked')
    return 1 if fails else 0


if __name__ == '__main__':
    if len(sys.argv) == 8:
        p = generate(*map(int, sys.argv[1:]))
        print(to_str(p), hex(to_mask(p)))
    else:
        sys.exit(run_tests())
