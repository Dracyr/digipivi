/* SPDX-License-Identifier: GPL-2.0-or-later */
/* euc: the rhythm engine (pveuclid; docs/plans/split.md). Each track is a
 * full pv.wtf sequencer (parts.c: main density / clustering / rotation, four
 * parts, locked or boolean) and the masks the step-fire gate reads. The step
 * clock is the caller's (clock.h; pvbase's), read only here; a part with
 * source SR reads a shift register through struct euc_reg (pvturing's), or
 * is silent without one. No firmware calls.
 *
 * Threads: euc_set*, euc_force and euc_tick run in the UI task; euc_gate
 * runs at interrupt level from the step fire. They share only 32-bit words
 * written whole: the mask and row words, and the clock's parity and last. */
#ifndef EUC_H
#define EUC_H

#include "gen.h"
#include "parts.h"
#include "clock.h"

#define EUC_TRACKS 4                    /* the synth tracks (pv.h PV_SYNTH): the gate runs for these */

/* track parameters */
enum euc_param {
    EP_ON,       /* 0/1: the track plays the generated pattern in place of its stored trigs */
    EP_LEN,      /* 0 = the track's length; else 1..64, repeated over the track (not on the page) */
    EP_MODE,     /* PARTS_LOCKED / PARTS_BOOLEAN */
    EP_LISTEN,   /* boolean mode: the part heard, 0..3 */
    EP_DENS,     /* main density 0..256 */
    EP_CLU,      /* main clustering 0..256: start-cluster, 128 Euclid, end-cluster */
    EP_ROT,      /* main rotation, positive = later */
    EP_COUNT
};

/* part parameters (euc_set_part) */
enum euc_part_param {
    EPP_EN,      /* 0/1, locked mode */
    EPP_DENS,    /* density offset -256..256 */
    EPP_LEN,     /* length weight offset -1280..1280, locked mode */
    EPP_CLU,     /* clustering offset -256..256 */
    EPP_ROT,     /* rotation, added to the main */
    EPP_LOGIC,   /* enum gen_logic, boolean mode (parts 2-4) */
    EPP_INV,     /* 0/1 */
    EPP_SRC,     /* PARTS_SRC_*: Euclid, shift register, the track's trigs (boolean mode) */
    EPP_COUNT
};

/* A shift register (pvturing's tur.h through pvbase's table), or none. */
struct euc_reg {
    unsigned (*bits)(int t, unsigned b, int step);  /* as step plays in buffer b */
    int (*len)(int t);                              /* its length */
    unsigned (*builds)(int t);                      /* bumped on every rebuild */
    void (*use)(int t);                             /* the track switched on (a seed) */
    int (*pending)(int t);                          /* a rebuild is due (its buffers are stale) */
};

/* A live track: boolean, a part with source SR in the heard chain. The gate
 * evaluates its chain step by step from the parts' prebuilt rows and the
 * register's bit then (a register change rebuilds nothing here). */
struct euc_chain {
    unsigned char n;            /* parts in the heard chain; 0 = not live (the gate reads mask[]) */
    signed char src[PARTS_N], logic[PARTS_N];
    signed char invert[PARTS_N];
    short rot[PARTS_N];         /* SR parts: main + part rotation, the tap (mod the register length) */
    /* [part][word]: a part's own bits (Euclid or TRK, rotated) and its forced steps, over
     * the whole loop (a LEN pattern repeated); the same in both buffers */
    unsigned row[PARTS_N][2], fon[PARTS_N][2], foff[PARTS_N][2];
};

struct euc_track {
    int on;                     /* EP_ON */
    int loop;                   /* EP_LEN: 0 = the track's length */
    struct parts_cfg cfg;       /* the part model, EP_MODE..EP_ROT its main values */
    int len;                    /* the track length the masks were built for */
    int now;                    /* the step of the clock's loop the rhythm is at; -1 before its first */
    unsigned seen;              /* the clock parity the rhythm last acted on */
    int dirty;                  /* rhythm parameters changed: rebuild both buffers */
    unsigned mask[2][2];        /* [buffer][word]: bit b of word w = step 32w+b; a live track's
                                 * for the UI only (euc_tick builds it from the chain) */
    struct euc_chain chain;     /* live tracks (chain.n > 0) */
    gen_mask next_seen;         /* the next loop as last reported to the glue (re-arm) */
    gen_mask stored;            /* the track's stored note trigs (euc_set_stored): source TRK */
    unsigned reg_builds;        /* the register's builds as last seen */
    unsigned stale;             /* live: bit b, mask[b] is to evaluate (mask_of) */
};

extern struct euc_track euc_tracks[EUC_TRACKS];
extern unsigned euc_gen;                /* bumped by every euc_init, euc_set*, euc_force */
extern unsigned euc_builds;             /* rhythm rebuilds so far (tests, profiling) */

/* clocks: EUC_TRACKS step clocks, the caller's (read only here). */
void euc_init(const struct live_clock *clocks);
/* The register SR parts read, or 0 (none: they are silent). May change at any tick. */
void euc_set_reg(const struct euc_reg *reg);
int euc_get(int t, int param);
int euc_set(int t, int param, int value);                  /* clamps; returns the value kept */
int euc_get_part(int t, int part, int param);
int euc_set_part(int t, int part, int param, int value);   /* clamps; returns the value kept */
/* A forced step within a part: 1 on, 0 off, -1 none. */
void euc_force(int t, int part, int step, int state);
/* The track's stored note trigs, bit s = step s: parts with source TRK play
 * them. Only a change matters (call it every tick). */
void euc_set_stored(int t, gen_mask m);
/* UI task, ~30 Hz, after the register's tick: track_len[t] from the firmware
 * (1..64). Rebuilds what is stale. -> a bit per track whose next loop changed
 * (the glue re-arms them while stopped). */
unsigned euc_tick(const int *track_len);
/* UI task: catch track t up with its clock. */
void euc_catch_up(int t);
/* Interrupt level: does track t fire at step in buffer par (the clock's
 * parity, after the clock saw the step)? 0/1; -1 off (not the rhythm's). */
int euc_gate(int t, int step, unsigned par);
/* UI task: the loop as the LEDs and the page show it: the steps to come as the
 * gate will play them, the steps played as the next loop will. */
gen_mask euc_display_mask(int t);
/* UI task, for a freeze: as euc_display_mask, and per step the buffer it
 * was read from (bit s set: the next loop's); -> the track length. */
int euc_snapshot(int t, gen_mask *m, gen_mask *next);
/* UI task, boolean mode: parts 1..LISTEN+1's own patterns, mixed as
 * euc_display_mask. -> how many (0 in locked mode). out: PARTS_N entries. */
int euc_part_rows(int t, gen_mask *out);
/* UI task: the hits in the next loop (built with the values now); per part
 * its length and Euclid pulses with the values now. */
int euc_hits(int t);
void euc_part_counts(int t, int *lens, int *pulses);
/* UI task: density turned by steps Euclid pulses (one per detent, any
 * length): part k's offset (k >= 0) or the main density (k < 0, the pulses
 * summed over the Euclid parts in play), set to the middle of the range
 * giving the new count. -> the value set. */
int euc_dens_step(int t, int k, int steps);
/* UI task: part k's LEN weight turned by steps of its length, one step a detent
 * (locked mode), set to the middle of the range giving the new length. */
int euc_len_step(int t, int k, int steps);
/* What part k's DENS offset does: its pulses less those with no offset. */
int euc_part_pulse_diff(int t, int k);
/* The gate's step of track t's loop, or -1 (off, or not reached yet). */
int euc_now(int t);
/* The mask of the loop playing (tests). */
gen_mask euc_current_mask(int t);

#endif /* EUC_H */
