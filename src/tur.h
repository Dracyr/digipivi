/* SPDX-License-Identifier: GPL-2.0-or-later */
/* tur: the pitch engine (pvturing; docs/plans/split.md). Per track a live,
 * Turing-style shift register (sreg.c: it ticks once per track step as the
 * step plays) and its melody in the track's key (pitch.c). The step clock
 * is the caller's (clock.h; pvbase's), read only here. No firmware calls.
 *
 * Threads: tur_set*, tur_use and tur_tick run in the UI task; tur_note
 * reads a byte written whole and runs at interrupt level. */
#ifndef TUR_H
#define TUR_H

#include "gen.h"
#include "pitch.h"
#include "clock.h"
#include "sreg.h"

#define TUR_TRACKS 4                    /* the synth tracks (pv.h PV_SYNTH) */
#define TUR_DEFAULT_NOTE 60
#define TUR_KBD_SCALES 35
/* SCAL KBD with the keyboard chromatic (the factory project's): the keyboard's
 * minor pentatonic (PNMI) on its ROOT, so the default melody is in a key.
 * No semitones, so a random walk never lands a half step off the root or
 * another melody note, and its b3 and b7 sit under minor and dominant
 * harmony alike (docs/findings/pitch.md, "Defaults"). */
#define TUR_KBD_FALLBACK 7
#define TUR_ANCHOR_MAX 64               /* ANCH: steps, up to a 64-step pattern */
#define TUR_ANCHOR_DEFAULT 64
/* track parameters */
enum tur_param {
    TP_SR_LEN,   /* shift register length 1..32 */
    TP_SR_PROB,  /* 0 invert .. 128 random .. 256 lock (each tick, as it happens) */
    TP_SR_SEED,  /* -32768..32767 (an s16 in the save); setting it re-seeds. 0 = not
                  * taken yet: the register runs on seed 1 + track until tur_use takes
                  * one from the entropy source (tur_set_entropy) */
    TP_PITCH,    /* enum tur_pitch: which trigs play the register's note */
    TP_P_MODE,   /* PITCH_ABSOLUTE / PITCH_INTERVALS (contour; the page: ABS / WALK) */
    TP_P_SCALE,  /* enum pitch_scale; PITCH_MASK (8, the default) = KBD: the track's
                  * keyboard scale (tur_set_kbd), TUR_KBD_FALLBACK's when chromatic */
    TP_P_ROOT,   /* 0..11: from the track's NOTE or keyboard ROOT, not saved */
    TP_P_BASE,   /* MIDI base note: from the NOTE (an octave), not saved */
    TP_P_MODAL,  /* modal shift */
    TP_P_FIFTHS, /* circle of fifths -6..6: a transpose on top of the NOTE (page: FIFT) */
    TP_P_RANGE,  /* semitones 1..120 */
    TP_P_IBITS,  /* always 6 (PITCH_IBITS): the bits that pick an interval; kept for the saves' numbering */
    TP_P_DELTA,  /* intervals: 0..16, walk <-> hop (8 = even) */
    TP_P_RHO,    /* intervals: 0..16, fall <-> rise (8 = none) */
    TP_P_WINDOW, /* intervals: enum pitch_window */
    TP_P_ANCHOR, /* intervals: back to the centre every N steps, 0 never, 0..TUR_ANCHOR_MAX */
    TP_COUNT
};

/* TP_PITCH: the notes are computed for TRIG and REPL alike; the step fire
 * picks the trigs that play them. */
enum tur_pitch {
    TUR_PITCH_OFF,      /* no trig plays the register's note */
    TUR_PITCH_TRIG,     /* generated trigs (a rhythm's) play it; stored trigs their own */
    TUR_PITCH_REPL,     /* every trig that fires plays it (a stored trig keeps its locks) */
    TUR_PITCH_COUNT
};

struct tur_track {
    int seed;                   /* TP_SR_SEED, 0 none taken */
    struct sreg_track reg;      /* the register and its melody: the other settings */
    unsigned char note;         /* the track's NOTE (tur_set_note) */
    signed char kscale;         /* its keyboard SCALE: -1 chromatic, 0..34 (tur_set_kbd) */
    unsigned char kroot;        /* its keyboard ROOT, a MIDI note */
};

extern struct tur_track tur_tracks[TUR_TRACKS];
extern unsigned tur_gen;        /* bumped by every tur_init, tur_set (lets the glue skip work) */
/* The firmware's keyboard scales as masks (bit i = semitone i), in its order. */
extern const unsigned short tur_kbd_mask[TUR_KBD_SCALES];

/* clocks: TUR_TRACKS step clocks, the caller's (read only here). */
void tur_init(const struct live_clock *clocks);
/* A free-running source for TP_SR_SEED (the glue: a hardware counter); 0 =
 * none (host tests): the register then runs on 1 + t. */
void tur_set_entropy(unsigned (*fn)(void));
int tur_get(int t, int param);
int tur_set(int t, int param, int value);       /* clamps; returns the value kept */
/* The first use of a track's register (a rhythm switched on, PTCH on): one
 * seed from the entropy source if none was taken (once per track). */
void tur_use(int t);
/* The track's NOTE (track_t + 0x3c0) sets the quantizer's root and base;
 * with SCAL KBD the keyboard's SCALE and ROOT (track_t + 0x3ce, + 0x3cb)
 * set the scale and root. Only a change rebuilds: call them every tick. */
void tur_set_note(int t, int note);
void tur_set_kbd(int t, int scale, int root);
/* UI task. While on, each tick writes 0 as the register's new bit (KILL). */
void tur_set_write(int t, int on);
/* UI task, ~30 Hz: track_len[t] from the firmware (1..64). Catches up and
 * rebuilds what is stale. -> a bit per track whose settings changed since
 * the last tick (the glue re-arms them while stopped). */
unsigned tur_tick(const int *track_len);
/* UI task: catch track t up with its clock (before reading its state). */
void tur_catch_up(int t);
/* The register in buffer b (the clock's parity) as each of its steps plays
 * (GEN_MAX_STEPS words; 0 for no such track), a step's note there (-1: pitch
 * off; either thread), the register's length, and a counter bumped on every
 * rebuild (the buffers change only then, in tur_tick). */
const unsigned *tur_buf(int t, unsigned b);
int tur_note(int t, unsigned b, int step);
int tur_len(int t);
unsigned tur_builds(int t);

#endif /* TUR_H */
