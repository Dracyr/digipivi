/* SPDX-License-Identifier: GPL-2.0-or-later */
/* clock: see clock.h. */
#include "base/clock.h"

void clock_reset(struct live_clock *ck)
{
    ck->parity = 0;
    ck->last = CLOCK_NONE;
}

unsigned clock_step(struct live_clock *ck, int step, int len)
{
    unsigned par = ck->parity;
    if (ck->last != CLOCK_NONE && ((unsigned)step < ck->last || len == 1))
        ck->parity = par ^= 1;
    ck->last = (unsigned)step;
    return par;
}
