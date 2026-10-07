/* SPDX-License-Identifier: GPL-2.0-or-later */
/* euc: the rhythm engine (pveuclid; docs/plans/split.md). Each track is a
 * full pv.wtf sequencer (parts.c: main density and clustering, four parts,
 * locked or boolean) and the masks the step-fire gate reads. A loop is a
 * pure function of the settings, the stored trigs and, for a part with
 * source SR, the shift register's bits as each step plays (struct euc_reg,
 * pvturing's; silent without one). The register is the only thing that
 * changes from loop to loop: it keeps the loop playing and the next, by the
 * clock's parity (clock.h; pvbase's clock, read only here), and so do the
 * masks. No firmware calls.
 *
 * Threads: euc_set*, euc_force and euc_tick run in the UI task; euc_gate
 * runs at interrupt level from the step fire and reads one mask word, written
 * whole. A step's two gate reads are in one call of the step fire, so no
 * change lands between them. */
#ifndef EUC_H
#define EUC_H

#include "gen.h"
#include "parts.h"
#include "clock.h"

#define EUC_TRACKS 4                    /* the synth tracks (pv.h PV_SYNTH): the gate runs for these */

/* track parameters */
enum euc_param {
    EP_ON,       /* 0/1: the track plays the generated pattern in place of its stored trigs */
    EP_LEN,      /* always 0 (the track's length): kept for the saves' numbering */
    EP_MODE,     /* PARTS_LOCKED / PARTS_BOOLEAN */
    EP_LISTEN,   /* boolean mode: the part heard, 0..3 */
    EP_DENS,     /* main density 0..256 */
    EP_CLU,      /* main clustering 0..256: start-cluster, 128 Euclid, end-cluster */
    EP_ROT,      /* always 0 (rotation is each part's): kept for the saves' numbering */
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
    const unsigned *(*buf)(int t, unsigned b);      /* buffer b: the register as each step plays */
    int (*len)(int t);                              /* its length */
    unsigned (*builds)(int t);                      /* bumped on every rebuild */
    void (*use)(int t);                             /* the track switched on (a seed) */
    int (*pending)(int t);                          /* a rebuild is due (its buffers are stale) */
};

struct euc_track {
    int on;                     /* EP_ON */
    struct parts_cfg cfg;       /* the part model, EP_MODE..EP_CLU its main values */
    int len;                    /* the track length the masks were built for */
    int now;                    /* the step of the clock's loop the rhythm is at; -1 before its first */
    unsigned seen;              /* the clock parity now was counted in */
    int dirty;                  /* a setting changed: build the masks */
    unsigned mask[2][2];        /* [buffer][word]: bit b of word w = step 32w+b */
    gen_mask next_seen;         /* the next loop as last reported to the glue (re-arm) */
    gen_mask stored;            /* the track's stored note trigs (euc_set_stored): source TRK */
    unsigned reg_builds;        /* the register's builds as last seen */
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
