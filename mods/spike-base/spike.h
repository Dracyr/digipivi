/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Split step 3 spike (docs/plans/split.md): a table one mod declares and
 * others fill. An entry is a pointer to one of these. */
#ifndef SPIKE_H
#define SPIKE_H
struct spk_entry {
    int id;                             /* = its order, so the RAM shows the order */
    int (*fn)(int i);                   /* called with its index in the table */
};
#endif
