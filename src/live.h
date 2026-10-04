/* SPDX-License-Identifier: GPL-2.0-or-later */
/* live: the live engine. Each track is a full pv.wtf sequencer (src/parts.c:
 * main density / clustering / rotation, four parts, locked or boolean) plus a
 * shift register, and the masks the step-fire gate reads. No firmware calls,
 * so it runs on the host for tests; the mod glue (mods/live-euclid) supplies
 * track lengths and calls live_tick / live_gate.
 *
 * Threads: live_set*, live_force and live_tick run in the UI task (ev_tick,
 * ev_key, ev_enc); live_gate runs at interrupt level from the step fire. They
 * share only 32-bit words written whole: the mask words, and the gate's
 * parity and last step per track. */
#ifndef LIVE_H
#define LIVE_H

#include "gen.h"
#include "parts.h"

#define LIVE_TRACKS 8

/* track parameters */
enum live_param {
    LP_ON,       /* 0/1: the track plays the generated pattern instead of its trigs */
    LP_LEN,      /* 0 = the track's length; else 1..64, repeated over the track */
    LP_MODE,     /* PARTS_LOCKED / PARTS_BOOLEAN */
    LP_LISTEN,   /* boolean mode: the part heard, 0..3 */
    LP_DENS,     /* main density 0..256 */
    LP_CLU,      /* main clustering 0..256: start-cluster, 128 Euclid, end-cluster */
    LP_ROT,      /* main rotation, positive = later */
    LP_SR_LEN,   /* shift register length 1..32 */
    LP_SR_PROB,  /* 0 invert .. 128 random .. 256 lock */
    LP_SR_SEED,  /* any nonzero; setting it re-seeds */
    LP_COUNT
};

/* part parameters (live_set_part) */
enum live_part_param {
    LPP_EN,      /* 0/1, locked mode */
    LPP_DENS,    /* density offset -256..256 */
    LPP_LEN,     /* length weight offset -1280..1280, locked mode */
    LPP_CLU,     /* clustering offset -256..256 */
    LPP_ROT,     /* rotation, added to the main */
    LPP_LOGIC,   /* enum gen_logic, boolean mode (parts 2-4) */
    LPP_INV,     /* 0/1 */
    LPP_SRC,     /* 0 Euclid, 1 shift register (boolean mode) */
    LPP_COUNT
};

struct live_track {
    int p[LP_COUNT];
    struct parts_cfg cfg;       /* the part model; its main values mirror p[] */
    int len;                    /* the track length the masks were built for */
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
int live_set(int t, int param, int value);                 /* clamps; returns the value kept */
int live_get_part(int t, int part, int param);
int live_set_part(int t, int part, int param, int value);  /* clamps; returns the value kept */
/* A forced step within a part: 1 on, 0 off, -1 none. */
void live_force(int t, int part, int step, int state);
/* UI task, ~30 Hz: track_len[t] from the firmware (1..64). Rebuilds what is
 * stale; returns a bit per track whose masks changed (the glue re-arms them
 * while stopped). */
unsigned live_tick(const int *track_len);
/* Interrupt level. Is track t gated? If so 1/0: does the step fire; else -1
 * (leave the stored trig alone). first = the first of the two reads of a step
 * (only it may flip the loop parity). */
int live_gate(int t, int step, int first);

#endif /* LIVE_H */
