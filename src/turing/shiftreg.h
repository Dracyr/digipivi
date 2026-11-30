/* SPDX-License-Identifier: GPL-2.0-or-later */
/* shiftreg: Turing-style shift register (pv.wtf). bits bit 0 = newest.
 * prob 0..256: 256 lock (the out bit re-enters), 0 invert, 128 random.
 * Pure C: no C library, no floating point, no firmware calls. */
#ifndef TURING_SHIFTREG_H
#define TURING_SHIFTREG_H

#include "base/defs.h"

struct gen_sr {
    unsigned bits;      /* 32 bits of state */
    unsigned seed;      /* xorshift32 state, never 0 */
    int length;         /* 1..32 */
    int prob;           /* 0..256 */
};

void gen_sr_init(struct gen_sr *sr, int length, unsigned seed);
int gen_sr_tick(struct gen_sr *sr);               /* returns the new bit */

#endif /* TURING_SHIFTREG_H */
