/* SPDX-License-Identifier: GPL-2.0-or-later */
/* parts: one track's pv.wtf sequencer (Rhythm.compute) on the DN2 rules.
 * A main density / clustering / rotation and four parts (offsets, rotation,
 * logic, invert, Euclid or shift-register source, forced steps), in one of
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

struct parts_part {
    signed char enabled;    /* locked mode only; boolean uses all four */
    signed char logic;      /* enum gen_logic; boolean mode, parts 2-4 */
    signed char invert;
    signed char sr;         /* source: 0 Euclid (clustering morph), 1 the shift register (boolean mode) */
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
/* The pattern the track plays over n steps (1..64). sr = the shift register's
 * pattern over n steps (gen_sr_pattern), used by parts whose source is it. */
gen_mask parts_pattern(const struct parts_cfg *c, gen_mask sr, int n);

#endif /* PARTS_H */
