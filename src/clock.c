/* SPDX-License-Identifier: GPL-2.0-or-later */
/* clock: see clock.h. */
#include "clock.h"

void clock_reset(struct live_clock *ck)
{
    ck->parity = 0;
    ck->last = CLOCK_NONE;
    ck->len = 16;
}

unsigned clock_step(struct live_clock *ck, int step)
{
    unsigned par = ck->parity;
    if (ck->last != CLOCK_NONE && ((unsigned)step < ck->last || ck->len == 1))
        ck->parity = par ^= 1;
    ck->last = (unsigned)step;
    return par;
}
