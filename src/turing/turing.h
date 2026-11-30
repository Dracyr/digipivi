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

#include "turing/shiftreg.h"
#include "turing/pitch.h"
#include "base/clock.h"
#include "turing/lookahead.h"

#define TUR_TRACKS 4                    /* the synth tracks (pv.h PV_SYNTH) */
#define TUR_DEFAULT_NOTE 60
#define TUR_KBD_SCALES 35
#define TUR_MASTER_MAX 1024             /* per-track mode's longest master length */
/* The project block, all of it changed: the length word, version and count, 7 settings on
 * each track (not PTCH), then PTCH per pattern; only the bytes used are saved. */
#define TUR_PD_SIZE 476
/* track parameters */
enum tur_param {
    TP_SR_LEN,   /* shift register length 1..32 */
    TP_SR_PROB,  /* 0 invert .. 128 random .. 256 lock (each tick, as it happens) */
    TP_SR_SEED,  /* -32768..32767 (an s16 in the save); setting it re-seeds. 0 = not
                  * taken yet: the register runs on seed 1 + track until tur_use takes
                  * one from the entropy source (tur_set_entropy) */
    TP_PITCH,    /* enum tur_pitch: the melody's mode and the trigs that play it */
    TP_P_RANGE,  /* semitones -120..120: up from the root, below it (< 0), 0 the root only */
    TP_P_DELTA,  /* WALK: 0..16, walk <-> hop (8 = even) */
    TP_P_RHO,    /* WALK: 0..16, fall <-> rise (8 = none) */
    TP_P_WINDOW, /* WALK: enum pitch_window */
    TP_COUNT
};

/* TP_PITCH: ABS, the register's bits are the note; WALK, they move it by an
 * interval (PITCH_INTERVALS), back to the root as the pattern restarts
 * (tur_tick). Which trigs play it: with a rhythm on the track (pv_rhythm)
 * the generated ones, a stored trig its own note; without one every trig;
 * the + modes every trig, rhythm or not (a stored trig keeps its locks). */
enum tur_pitch {
    TUR_PITCH_OFF,
    TUR_PITCH_ABS,
    TUR_PITCH_WALK,
    TUR_PITCH_ABS_ALL,
    TUR_PITCH_WALK_ALL,
    TUR_PITCH_COUNT
};

static inline int tur_pitch_all(int p)
{
    return p >= TUR_PITCH_ABS_ALL;
}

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
/* The melody's key: the octave from the track's NOTE (track_t + 0x3c0), the
 * scale and root from its keyboard's SCALE and ROOT (track_t + 0x3ce,
 * + 0x3cb; chromatic too). Only a change rebuilds: call them every tick. */
void tur_set_note(int t, int note);
void tur_set_kbd(int t, int scale, int root);
/* UI task. While on, each tick writes 0 as the register's new bit (KILL). */
void tur_set_write(int t, int on);
/* UI task, ~30 Hz: track_len[t] from the firmware (1..64); master: the
 * steps after which the pattern restarts, 0 never (per-track INF). WALK
 * anchors at a loop's start every ceil(master / length) loops (normal mode:
 * every loop), counted from the transport's start. Catches up and rebuilds
 * what is stale. -> a bit per track whose settings changed since the last
 * tick (the glue re-arms them while stopped). */
unsigned tur_tick(const int *track_len, int master);
/* UI task: the transport stopped (not paused): PLAY starts the pattern, so
 * its first loop anchors. */
void tur_stop(void);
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
