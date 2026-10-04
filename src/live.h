/* SPDX-License-Identifier: GPL-2.0-or-later */
/* live: the live Euclid engine. Per track: parameters, the generator state,
 * and the masks the step-fire gate reads. No firmware calls in here, so it
 * runs on the host for tests; the mod glue (mods/live-euclid) supplies track
 * lengths and calls live_tick / live_gate.
 *
 * Threads: live_set_* and live_tick run in the UI task (ev_tick, ev_enc);
 * live_gate runs at interrupt level from the step fire. They share only
 * 32-bit words written whole: the mask words, and the gate's parity and last
 * step per track. */
#ifndef LIVE_H
#define LIVE_H

#include "gen.h"

#define LIVE_TRACKS 8

enum live_param {
    LP_ON,      /* 0/1: the track plays the generated pattern instead of its trigs */
    LP_K1,      /* pulses, generator 1: 0..len */
    LP_R1,      /* rotation, generator 1: +-(len-1), positive = later */
    LP_K2,      /* pulses, generator 2 */
    LP_R2,      /* rotation, generator 2 */
    LP_OP,      /* 0 OR, 1 XOR, 2 AND, 3 SUB (DN2's four), 4 NAND, 5 NOR */
    LP_TRO,     /* track rotation, applied after the operator */
    LP_LEN,     /* 0 = the track's length; else 1..64, repeated over the track */
    LP_CLU1,    /* clustering, 0..256: start-cluster, 128 Euclid, end-cluster */
    LP_CLU2,
    LP_SRC2,    /* generator 2's source: 0 Euclid, 1 shift register */
    LP_SR_LEN,  /* shift register length 1..32 */
    LP_SR_PROB, /* 0 invert .. 128 random .. 256 lock */
    LP_SR_SEED, /* any nonzero; setting it re-seeds */
    LP_COUNT
};

struct live_track {
    int p[LP_COUNT];
    int len;                    /* the length the masks were built for */
    struct gen_sr sr_cur;       /* the register as of the current loop's start */
    struct gen_sr sr_next;      /* ... and the next loop's */
    unsigned mask[2][2];        /* [buffer][word]: bit b of word w = step 32w+b */
    volatile unsigned parity;   /* gate: which buffer is playing; flips on a wrap */
    volatile unsigned last;     /* gate: the last step it saw (a wrap = a smaller step) */
    unsigned seen;              /* tick: the parity it last acted on */
    int dirty;                  /* tick: parameters changed, rebuild both buffers */
};

extern struct live_track live_tracks[LIVE_TRACKS];

void live_init(void);
int live_get(int t, int param);
/* Sets and clamps one parameter; returns the value kept. Marks the track dirty. */
int live_set(int t, int param, int value);
/* The pattern of one loop, n steps, for the given register state (pure). */
gen_mask live_pattern(const int *p, const struct gen_sr *sr, int n);
/* UI task, ~30 Hz: track_len[t] from the firmware (1..64). Rebuilds what is
 * stale; returns a bit per track whose masks changed (the glue re-arms them
 * while stopped). */
unsigned live_tick(const int *track_len);
/* Interrupt level. Is track t gated? If so, returns 1/0 for whether step
 * fires; else -1 (leave the stored trig alone). first = the first of the two
 * reads of a step (only it may flip the loop parity). */
int live_gate(int t, int step, int first);

#endif /* LIVE_H */
