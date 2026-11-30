/* SPDX-License-Identifier: GPL-2.0-or-later */
/* sreg: see sreg.h. tools/test_live.py checks it (with live.c) against
 * tools/live_ref.py. */
#include "turing/lookahead.h"

/* Field by field: a struct assignment would compile to memcpy, and a mod has no C library. */
static void sr_copy(struct gen_sr *d, const struct gen_sr *s)
{
    d->bits = s->bits;
    d->seed = s->seed;
    d->length = s->length;
    d->prob = s->prob;
}

static void pc_copy(struct pitch_contour *d, const struct pitch_contour *s)
{
    d->pitch = s->pitch;
    d->cycle = s->cycle;
}

void sreg_reset(struct sreg_track *r, int srlen, unsigned seed)
{
    int i;
    gen_sr_init(&r->sr_now, srlen, seed);
    pitch_contour_reset(&r->pc_now);
    r->prob = GEN_ONE;
    r->pitch = 0;
    r->anchor = 1;
    r->write0 = 0;
    r->now = -1;
    r->seen = 0;
    r->len = 16;
    r->dirty = 1;
    for (i = 0; i < GEN_MAX_STEPS; i++) {
        r->bits[0][i] = r->bits[1][i] = 0;
        r->notes[0][i] = r->notes[1][i] = 0;
    }
}

/* A loop's start: the contour back to the root every r->anchor loops,
 * counted whether pitch is on or not (turned on, it keeps the pattern's phase). */
static void anchor(const struct sreg_track *r, struct pitch_contour *c)
{
    if (r->anchor <= 0)
        return;
    if (c->cycle >= r->anchor || c->cycle < 0)
        c->cycle = 0;                   /* the period shortened under the count: anchor now */
    if (c->cycle == 0)
        c->pitch = (short)pitch_home(&r->pq);
    c->cycle++;
}

/* Step i of a loop: the anchor (at its start), a tick at the probability,
 * the write switch, the contour (pitch on). -> the step's note (note set
 * and pitch on), or -1. Catching up needs the state only, not the note. */
static int run_step(const struct sreg_track *r, struct gen_sr *s, struct pitch_contour *c, int i, int note)
{
    int x;
    s->prob = r->prob;
    if (i == 0)
        anchor(r, c);
    gen_sr_tick(s);                     /* as pitch_step, with the write switch between */
    if (r->write0)
        s->bits &= ~1u;                 /* the new bit, at the head, written 0 */
    if (!r->pitch)
        return -1;
    if (r->pq.mode == PITCH_INTERVALS)
        pitch_contour_tick(&r->pq, c, s->bits);
    if (!note)
        return -1;
    x = pitch_note(&r->pq, s->bits, s->length, c);
    return x < 0 ? 0 : x > 127 ? 127 : x;
}

void sreg_catch_up(struct sreg_track *r, const struct live_clock *ck)
{
    unsigned par = ck->parity & 1, last = ck->last;
    int i;
    if (last == CLOCK_NONE)
        return;
    if (par != r->seen) {               /* a wrap: finish our loop */
        for (i = r->now + 1; i < r->len; i++)
            run_step(r, &r->sr_now, &r->pc_now, i, 0);
        r->now = -1;
        r->seen = par;
        r->dirty = 1;                   /* the next loop's buffer is to build */
    }
    if (last >= (unsigned)r->len)
        last = (unsigned)r->len - 1;
    for (i = r->now + 1; i <= (int)last; i++) {
        if (i == 0) {
            sr_copy(&r->sr_start, &r->sr_now);
            pc_copy(&r->pc_start, &r->pc_now);
        }
        run_step(r, &r->sr_now, &r->pc_now, i, 0);
    }
    if ((int)last > r->now)
        r->now = (int)last;
}

void sreg_touch(struct sreg_track *r, const struct live_clock *ck)
{
    sreg_catch_up(r, ck);               /* the steps played keep the old values */
    r->dirty = 1;
}

void sreg_restart(struct sreg_track *r, int srlen, unsigned seed)
{
    gen_sr_init(&r->sr_now, srlen, seed);
    sr_copy(&r->sr_start, &r->sr_now);  /* in step 0, a restart's rerun keeps it */
    r->dirty = 1;
}

/* From the register as of now: the rest of the loop playing (buffer par;
 * the steps played keep their entries) and the next loop (par ^ 1). */
static void rebuild(struct sreg_track *r, unsigned par)
{
    struct gen_sr s;
    struct pitch_contour c;
    unsigned *bc = par ? r->bits[1] : r->bits[0], *bn = par ? r->bits[0] : r->bits[1];
    unsigned char *nc = par ? r->notes[1] : r->notes[0], *nn = par ? r->notes[0] : r->notes[1];
    int len = r->len, from = r->now + 1, i, x;
    sr_copy(&s, &r->sr_now);
    pc_copy(&c, &r->pc_now);
    for (i = from; i < len; i++) {
        x = run_step(r, &s, &c, i, 1);
        bc[i] = s.bits;
        if (x >= 0)
            nc[i] = (unsigned char)x;
    }
    for (i = 0; i < len; i++) {
        x = run_step(r, &s, &c, i, 1);
        bn[i] = s.bits;
        if (x >= 0)
            nn[i] = (unsigned char)x;
    }
    r->gen++;
}

void sreg_restart_pattern(struct sreg_track *r, const struct live_clock *ck)
{
    sreg_catch_up(r, ck);
    if (r->now == 0) {                  /* step 0 ran: run it again, anchored */
        sr_copy(&r->sr_now, &r->sr_start);
        pc_copy(&r->pc_now, &r->pc_start);
        r->now = -1;
    }
    r->pc_now.cycle = 0;
    rebuild(r, r->seen);                /* step 0's entry too */
    r->dirty = 1;                       /* re-armed at the next tick */
}

int sreg_tick(struct sreg_track *r, const struct live_clock *ck, int len)
{
    if (len != r->len) {
        r->len = len;
        r->dirty = 1;
    }
    sreg_catch_up(r, ck);
    if (!r->dirty)
        return 0;
    rebuild(r, r->seen);                /* the parity catch_up acted on, not a newer one */
    r->dirty = 0;
    return 1;
}
