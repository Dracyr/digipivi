/* SPDX-License-Identifier: GPL-2.0-or-later */
/* perform: macros and scenes over the Digitone's sound parameters, applied
 * once per audio block to every voice's parameter words and the global FX
 * (pvperform on pvbase's ev_render_params, src/pv.h; docs/findings/perform.md).
 *
 * Macros: 8 knobs, each adding depth * value / 127 parameter units to up
 * to 4 destinations, clamped to each parameter's range. Scenes: 16 sets of
 * macro values, a value per macro or none. The base is the knobs as set; a
 * scene on B and the fader morph each macro from it to B's value (a macro
 * B does not set stays at its knob). A is a fade's way out of the last
 * scene: a DROP with a fade puts the scene it leaves on A, the fader goes
 * from A to B, and A is cleared at its end (the glue). The kit is never
 * written.
 *
 * No firmware calls: perform_apply (the audio interrupt) reads its
 * arguments and the list perform_compile built; everything else runs in the
 * UI task, the one writer of the settings. Host-tested by
 * tools/test_perform.py; tools/performcheck.py holds the emulator's blocks
 * to it. */
#ifndef PERFORM_H
#define PERFORM_H

#define PERFORM_SCENES 16
#define PERFORM_MACROS 8                /* knobs A-H */
#define PERFORM_DESTS 4                 /* destinations a macro (as the stock controller pages) */
#define PERFORM_TRACKS 4                /* the synth tracks */
#define PERFORM_FX 4                    /* the 'track' of the global FX parameters */
#define PERFORM_RECORDS 5               /* tracks 0-3, then the FX */
#define PERFORM_SLOTS 79                /* a voice's parameter words (src/pv.h PV_SLOTS) */
#define PERFORM_VOICES 8
#define PERFORM_FULL 4096               /* the fader's scale: 0..PERFORM_FULL */
#define PERFORM_KNOB_MAX 127

/* The layout is read by tools/performcheck.py: change both. */
struct perform_dest {
    unsigned char track;                /* 0-3, or PERFORM_FX */
    unsigned char slot1;                /* slot + 1; 0: empty */
    signed char depth;                  /* parameter units at the knob's top */
    unsigned char unused;
};

/* UI task: the settings */
extern struct perform_dest perform_dests[PERFORM_MACROS][PERFORM_DESTS];
extern unsigned char perform_scene[PERFORM_SCENES][PERFORM_MACROS];    /* 0..PERFORM_KNOB_MAX */
extern unsigned char perform_scene_set[PERFORM_SCENES];                 /* bit m: the scene sets macro m */
extern unsigned char perform_a1, perform_b1;            /* the scenes on A and B + 1; 0 none */
extern volatile int perform_fader;                      /* 0..PERFORM_FULL */
extern volatile unsigned char perform_knob[PERFORM_MACROS];     /* 0..PERFORM_KNOB_MAX: the base */
/* the parameters' ranges, [0] a voice's slots, [1] the FX record's (UI task,
 * from PARAMS, before the first compile: the interrupt reads them as it plans) */
extern short perform_low[2][PERFORM_SLOTS], perform_high[2][PERFORM_SLOTS];
/* the audio interrupt's: where the fader and the knobs have glided to */
extern int perform_glide;                               /* 0..PERFORM_FULL */
extern int perform_knob_glide[PERFORM_MACROS];          /* knob << 8 */

/* UI task. Every range 0..0x7f00, then perform_clear. */
void perform_init(void);
/* UI task: no scene, nothing routed, the knobs and fader at 0; the ranges
 * kept (a project load) */
void perform_clear(void);
/* scene 0..15, macro 0..7: its value 0..127, or -1 none */
void perform_scene_value(int scene, int macro, int value);
void perform_scene_clear(int scene);
/* -1: none */
void perform_assign(int a, int b);
/* macro m's destination d: slot -1 empties it */
void perform_dest_set(int m, int d, int track, int slot, int depth);
/* the list the interrupt reads, after any change but the fader and knobs */
void perform_compile(void);
extern unsigned short perform_used;     /* bit n: scene n sets a macro (as compiled; the LEDs) */

/* the audio interrupt, once per block: glide and plan -> bit r, record r
 * (0-3 the tracks, PERFORM_FX) has ops this block (0: nothing to write) */
unsigned perform_plan(void);
/* then the ops on the words (words and voice_track as src/pv.h's
 * ev_render_params); sounding: bit v, voice v can be heard from these words
 * (a voice not in it keeps the firmware's words; the FX record is always
 * written) */
void perform_write(short *words, const int *voice_track, unsigned sounding);
/* both (the host tests) */
void perform_apply(short *words, const int *voice_track, unsigned sounding);

#endif /* PERFORM_H */
