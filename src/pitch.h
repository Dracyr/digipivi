/* SPDX-License-Identifier: GPL-2.0-or-later */
/* pitch: PV's pv.wtf shift-register pitch generator (SR.getPitch and its quantizer), in
 * integers. No C library, no floating point, no struct assignment, so it runs on the host
 * (tools/test_pitch.py) and on the ColdFire. Reference: tools/pitch_ref.py; ground truth:
 * tests/pvwtf_pitch_vectors.json (PV's JS run in node). Notes: docs/findings/pitch.md.
 *
 * The register is a struct gen_sr (gen.h): bits bit 0 = newest. Per sequencer step, as
 * pv.wtf's scheduleNote: at a loop start pitch_contour_cycle, then gen_sr_tick, then
 * pitch_contour_tick (intervals mode), then pitch_note is the note that step plays if it
 * has a hit. The contour moves on every step, hit or not. pitch_step does the last three. */
#ifndef PITCH_H
#define PITCH_H

#include "gen.h"

enum pitch_scale {      /* pv.wtf SCALE_KEYS; modes come from modal */
    PITCH_CHROMATIC, PITCH_MAJOR, PITCH_HARMONIC_MIN, PITCH_MELODIC_MIN,
    PITCH_PENTATONIC, PITCH_BLUES, PITCH_WHOLE_TONE, PITCH_DIMINISHED, PITCH_NSCALES,
    PITCH_MASK = PITCH_NSCALES  /* the scale in kmask (leuclid: the Digitone keyboard's) */
};
enum pitch_mode { PITCH_ABSOLUTE, PITCH_INTERVALS };
enum pitch_window { PITCH_WRAP, PITCH_FOLD, PITCH_CLAMP };

#define PITCH_GRID 17       /* delta, rho: index 0..16 = (index - 8) / 8, i.e. -1..+1 */
#define PITCH_CENTRE 8      /* delta / rho 0 */
#define PITCH_IBITS 6       /* the register's low bits that pick an interval: 64 rungs (pv.wtf's sequencer) */
#define PITCH_MAX_RANGE 120

/* A track's quantizer and pitch settings (pv.wtf: state.quantizer + the pitch part of state.sr). */
struct pitch_cfg {
    signed char scale;      /* enum pitch_scale */
    signed char root;       /* 0..11, semitones added */
    signed char base;       /* MIDI base note (pv.wtf: 24, 36, 48, 60, 72) */
    signed char modal;      /* modal shift: rotate the scale (any value, mod scale size) */
    signed char fifths;     /* circle of fifths, -6..6: + (fifths * 7) mod 12 semitones */
    signed char range;      /* semitones, 1..120 (pv.wtf: 1..4 octaves) */
    signed char mode;       /* enum pitch_mode */
    signed char delta;      /* intervals: 0..16, walk (small steps) <-> hop (big jumps) */
    signed char rho;        /* intervals: 0..16, fall <-> rise */
    signed char window;     /* intervals: enum pitch_window, at the range's edges */
    signed char anchor;     /* intervals: reset to degree 0 every N (0 never): loops in
                             * pitch_contour_cycle (pv.wtf, 0..12), steps in
                             * pitch_contour_anchor (pvturing's live register, 0..64) */
    signed char invert;     /* mutation delta: mirror the melody in the range */
    signed char stretch;    /* mutation delta, -7..7: degrees away from (+) / toward the centre */
    unsigned short kmask;   /* scale PITCH_MASK: bit i = semitone i above the root; 0 = chromatic */
};

/* The contour's state (intervals mode): pv.wtf sr.currentPitch, plus a counter for anchor. */
struct pitch_contour {
    short pitch;            /* scale degree within 0..pitch_degrees-1 */
    short cycle;            /* loops started since reset (pitch_contour_cycle), or steps since
                             * the last anchor (pitch_contour_anchor) */
};

/* Scale degrees in the range: floor(range * scale size / 12), at least 1. */
int pitch_degrees(const struct pitch_cfg *q);
/* The interval (-4..4) the low PITCH_IBITS of bits pick at grid point (delta, rho): pv.wtf
 * mapNumberToInterval(bitsToNormalized), defined symmetric (rho and -rho mirror rung for
 * rung; a rung on a boundary goes to the interval nearer 0). */
int pitch_interval(int delta, int rho, unsigned bits);

void pitch_contour_reset(struct pitch_contour *c);
/* Call at the start of each loop, before that step's tick: the anchor. */
void pitch_contour_cycle(const struct pitch_cfg *q, struct pitch_contour *c);
/* Or, in its place, before every step's tick: the anchor every q->anchor steps (pvturing:
 * a locked register of LEN L then repeats its melody every anchor steps when L divides it,
 * whatever the track's length; docs/findings/pitch.md). */
void pitch_contour_anchor(const struct pitch_cfg *q, struct pitch_contour *c);
/* Call after each register tick (intervals mode): move by the interval, then wrap/fold/clamp. */
void pitch_contour_tick(const struct pitch_cfg *q, struct pitch_contour *c, unsigned bits);

/* SR.getPitch: the MIDI note for the register as it stands (absolute: its low `length` bits;
 * intervals: the contour, c may be 0 in absolute mode). Not clamped: can leave 0..127
 * (e.g. base 72 + 4 octaves), as in pv.wtf. */
int pitch_note(const struct pitch_cfg *q, unsigned bits, int length, const struct pitch_contour *c);

/* One step: tick sr, move the contour, return pitch_note. */
int pitch_step(const struct pitch_cfg *q, struct gen_sr *sr, struct pitch_contour *c);

/* One loop of n steps from sr and c (both advanced to the next loop's start):
 * notes[i] = step i's note, clamped to 0..127. Step 0 starts the loop (pitch_contour_cycle). */
void pitch_loop(const struct pitch_cfg *q, struct gen_sr *sr, struct pitch_contour *c,
                int n, unsigned char *notes);

#endif /* PITCH_H */
