/* SPDX-License-Identifier: GPL-2.0-or-later */
/* gen: the live generator's pure functions. No C library, no floating point,
 * no firmware calls, so it runs on the host (tests) and on the ColdFire.
 *
 * A pattern of n steps (1..64) is a u64 mask, bit i = step i.
 * Fractions are 0..256 (256 = 1.0). Reference: tools/gen_ref.py (PV's pv.wtf
 * algorithms on the DN2 Euclid rule) and tools/euclid_ref.py (DN2). */
#ifndef GEN_H
#define GEN_H

typedef unsigned long long gen_mask;

#define GEN_MAX_STEPS 64

/* Steps 0..n-1 set (n 0..64), from 32-bit halves: gcc's ((gen_mask)1 << n) - 1
 * is a subq/subx pair on a known-zero low word, which Unicorn's ARM64 JIT
 * (digiemu on a Mac) dies on with SIGILL; tools/ucbug.py finds such code. */
static inline gen_mask gen_low(int n)
{
    unsigned lo = n >= 32 ? 0xffffffffu : n <= 0 ? 0u : (1u << n) - 1u;
    unsigned hi = n >= 64 ? 0xffffffffu : n <= 32 ? 0u : (1u << (n - 32)) - 1u;
    return (gen_mask)hi << 32 | lo;
}
#define GEN_ONE 256

/* DN2's rule: step i is on when (i*k) mod n < k. k is clamped to 0..n. */
gen_mask gen_euclid(int k, int n);
/* Positive r moves hits later (DN2); any r, wrapped mod n. */
gen_mask gen_rotate(gen_mask m, int n, int r);
/* DN2 keeps each rotation within +-(n-1). */
int gen_clamp_rot(int r, int n);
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
/* pv.wtf density 0..256 -> pulses over n steps (snaps below 1% and above 99%). */
int gen_pulses(int density, int n);

enum gen_logic { GEN_NONE, GEN_AND, GEN_OR, GEN_XOR, GEN_NAND, GEN_NOR, GEN_MASK };
/* GEN_MASK = prev and not cur (DN2's SUB). */
gen_mask gen_logic(gen_mask prev, gen_mask cur, int n, int op);

/* DN2's full generator: two generators combined, then track rotation
 * (op 0 OR, 1 XOR, 2 AND, 3 SUB, as DN2 numbers them). */
gen_mask gen_dn2(int n, int k1, int r1, int k2, int r2, int op, int tro);

/* Shift register (pv.wtf, Turing-style). bits bit 0 = newest.
 * prob 0..256: 256 lock (the out bit re-enters), 0 invert, 128 random. */
struct gen_sr {
    unsigned bits;      /* 32 bits of state */
    unsigned seed;      /* xorshift32 state, never 0 */
    int length;         /* 1..32 */
    int prob;           /* 0..256 */
    int tick_index;     /* compensates rotation in gen_sr_pattern */
};
void gen_sr_init(struct gen_sr *sr, int length, unsigned seed);
int gen_sr_tick(struct gen_sr *sr);               /* returns the new bit */
gen_mask gen_sr_pattern(const struct gen_sr *sr, int n);

#endif /* GEN_H */
