/* SPDX-License-Identifier: GPL-2.0-or-later */
/* sreg: one track's live shift register and its melody (0.9's rule: the
 * register ticks once per track step as the step plays, Turing-style; with
 * pitch on, the quantizer turns each tick into the step's note,
 * src/pitch.c). It looks ahead: for the rest of the loop playing and the
 * whole next one it keeps the register as each step plays (bits) and each
 * step's note, double-buffered by the clock's parity (clock.h), so the
 * step fire reads them at interrupt level and a rhythm part with source SR
 * reads its bit there too. A change applies from the next step: the steps
 * played keep theirs (catch up first, sreg_touch). No firmware calls. */
#ifndef SREG_H
#define SREG_H

#include "gen.h"
#include "pitch.h"
#include "clock.h"

struct sreg_track {
    struct pitch_cfg pq;            /* the quantizer */
    struct pitch_contour pc_now;    /* the contour as of step `now` */
    struct gen_sr sr_now;           /* the register as of step `now` (its tick done) */
    int prob;                       /* each tick: 0 invert .. 128 random .. 256 keep */
    int pitch;                      /* the owner's pitch mode (tur.h TP_PITCH), non-0: notes
                                     * computed (the contour moves) */
    unsigned char write0;           /* each tick writes 0 at the head (KILL; not saved) */
    int now;                        /* the step of the clock's loop sr_now is at; -1 before its first */
    unsigned seen;                  /* the clock parity last acted on */
    int len;                        /* the track length the buffers were built for */
    int dirty;                      /* rebuild both buffers at the next tick */
    unsigned gen;                   /* bumped on every rebuild */
    unsigned bits[2][GEN_MAX_STEPS];        /* [buffer][step]: the register as the step plays */
    unsigned char notes[2][GEN_MAX_STEPS];  /* [buffer][step]: the step's note (pitch on) */
};

/* A new register of srlen bits from seed, pitch off, PROB 256, contour
 * reset, empty buffers; the quantizer (pq) is the caller's to set. */
void sreg_reset(struct sreg_track *r, int srlen, unsigned seed);
/* UI task: bring sr_now/pc_now up to the step the clock saw last, with the
 * values in effect; a wrap finishes the loop first and marks a rebuild. */
void sreg_catch_up(struct sreg_track *r, const struct live_clock *ck);
/* UI task, before changing any setting: catch up, then mark a rebuild. */
void sreg_touch(struct sreg_track *r, const struct live_clock *ck);
/* A new register of srlen bits from seed, from now (LEN or SEED changed;
 * after sreg_touch). */
void sreg_restart(struct sreg_track *r, int srlen, unsigned seed);
/* UI task, ~30 Hz: catch up and rebuild what is stale. -> 1 if rebuilt. */
int sreg_tick(struct sreg_track *r, const struct live_clock *ck, int len);
/* Either thread: the register as step plays in buffer b (0/1). */
static inline unsigned sreg_bits(const struct sreg_track *r, unsigned b, int step)
{
    return (b & 1 ? r->bits[1] : r->bits[0])[step];
}
static inline int sreg_note(const struct sreg_track *r, unsigned b, int step)
{
    return (b & 1 ? r->notes[1] : r->notes[0])[step];
}

#endif /* SREG_H */
