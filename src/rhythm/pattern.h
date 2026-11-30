/* SPDX-License-Identifier: GPL-2.0-or-later */
/* gen: the live generator's pure functions. No C library, no floating point,
 * no firmware calls, so it runs on the host (tests) and on the ColdFire.
 *
 * A pattern of n steps (1..64) is a u64 mask, bit i = step i.
 * Fractions are 0..256 (256 = 1.0). Reference: tools/gen_ref.py (PV's pv.wtf
 * algorithms on the DN2 Euclid rule) and tools/euclid_ref.py (DN2). */
#ifndef RHYTHM_PATTERN_H
#define RHYTHM_PATTERN_H

#include "base/defs.h"

typedef unsigned long long gen_mask;

/* Steps 0..n-1 set (n 0..64), from 32-bit halves: gcc's ((gen_mask)1 << n) - 1
 * is a subq/subx pair on a known-zero low word, which Unicorn's ARM64 JIT
 * (digiemu on a Mac) dies on with SIGILL; tools/ucbug.py finds such code. */
static inline gen_mask gen_low(int n)
{
    unsigned lo = n >= 32 ? 0xffffffffu : n <= 0 ? 0u : (1u << n) - 1u;
    unsigned hi = n >= 64 ? 0xffffffffu : n <= 32 ? 0u : (1u << (n - 32)) - 1u;
    return (gen_mask)hi << 32 | lo;
}

/* DN2's rule: step i is on when (i*k) mod n < k. k is clamped to 0..n. */
gen_mask gen_euclid(int k, int n);
/* Positive r moves hits later (DN2); any r, wrapped mod n. */
gen_mask gen_rotate(gen_mask m, int n, int r);
/* pv.wtf anti-Euclidean: hits clustered at the start / mirrored to the end. */
gen_mask gen_anti_start(int k, int n);
gen_mask gen_anti_end(int k, int n);
/* pv.wtf interpolation: move hits one step at a time from a towards b, t 0..256.
 * Different hit counts snap to a (t < 128) or b. */
gen_mask gen_interp(gen_mask a, gen_mask b, int n, int t);
/* Clustering morph, c 0..256: start-cluster (0) -> Euclid (128) -> end-cluster (256).
 * pv.wtf's below 128; above, the mod runs from the end cluster towards Euclid
 * (as below; pv.wtf goes from Euclid to the cluster, which clusters only near 256). */
gen_mask gen_morph(int k, int n, int c);

enum gen_logic { GEN_NONE, GEN_AND, GEN_OR, GEN_XOR, GEN_NAND, GEN_NOR, GEN_MASK };
/* GEN_MASK = prev and not cur (DN2's SUB). */
gen_mask gen_logic(gen_mask prev, gen_mask cur, int n, int op);

#endif /* RHYTHM_PATTERN_H */
