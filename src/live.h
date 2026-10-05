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
#include "pitch.h"

#define LIVE_TRACKS 8

/* track parameters */
enum live_param {
    LP_ON,       /* 0/1: the track plays the generated pattern (with its trigs: LP_TRIG) */
    LP_LEN,      /* 0 = the track's length; else 1..64, repeated over the track.
                  * 0.8: not on the page and not loaded from saves (test presets only) */
    LP_MODE,     /* PARTS_LOCKED (0.8 default) / PARTS_BOOLEAN (0.7 and before) */
    LP_LISTEN,   /* boolean mode: the part heard, 0..3 */
    LP_DENS,     /* main density 0..256 */
    LP_CLU,      /* main clustering 0..256: start-cluster, 128 Euclid, end-cluster */
    LP_ROT,      /* main rotation, positive = later */
    LP_SR_LEN,   /* shift register length 1..32 */
    LP_SR_PROB,  /* 0 invert .. 128 random .. 256 lock (each tick, as it happens) */
    LP_SR_SEED,  /* -32768..32767 (an s16 in the save); setting it re-seeds. 0 = not
                  * set yet (the default): the register runs on 1 + t until the first
                  * LP_ON 1 takes a seed from live_entropy (live_set_entropy) */
    LP_PITCH,    /* enum live_pitch: which trigs play the register's pitch */
    LP_P_MODE,   /* PITCH_ABSOLUTE / PITCH_INTERVALS (contour) */
    LP_P_SCALE,  /* enum pitch_scale; PITCH_MASK (8, 0.8's default) = KBD: the track's
                  * keyboard scale (live_set_kbd) */
    LP_P_ROOT,   /* 0..11; 0.8: = the track's NOTE % 12 (live_set_note), not saved */
    LP_P_BASE,   /* MIDI base note; 0.8: = NOTE - root (an octave), not saved */
    LP_P_MODAL,  /* modal shift */
    LP_P_FIFTHS, /* circle of fifths -6..6: a transpose on top of the NOTE (page: FIFT) */
    LP_P_RANGE,  /* semitones 1..120 */
    LP_P_IBITS,  /* intervals: 1..6 bits pick the interval (0.8: fixed at 6, not on the page) */
    LP_P_DELTA,  /* intervals: 0..16, walk <-> hop (8 = even) */
    LP_P_RHO,    /* intervals: 0..16, fall <-> rise (8 = none) */
    LP_P_WINDOW, /* intervals: enum pitch_window */
    LP_P_ANCHOR, /* intervals: back to the centre every N loops, 0 never */
    LP_TRIG,     /* enum live_trig: how the generated pattern meets the stored note trigs */
    LP_COUNT
};

/* LP_TRIG: the gate's last stage, after parts, logic, LISTEN and the locks.
 * stored = the step word's note-trig bit (bit 0) as the gate reads it, so a
 * trig recorded while playing counts from its next read; gen = the
 * generated pattern's bit. The register ticks once per track step whatever
 * the mode. */
enum live_trig {
    LIVE_TRIG_REPL,     /* gen (0.6 and before: the stored trigs are replaced) */
    LIVE_TRIG_OR,       /* stored | gen */
    LIVE_TRIG_AND,      /* stored & gen */
    LIVE_TRIG_XOR,      /* stored ^ gen */
    LIVE_TRIG_COUNT
};

/* LP_PITCH (page: PTCH). The engine computes the same notes for TRIG and
 * REPL; the glue picks the trigs that play them (le.c le_notes_for). */
enum live_pitch {
    LIVE_PITCH_OFF,     /* generated trigs play the track's default note */
    LIVE_PITCH_TRIG,    /* generated trigs play the register's; stored trigs their own (0.8's 1) */
    LIVE_PITCH_REPL,    /* every trig that fires plays the register's (a stored trig keeps its locks) */
    LIVE_PITCH_COUNT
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
    LPP_SRC,     /* PARTS_SRC_*: Euclid, shift register, the track's trigs (boolean mode) */
    LPP_COUNT
};

/* Offsets ("kit slots", docs/findings/plocks.md): LIVE_KN per track, each
 * an offset added to one engine field (its target), in whole steps of that
 * target's unit (live_target_unit), except LP_LISTEN, where a value v > 0
 * means "hear part v" (1-4) and 0 or less means the page's part, so 0 is
 * still "no change". The Sound's parameter slot value applies
 * to the whole track, a p-lock on a step replaces it for that step's gate
 * only ("this step's gate": the step fires iff the pattern built with the
 * step's values has a hit there). 0 everywhere = no change. */
#define LIVE_KN 3
#define LIVE_NOLOCK (-128)
/* A target is a field in lepd.c's numbering: a live_param below LP_TRIG
 * (its own number), or LIVE_FIELD_PARTS + part * LPP_COUNT + a
 * live_part_param; LP_TRIG (0.7) is field LIVE_FIELD_TRIG, after the parts,
 * so 0.6's numbers (and saves) stay valid. Only the part model's fields can be
 * targets (they shape the mask): LP_DENS, LP_CLU, LP_ROT, LP_LISTEN, and
 * each part's LPP_DENS, LPP_LEN, LPP_CLU, LPP_ROT. Defaults (PV): DENS,
 * CLU, LISTEN. Part densities scale with the main density and part
 * clusterings add to the main one, so a DENS or CLU offset moves every part. */
#define LIVE_FIELD_PARTS 23                 /* = LP_TRIG: the live_params of 0.6 */
#define LIVE_FIELD_PART(part, param) (LIVE_FIELD_PARTS + (part) * LPP_COUNT + (param))
#define LIVE_FIELD_TRIG LIVE_FIELD_PART(PARTS_N, 0)    /* 55 */
#define LIVE_FIELDS (LIVE_FIELD_TRIG + 1)

struct live_track {
    int p[LP_COUNT];
    struct parts_cfg cfg;       /* the part model; its main values mirror p[] */
    struct pitch_cfg pq;        /* the pitch settings; mirror p[LP_P_*] */
    struct pitch_contour pc_now;            /* the contour as of step `now` */
    unsigned char notes[2][64]; /* [buffer][step]: the note a generated trig plays (LP_PITCH) */
    int len;                    /* the track length the masks were built for */
    struct gen_sr sr_now;       /* the live register as of step `now` (its tick done) */
    int now;                    /* the step of the gate's loop sr_now/pc_now are at; -1 = before
                                 * its first (live_tick catches up with the gate) */
    unsigned char write0;       /* live_set_write: each tick writes 0 at the head (not saved) */
    unsigned mask[2][2];        /* [buffer][word]: bit b of word w = step 32w+b */
    volatile unsigned parity;   /* gate: which buffer is playing; flips on a wrap */
    volatile unsigned last;     /* gate: the last step it saw (a wrap = a smaller step) */
    unsigned seen;              /* tick: the parity it last acted on */
    int dirty;                  /* tick: parameters changed, rebuild both buffers */
    short koff[LIVE_KN];        /* the kit's offsets (whole steps) */
    signed char lock[LIVE_KN][64];  /* per-step locks (whole steps), LIVE_NOLOCK = none */
    unsigned char target[LIVE_KN];  /* which field each offset moves */
    unsigned char nlocked;      /* steps with any lock (a shortcut for build) */
    gen_mask stored;            /* the track's stored note trigs (live_set_stored): source TRK */
    unsigned char note;         /* the track's NOTE (live_set_note) */
    signed char kscale;         /* its keyboard SCALE: -1 chromatic, 0..34 (live_set_kbd) */
    unsigned char kroot;        /* its keyboard ROOT, a MIDI note */
};

extern struct live_track live_tracks[LIVE_TRACKS];
/* Bumped by every live_init, live_set*, live_force (not by offsets/locks
 * or live_set_note): lets the glue skip work while nothing changed. */
extern unsigned live_gen;

/* The track's default note (the firmware's NOTE, track_t + 0x3c0) sets the
 * quantizer's root (note % 12) and base (note - root): generated notes
 * follow it from the next step (both buffers are rebuilt from the loop's
 * start, as a pitch knob turn). Only a change marks the track dirty, so the
 * glue may call it every tick. Engine default (live_init): note 60. */
void live_set_note(int t, int note);
/* The track's keyboard setup (Digitone KEYBOARD page, track_t + 0x3ce
 * SCALE, -1 = chromatic or 0..34 in the firmware's order, and + 0x3cb ROOT,
 * a MIDI note; docs/findings/seqpage08.md). With SCAL = KBD (PITCH_MASK)
 * the quantizer uses that scale, and its ROOT's pitch class as the root,
 * chromatic too (0.9; the octave stays the NOTE's). Our own scales (SCAL
 * 0-7) take the root from the NOTE. Only a change rebuilds. */
void live_set_kbd(int t, int scale, int root);
#define LIVE_KBD_SCALES 35
extern const unsigned short live_kbd_mask[LIVE_KBD_SCALES];   /* bit i = semitone i */
/* The track's stored note trigs, bit s = step s (the glue reads the step
 * words): parts with source PARTS_SRC_TRK play them. Only a change matters,
 * and only to a track where such a part plays (boolean mode), so the glue
 * may call it every tick. */
void live_set_stored(int t, gen_mask m);
/* UI task. While on, each tick of track t's register writes 0 as its new bit
 * (the bit entering at the head), as a Turing Machine's write switch: the
 * page holds it on while PROB's encoder is held. From the next step on, as
 * any change; not saved. */
void live_set_write(int t, int on);
/* UI task: the loop as the LEDs and VIEW show it: the steps to come as the
 * gate will play them, the steps played as the next loop will (so a change
 * shows on every step at once). */
gen_mask live_display_mask(int t);
/* UI task, for a freeze (the page's FUNC + EUCL off): the loop as
 * live_display_mask shows it (m) and the note each of its steps plays
 * (notes[64]: the register's with PTCH TRIG/REPL, else -1 = the track's
 * default), mixed the same way. -> the track length it was built for. */
int live_snapshot(int t, gen_mask *m, signed char *notes);
/* UI task, boolean mode: parts 1..LISTEN+1's own patterns (each after its
 * logic with the one before; the last is the one heard), mixed as
 * live_display_mask (the kit's offsets, not the locks). -> how many (0 in
 * locked mode). out: PARTS_N entries. */
int live_part_rows(int t, gen_mask *out);
/* UI task, for the page. The hits in the next loop: the whole loop built
 * with the values now (the loop playing keeps its steps played, so a change
 * mid-loop would show only in part there); and per part its length and
 * Euclid pulses (parts_counts) with the values now. */
int live_hits(int t);
void live_part_counts(int t, int *lens, int *pulses);
/* A free-running source for LP_SR_SEED (the glue: a hardware counter);
 * 0 = none (host tests): the seed then stays 0 and the register runs on
 * 1 + t. Read once per track, at its first LP_ON 1 with no seed; the seed
 * is v % 32767 + 1. */
void live_set_entropy(unsigned (*fn)(void));
#define LIVE_DEFAULT_NOTE 60

void live_init(void);
int live_get(int t, int param);
int live_set(int t, int param, int value);                 /* clamps; returns the value kept */
int live_get_part(int t, int part, int param);
int live_set_part(int t, int part, int param, int value);  /* clamps; returns the value kept */
/* Offsets (see LIVE_KN). Each returns the value kept and marks the track
 * dirty only when something changed, so the glue may call them every tick.
 * live_set_target: 0 when the field cannot be a target (nothing changes). */
int live_set_target(int t, int k, int field);
int live_target_unit(int field);                     /* engine units per offset step, 0 = not a target */
int live_set_offset(int t, int k, int v);            /* -127..127 */
int live_set_lock(int t, int k, int step, int v);    /* -127..127 or LIVE_NOLOCK */
/* A forced step within a part: 1 on, 0 off, -1 none. */
void live_force(int t, int part, int step, int state);
/* The register is live (0.9, Turing-style): it ticks once per track step as
 * the step plays, and a part with source SR plays its bit at a tap (the
 * part's rotation) at that moment; the melody reads it at the same tick.
 * Changes apply from the next step: the steps played keep what they played
 * (before a change the engine catches up with the gate, then builds the
 * rest of the loop and the next one from there).
 * UI task, ~30 Hz: track_len[t] from the firmware (1..64). Rebuilds what is
 * stale; returns a bit per track whose masks changed (the glue re-arms them
 * while stopped). */
unsigned live_tick(const int *track_len);
/* Interrupt level. The note a generated trig on this step plays, or -1 for
 * the track's default note (pitch off). Call after live_gate for the step. */
int live_note(int t, int step);
/* Either thread. The pattern of the loop the gate is playing (or, stopped,
 * will play next): bit s = step s. 0 for a bad track. Reads the parity once
 * and that buffer's two words, which only live_tick (UI task) rewrites, and
 * only the other buffer while this one plays. */
gen_mask live_current_mask(int t);
/* UI task. The register as of the step track t played last (sr) and that
 * step, 0..len-1; or -1 (stopped, off, or no step yet) with sr = the
 * register at the current loop's start. For the page's view. */
int live_view(int t, int playing, struct gen_sr *sr);
/* Either thread. The gate's last stage (LP_TRIG) for track t: gen and
 * stored are 0/1. The LEDs use it too, so they show what the gate plays. */
int live_combine(int t, int gen, int stored);
/* Interrupt level. Is track t gated? If so 1/0: does the step fire; else -1
 * (leave the stored trig alone). first = the first of the two reads of a step
 * (only it may flip the loop parity); stored = the step word as read now
 * (bit 0: a stored note trig; the rest is ignored). */
int live_gate(int t, int step, int first, unsigned stored);

#endif /* LIVE_H */
