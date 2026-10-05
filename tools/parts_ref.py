#!/usr/bin/env python3
"""Reference for the per-track part model: pv.wtf's Rhythm.compute on the DN2 rules.

Each track is a full pv.wtf sequencer: a main density / clustering / rotation,
four parts (density, length weight and clustering as offsets; rotation; logic;
invert; Euclid or shift-register source; forced steps), and a length mode:
  locked:  the parts split the pattern by weight, played one after another;
  boolean: every part spans the pattern; part i combines with part i-1 by its
           logic; you hear part `listen`.
(pv.wtf's unlocked mode, where the part lengths need not add up to the track's,
is not here: it is polymetric against the track's own loop.)

Integer units, chosen so the float maths of the original is matched exactly:
densities and clusterings 1/256, part length weights 1/1280.

    python3 tools/parts_ref.py     # check against tests/pvwtf_parts_vectors.json
"""
import json
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import gen_ref as G  # noqa: E402
from euclid_ref import rot  # noqa: E402

LOCKED, BOOLEAN = 0, 1
LOGIC = ['none', 'and', 'or', 'xor', 'nand', 'nor', 'mask']
WONE = 1280  # part length weight 1.0


class Part:
    def __init__(self, enabled=True, density=0, length=0, clustering=0, rotation=0,
                 logic=0, invert=False, sr=False, force_on=0, force_off=0):
        self.enabled, self.density, self.length, self.clustering = enabled, density, length, clustering
        self.rotation, self.logic, self.invert, self.sr = rotation, logic, invert, sr
        self.force_on, self.force_off = force_on, force_off      # step masks within the part


def part_lengths(mode, L, parts):
    if mode == BOOLEAN:
        return [L] * 4
    w = [max(WONE // 10, WONE + p.length) if p.enabled else 0 for p in parts]
    total = sum(w)
    if total == 0:
        return [0] * 4
    lens = [0 if x == 0 else max(1, (2 * x * L + total) // (2 * total)) for x in w]   # round(x/total*L)
    diff = L - sum(lens)
    if diff:
        order = sorted((i for i in range(4) if parts[i].enabled), key=lambda i: -lens[i])  # stable
        inc = 1 if diff > 0 else -1
        remaining = abs(diff)
        for i in order:
            if remaining <= 0:
                break
            if inc < 0 and lens[i] <= 1:
                continue
            lens[i] += inc
            remaining -= 1
    return lens


def part_values(g_density, g_clu, g_rot, part, plen):
    """-> pulses, clustering (0..256), rotation. Density in 1/65536 to stay exact."""
    if part.density > 0:
        d = g_density * 256 + (256 - g_density) * part.density
    elif part.density < 0:
        d = g_density * (256 + part.density)
    else:
        d = g_density * 256
    d = max(0, min(65536, d))
    if d * 100 >= 99 * 65536:
        k = plen
    elif d * 100 <= 65536:
        k = 0
    else:
        k = (d * plen + 32768) // 65536
    k = max(0, min(plen, k))
    return k, max(0, min(256, g_clu + part.clustering)), g_rot + part.rotation


SRC_EUC, SRC_SR, SRC_TRK = range(3)    # Part.sr (True = SRC_SR, as pv.wtf's shift-reg)


def compute(mode, L, g_density, g_clu, g_rot, parts, sr_bits, trk_bits=None, sr_steps=None, sr_len=0):
    """-> (part lengths, outputs per part). trk_bits: the track's stored note trigs over L steps
    (source SRC_TRK). The register (source SRC_SR, boolean mode), either
      sr_steps: the mod's live register (0.9): sr_steps[i] = its bits (an int) as step i plays,
                sr_len its length; the part plays bit (rotation mod sr_len) each step, no shift; or
      sr_bits:  pv.wtf's snapshot pattern over L steps, rotated like a Euclid part (the vectors)."""
    lens = part_lengths(mode, L, parts)
    outs = []
    for i, p in enumerate(parts):
        n = lens[i]
        k, c, r = part_values(g_density, g_clu, g_rot, p, n)
        if mode == BOOLEAN and int(p.sr) == SRC_SR and sr_steps is not None:
            tap = r % sr_len if sr_len else 0
            src, rotated = None, [(sr_steps[i] >> tap) & 1 if i < len(sr_steps) else 0 for i in range(L)]
        elif mode == BOOLEAN and int(p.sr) == SRC_SR:
            src = sr_bits[:L]
        elif mode == BOOLEAN and int(p.sr) == SRC_TRK:
            src = list(trk_bits[:L]) if trk_bits else [0] * L
        else:
            src = MORPH[0](k, n, c) if n else []
        if src is not None:
            rotated = rot(src, r) if src else []
        if mode == BOOLEAN and i > 0:
            out = G.logic(outs[i - 1], rotated, LOGIC[p.logic]) if p.logic else list(rotated)
        else:
            out = list(rotated)
        if p.invert:
            out = [1 - x for x in out]
        for s in range(n):
            if p.force_on >> s & 1:
                out[s] = 1
            elif p.force_off >> s & 1:
                out[s] = 0
        outs.append(out)
    return lens, outs


def gates(mode, L, lens, outs, listen):
    """The pattern the track plays, one gate per step."""
    if mode == BOOLEAN:
        o = outs[listen]
        return [o[b % L] for b in range(L)]
    g = []
    for i in range(4):
        g += outs[i][:lens[i]]
    return g


# the clustering morph: the mod's (gen_ref.morph); run_vectors uses pv.wtf's
MORPH = [G.morph]


def run_vectors():
    vpath = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'tests', 'pvwtf_parts_vectors.json')
    fails = []
    vs = json.load(open(vpath))['vectors']
    MORPH[0] = G.pv_morph               # pv.wtf's own end side (the mod's differs above 128)
    for n, v in enumerate(vs):
        mode = BOOLEAN if v['mode'] == 'boolean' else LOCKED
        L = v['L']
        sr = v['sr']
        bits = [int(x) for x in sr['bits']]
        sr_pat = [bits[(i + sr['tickIndex']) % sr['length']] for i in range(L)]
        parts = []
        for p in v['parts']:
            on = off = 0
            for idx, f in p['forcedBeats'].items():
                if f == 'on':
                    on |= 1 << int(idx)
                else:
                    off |= 1 << int(idx)
            parts.append(Part(p['enabled'], p['density'], p['length'], p['clustering'], p['rotation'],
                              LOGIC.index(p['logic']), p['invert'], p['source'] == 'shift-reg', on, off))
        lens, outs = compute(mode, L, int(v['globalDensity']), int(v['globalClustering']), v['globalRotation'],
                             parts, sr_pat)
        if lens != v['partLengths']:
            fails.append('#%d lengths %s != %s' % (n, lens, v['partLengths']))
            continue
        got = ''.join(str(x) for x in gates(mode, L, lens, outs, v['listen']))
        if got != v['gates']:
            fails.append('#%d %s L=%d gates\n  got  %s\n  want %s' % (n, v['mode'], L, got, v['gates']))
    MORPH[0] = G.morph
    for f in fails[:8]:
        print('FAIL', f)
    print('%s: %d failures in %d pv.wtf part-model vectors' % ('FAILED' if fails else 'OK', len(fails), len(vs)))
    return 1 if fails else 0


if __name__ == '__main__':
    sys.exit(run_vectors())
