/* SPDX-License-Identifier: GPL-2.0-or-later */
/* spike-sec: two entries in spike-base's table (orders 10 and 20, around
 * the base's 15); they call the base's exported function, read its exported
 * data, and read a weak import nobody provides (core_zero: 0). */
#include "spike.h"

extern int spk_bump(int v);             /* spike-base */
extern unsigned spk_ticks;              /* spike-base */
extern const unsigned spk_absent;       /* weak: provided by no mod */

unsigned sec_seen_ticks, sec_weak = 0xdead, sec_calls;
int sec_index[2];

static int sec_a(int i)
{
    sec_index[0] = i;
    sec_seen_ticks = spk_ticks;
    sec_weak = spk_absent;
    sec_calls++;
    return spk_bump(1);
}

static int sec_b(int i)
{
    sec_index[1] = i;
    return spk_bump(100);
}

const struct spk_entry spk_sec_a = { 10, sec_a };
const struct spk_entry spk_sec_b = { 20, sec_b };
