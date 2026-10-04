/* SPDX-License-Identifier: GPL-2.0-or-later */
/* live-euclid: the parameter slots (plock.c, core-dn1 2.2). */
#ifndef PLOCK_H
#define PLOCK_H
/* The Sound parameter slots (0-78) the three ids edit: no synth-track
 * parameter uses them, the engine never reads them and every factory kit
 * holds 0 there (docs/findings/plocks.md). */
#define PLOCK_SLOT_A 26
#define PLOCK_SLOT_B 65
#define PLOCK_SLOT_C 0
extern const unsigned char plock_snd[];
void le_plock_tick(void);
#endif
