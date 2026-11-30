/* SPDX-License-Identifier: GPL-2.0-or-later */
/* pv.wtf's loop over pitch.c, for tools/test_pitch.py only (pvturing runs its own: sreg.c). */
#include "turing/pitch.h"

#define ANCHOR_WRAP 27720   /* lcm(1..12): the loop counter wraps without moving the anchor */

void pitch_contour_cycle(const struct pitch_cfg *q, struct pitch_contour *c)
{
    if (q->anchor > 0 && c->cycle % q->anchor == 0)
        c->pitch = (short)pitch_home(q);
    c->cycle = c->cycle + 1 >= ANCHOR_WRAP ? 0 : c->cycle + 1;
}

int pitch_step(const struct pitch_cfg *q, struct gen_sr *sr, struct pitch_contour *c)
{
    gen_sr_tick(sr);
    if (q->mode == PITCH_INTERVALS)
        pitch_contour_tick(q, c, sr->bits);
    return pitch_note(q, sr->bits, sr->length, c);
}

void pitch_loop(const struct pitch_cfg *q, struct gen_sr *sr, struct pitch_contour *c,
                int n, unsigned char *notes)
{
    int i, x;
    if (n > 0)
        pitch_contour_cycle(q, c);
    for (i = 0; i < n; i++) {
        x = pitch_step(q, sr, c);
        notes[i] = (unsigned char)(x < 0 ? 0 : x > 127 ? 127 : x);
    }
}
