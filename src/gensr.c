/* SPDX-License-Identifier: GPL-2.0-or-later */
/* gensr: the shift register of gen.h (gen_sr_*), apart from the rhythm
 * generators in gen.c so the rhythm and the register can be separate mods
 * (docs/plans/split.md). It mirrors tools/gen_ref.py line for line;
 * tools/test_gen.py checks the two against each other. */
#include "gen.h"

#define BIT(i) ((gen_mask)1 << (i))

/* ---- shift register ---- */

static unsigned xorshift32(unsigned s)
{
    s ^= s << 13;
    s ^= s >> 17;
    s ^= s << 5;
    return s;
}

static int rand8(struct gen_sr *sr)
{
    sr->seed = xorshift32(sr->seed);
    return (int)(sr->seed >> 24);
}

void gen_sr_init(struct gen_sr *sr, int length, unsigned seed)
{
    int i;
    sr->length = length < 1 ? 1 : length > 32 ? 32 : length;
    sr->seed = seed ? seed : 1;
    sr->bits = 0;
    for (i = 0; i < 32; i++) {
        sr->seed = xorshift32(sr->seed);
        sr->bits |= (sr->seed >> 31) << i;
    }
    sr->prob = GEN_ONE;
    sr->tick_index = 0;
}

int gen_sr_tick(struct gen_sr *sr)
{
    int out = (sr->bits >> (sr->length - 1)) & 1, nb, p = sr->prob;
    unsigned keep_mask;
    if (p >= GEN_ONE)
        nb = out;
    else if (p <= 0)
        nb = !out;
    else if (p * 2 > GEN_ONE)
        nb = rand8(sr) < (p - GEN_ONE / 2) * 2 ? out : rand8(sr) >> 7;
    else
        nb = rand8(sr) < GEN_ONE - p * 2 ? !out : rand8(sr) >> 7;
    /* shift bits 0..length-2 up one; bits at and above length keep their values */
    keep_mask = sr->length >= 32 ? 0 : ~0u << sr->length;
    sr->bits = (sr->bits & keep_mask) | ((sr->bits << 1) & ~keep_mask) | (unsigned)nb;
    sr->tick_index = sr->tick_index + 1 >= sr->length ? 0 : sr->tick_index + 1;
    return nb;
}

gen_mask gen_sr_pattern(const struct gen_sr *sr, int n)
{
    gen_mask m = 0;
    int i, j = sr->tick_index;
    for (i = 0; i < n && i < GEN_MAX_STEPS; i++) {
        if ((sr->bits >> j) & 1)
            m |= BIT(i);
        if (++j >= sr->length)
            j = 0;
    }
    return m;
}
