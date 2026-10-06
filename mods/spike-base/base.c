/* SPDX-License-Identifier: GPL-2.0-or-later */
/* spike-base: declares the table spk_tab (mod.json collections) and
 * contributes one entry (order 15); every UI tick it walks the table to its
 * zero entry and calls each entry. Exports spk_bump (a function) and
 * spk_ticks (data) for the other mod. Evidence in RAM, read by symbol. */
#include "spike.h"

extern const struct spk_entry *const spk_tab[];     /* the linker's table: pointers, then 0 */
extern char spk_tab_n[];                            /* its count, as the symbol's value */

unsigned spk_ticks, spk_walked, spk_count, spk_sum, spk_base_calls;
int spk_order[8];

int spk_bump(int v)
{
    spk_sum += v;
    return spk_sum;
}

static int base_fn(int i)
{
    (void)i;
    spk_base_calls++;
    return 0;
}

const struct spk_entry spk_base_entry = { 15, base_fn };

void spk_tick(void *ctrl)
{
    const struct spk_entry *const *e;
    int i = 0;
    (void)ctrl;
    spk_ticks++;
    for (e = spk_tab; *e && i < 8; e++, i++) {
        spk_order[i] = (*e)->id;
        (*e)->fn(i);
    }
    spk_walked = i;
    spk_count = (unsigned)spk_tab_n;
}
