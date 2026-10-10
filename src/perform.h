/* SPDX-License-Identifier: GPL-2.0-or-later */
/* perform: scenes and macros over the Digitone's sound parameters, applied
 * once per audio block to every voice's parameter words and the global FX
 * (pvperform on pvbase's ev_render_params, src/pv.h; docs/findings/perform.md).
 *
 * Scenes follow loeper's model (git.pv.wtf/pv/loeper), the Octatrack's
 * rule: 16 scenes share a pool of locks {scene, track, slot, mode, value};
 * a scene on side A, one on side B, and a fader between them. A parameter
 * plays interp(A's lock or the pattern's own value, B's lock or the
 * pattern's, fader, mode), so a lock on one side only fades to or from what
 * the pattern plays. Macros: 8 knobs, each adding depth * knob / 127
 * parameter units to up to 4 destinations, after the scenes. Values are
 * clamped to each parameter's range. The kit is never written.
 *
 * No firmware calls: perform_apply (the audio interrupt) reads its
 * arguments and the list perform_compile built; everything else runs in the
 * UI task, the one writer of the settings. Host-tested by
 * tools/test_perform.py; tools/performcheck.py holds the emulator's blocks
 * to it. */
#ifndef PERFORM_H
#define PERFORM_H

#define PERFORM_SCENES 16
#define PERFORM_LOCKS 32                /* the pool, shared by the scenes (as the Rytm's) */
#define PERFORM_MACROS 8                /* knobs A-H */
#define PERFORM_DESTS 4                 /* destinations a macro (as the stock controller pages) */
#define PERFORM_TRACKS 4                /* the synth tracks */
#define PERFORM_FX 4                    /* the 'track' of the global FX parameters */
#define PERFORM_RECORDS 5               /* tracks 0-3, then the FX */
#define PERFORM_SLOTS 79                /* a voice's parameter words (src/pv.h PV_SLOTS) */
#define PERFORM_VOICES 8
#define PERFORM_FULL 4096               /* the fader's scale: 0..PERFORM_FULL */
#define PERFORM_KNOB_MAX 127

/* What is kept is what the project saves (pvperform's block, 200 bytes:
 * the room core leaves after pveuclid's, pvturing's and pvpunch's): a lock
 * takes 4 bytes there, a destination 3, out of PERFORM_ROOM. A new one
 * that would not fit is refused, so whatever plays is saved. */
#define PERFORM_ROOM 188
#define PERFORM_LOCK_BYTES 4
#define PERFORM_DEST_BYTES 3

enum { PERFORM_LINEAR, PERFORM_START, PERFORM_MID, PERFORM_END };   /* loeper's, plus mid */

/* The layouts are read by tools/performcheck.py: change both. */
struct perform_lock {
    unsigned char scene1;               /* scene + 1; 0: a free entry */
    unsigned char track;                /* 0-3, or PERFORM_FX */
    unsigned char slot;                 /* 0..78 */
    unsigned char mode;                 /* PERFORM_LINEAR .. PERFORM_END */
    short value;                        /* 8.8, as the kit holds it */
};

struct perform_dest {
    unsigned char track;                /* 0-3, or PERFORM_FX */
    unsigned char slot1;                /* slot + 1; 0: empty */
    signed char depth;                  /* parameter units at the knob's top */
    unsigned char unused;
};

/* UI task: the settings */
extern struct perform_lock perform_locks[PERFORM_LOCKS];
extern struct perform_dest perform_dests[PERFORM_MACROS][PERFORM_DESTS];
extern unsigned char perform_a1, perform_b1;            /* the scenes on A and B + 1; 0 none */
extern volatile int perform_fader;                      /* 0..PERFORM_FULL */
extern volatile unsigned char perform_knob[PERFORM_MACROS];     /* 0..PERFORM_KNOB_MAX */
/* the parameters' ranges, [0] a voice's slots, [1] the FX record's (UI task,
 * from PARAMS, before the first compile: the interrupt reads them as it plans) */
extern short perform_low[2][PERFORM_SLOTS], perform_high[2][PERFORM_SLOTS];
/* the audio interrupt's: where the fader and the knobs have glided to */
extern int perform_glide;                               /* 0..PERFORM_FULL */
extern int perform_knob_glide[PERFORM_MACROS];          /* knob << 8 */

/* UI task. Every range 0..0x7f00, then perform_clear. */
void perform_init(void);
/* UI task: nothing locked, assigned or routed, the knobs and fader at 0;
 * the ranges kept (a project load) */
void perform_clear(void);
/* scene 0..15, track 0-3 or PERFORM_FX: set the lock (a new one takes
 * mode perform_default_mode). -> 0 when it does not fit (pool, room) */
int perform_lock_set(int scene, int track, int slot, int value);
void perform_lock_clear_scene(int scene);
int perform_lock_count(int scene);
/* the pool index of the lock, or -1 */
int perform_lock_find(int scene, int track, int slot);
/* the pool index of scene's k-th lock (pool order), or -1 */
int perform_lock_index(int scene, int k);
void perform_lock_mode(int index, int mode);
/* -1: none */
void perform_assign(int a, int b);
/* macro m's destination d: slot -1 empties it. -> 0 when a new one does
 * not fit (room) */
int perform_dest_set(int m, int d, int track, int slot, int depth);
/* bytes of PERFORM_ROOM the locks and destinations leave */
int perform_room(void);
/* the list the interrupt reads, after any change but the fader and knobs */
void perform_compile(void);
extern unsigned short perform_locked;   /* bit n: scene n holds a lock (as compiled; the LEDs) */
int perform_interp(int a, int b, int x, int mode);
int perform_default_mode(int track, int slot);

/* the audio interrupt, once per block: glide and plan -> bit r, record r
 * (0-3 the tracks, PERFORM_FX) has ops this block (0: nothing to write) */
unsigned perform_plan(void);
/* then the ops on the words (words and voice_track as src/pv.h's
 * pv_block_fn); sounding: bit v, voice v can be heard from these words (a
 * voice not in it keeps the firmware's words; the FX record is always
 * written) */
void perform_write(short *words, const int *voice_track, unsigned sounding);
/* both (the host tests) */
void perform_apply(short *words, const int *voice_track, unsigned sounding);

#endif /* PERFORM_H */
