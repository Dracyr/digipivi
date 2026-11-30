/* SPDX-License-Identifier: GPL-2.0-or-later */
/* punch: 16 performance effects as a fixed pipeline over what the step
 * fires read and play (pvpunch on pvbase's fire filters, src/pv.h;
 * docs/findings/punch.md). No firmware calls: the interrupt-level entry
 * points read their arguments and this file's state only, so the engine
 * also runs on the host (tools/test_punch.py). */
#ifndef PUNCH_H
#define PUNCH_H

#define PUNCH_TRACKS 8                  /* synth 0-3, MIDI 4-7 */
#define PUNCH_COUNT 16

/* the trig keys, in pipeline order: row = id / 4 */
enum {
    PUNCH_REPEAT, PUNCH_FRAGMENT, PUNCH_REVERSE, PUNCH_HALF,       /* position */
    PUNCH_GATE, PUNCH_THIN, PUNCH_THICKEN, PUNCH_COND,             /* density */
    PUNCH_OCT_UP, PUNCH_OCT_DOWN, PUNCH_CAMELOT, PUNCH_SCALE,      /* pitch */
    PUNCH_HARMONIZE, PUNCH_VRAMP, PUNCH_DUB, PUNCH_DEVICE          /* expression */
};
enum { PUNCH_ROW_POSITION, PUNCH_ROW_DENSITY, PUNCH_ROW_PITCH, PUNCH_ROW_EXPRESSION, PUNCH_ROWS };
#define PUNCH_ALL 0xffffu
#define PUNCH_BIT(e) (1u << (e))
#define PUNCH_ROW_BITS(r) (0xfu << (4 * (r)))

enum { PUNCH_Q_STEP, PUNCH_Q_BEAT, PUNCH_Q_BAR };

/* settings (UI task; punch_init's defaults). The layout is read by the
 * emulator tools (tools/punchcheck.py): change both. */
struct punch_conf {
    unsigned char tracks;           /* bit t: track t takes the effects (the glue: mask ^ held) */
    unsigned char quant;            /* PUNCH_Q_*: when held/latched changes take effect */
    unsigned char repeat_len;       /* steps */
    unsigned char thin_pct;
    unsigned short gate_pattern;    /* bit (real step mod 16) = the step plays */
    unsigned char thicken_pct;
    signed char harmonize;          /* semitones added as a second note */
    unsigned char dub_slot, dub_value;      /* a parameter slot and the value it is locked to */
    unsigned char dev_slot, dev_value;      /* (8.8: the high byte) */
};

extern struct punch_conf punch_conf;
extern volatile unsigned short punch_want;          /* UI: held | latched effects */
extern unsigned short punch_active[PUNCH_TRACKS];   /* punch_want on track t (if in tracks), quantized */

void punch_init(void);              /* UI task: the settings' defaults */
void punch_reset(void);             /* every track's state (host tests; the device starts at 0) */

/* Interrupt level, once per step fire, in this order:
 * punch_step(t, real step, track length) -> the step to read (position).
 * punch_word(t, word, first) -> the word with bits 0-1 as the density row
 *   decides; the two reads of a fire get the same answer.
 * punch_cond(t, outcome) -> the outcome (force conditions: 1).
 * punch_notes(t, the 8 notes, key root) -> 8 notes to play instead, or 0
 *   (pitch row, harmonize).
 * punch_velocity(t, velocity) -> velocity (velocity ramp).
 * punch_lock(t, slot, value or -1) -> the value the step locks slot to, or
 *   value (dub throw, device slot).
 * punch_stop: transport stopped: anchors, counters and active effects reset. */
int punch_step(int t, int real, int len);
unsigned punch_word(int t, unsigned word, int first);
int punch_cond(int t, int outcome);
const signed char *punch_notes(int t, const signed char *notes, int root);
/* 1: punch_notes would change track t's notes now (a pitch row or harmonize effect runs) */
int punch_notes_active(int t);
int punch_velocity(int t, int v);
int punch_lock(int t, int slot, int value);
void punch_stop(void);

/* evidence for tests */
extern unsigned punch_remaps, punch_skips, punch_forced, punch_thinned, punch_repitched;

#endif /* PUNCH_H */
