/* SPDX-License-Identifier: GPL-2.0-or-later */
/* parts: one track's pv.wtf sequencer (Rhythm.compute) on the DN2 rules.
 * A main density / clustering / rotation and four parts (offsets, rotation,
 * logic, invert, Euclid, shift-register or track-trig source, forced steps), in one of
 * two length modes:
 *   PARTS_LOCKED:  the parts split the pattern by weight, one after another;
 *   PARTS_BOOLEAN: every part spans the pattern, part i combines with part
 *                  i-1 by its logic, and the track plays part `listen`.
 * Units: densities and clusterings 1/256, part length weights 1/1280.
 * One difference from pv.wtf: in locked mode every enabled part gets at least
 * one step, so with fewer steps than enabled parts pv.wtf's pattern is longer
 * than the track. A Digitone track keeps its length: the parts past it do
 * not play.
 * Reference: tools/parts_ref.py (matches PV's own code on 4000 vectors). */
#ifndef PARTS_H
#define PARTS_H

#include "gen.h"

#define PARTS_N 4
#define PARTS_WONE 1280

enum { PARTS_LOCKED, PARTS_BOOLEAN };
/* a part's source (parts_part.sr); SR and TRK in boolean mode only */
enum { PARTS_SRC_EUC, PARTS_SRC_SR, PARTS_SRC_TRK, PARTS_SRC_COUNT };

struct parts_part {
    signed char enabled;    /* locked mode only; boolean uses all four */
    signed char logic;      /* enum gen_logic; boolean mode, parts 2-4 */
    signed char invert;
    signed char sr;         /* source, PARTS_SRC_*: Euclid (clustering morph), the shift register or
                             * the track's stored trigs (boolean mode) */
    short density;          /* offset -256..256 from the main density */
    short length;           /* weight offset -1280..1280 (locked mode) */
    short clustering;       /* offset -256..256 */
    short rotation;         /* added to the main rotation; positive = later */
    gen_mask force_on;      /* steps within the part */
    gen_mask force_off;
};

struct parts_cfg {
    signed char mode;
    signed char listen;     /* boolean mode: the part heard, 0..3 */
    short density;          /* 0..256 */
    short clustering;       /* 0..256; 128 = Euclid */
    short rotation;
    struct parts_part p[PARTS_N];
};

/* The lengths of the four parts for a pattern of n steps. */
void parts_lengths(const struct parts_cfg *c, int n, int *lens);
/* The pattern the track plays over n steps (1..64). sr[i] = the live shift
 * register's bits as step i plays (after its tick; 0.9: the mod's own rule,
 * not pv.wtf's loop snapshot), srlen its length: a part with source SR plays
 * bit (rotation mod srlen) of it at each step, the rotation picking the tap
 * (Turing-style) instead of shifting a pattern. sr may be 0 (no register:
 * SR parts are silent). trk = the track's stored note trigs (bit s = step
 * s). */
gen_mask parts_pattern(const struct parts_cfg *c, const unsigned *sr, int srlen, gen_mask trk, int n);
/* parts_pattern, and (rows not 0) each part's own pattern over n steps
 * (boolean mode: after its logic with the part before; locked: within its
 * own length): in boolean mode rows[listen] is the pattern. */
gen_mask parts_rows(const struct parts_cfg *c, const unsigned *sr, int srlen, gen_mask trk, int n, gen_mask *rows);
/* Boolean mode: part k's own bits over n steps before its logic, invert and
 * forced steps: its Euclid pattern or the stored trigs (trk), rotated; 0
 * for a part with source SR (the live register: the caller's). */
gen_mask parts_source(const struct parts_cfg *c, int k, gen_mask trk, int n);
/* Each part's length and Euclid pulses over n steps (the counts
 * parts_pattern uses before rotation, logic, invert and forced steps). */
void parts_counts(const struct parts_cfg *c, int n, int *lens, int *pulses);

#endif /* PARTS_H */
