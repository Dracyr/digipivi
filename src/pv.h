/* SPDX-License-Identifier: GPL-2.0-or-later */
/* pv: pvbase's interface to the mods built on it (docs/plans/split.md):
 * pveuclid (the rhythm) and pvturing (the register and its melody), each
 * optional. Everything goes through tables pvbase declares (mod.json
 * collections: an entry per contributing mod, sorted by order, ending in 0),
 * so a mod that is not installed is simply not in them.
 *
 *   ev_step_gate  (interrupt level) does a synth track's step fire? Handlers
 *                 in order until one returns other than -1.
 *   ev_step_note  (interrupt level) the 8 notes a fired step plays: handlers
 *                 in order until one returns non-0; else a generated trig
 *                 (fired with no stored note trig) plays the track's NOTE.
 *   pv_sections   the SEQUENCER page's sections (struct pv_section), by key.
 *   pv_register   a shift register (pvturing): struct pv_register.
 *
 * pvbase also keeps the step clocks (advanced at every step of a synth
 * track, whatever is installed) and per track what the firmware's pattern
 * says (length, NOTE, keyboard, stored note trigs), read each UI tick. */
#ifndef PV_H
#define PV_H

#include "gen.h"
#include "clock.h"
#include "euc.h"

#define PV_TRACKS 8                     /* the clocks and lengths; the gate runs for 0-3 */
#define PV_SYNTH 4

/* ---- the step events (interrupt level: lookups only, no firmware calls) ---- */

/* word: the step's word as read (bit 0: a stored note trig); first: the
 * trig test's read (the clock has just seen the step), 0: the fire path's
 * second read. -> -1 no opinion, 0 the step does not fire, 1 it fires. */
typedef int (*pv_gate_fn)(int t, int step, int first, unsigned word);
/* word: as fired (bit 0 set); generated: it fires with no stored note trig;
 * trk: the track's track_t. -> 8 notes (0 = none after the first), or 0. */
typedef const signed char *(*pv_note_fn)(int t, int step, unsigned word, int generated,
                                         const unsigned char *trk);
extern const pv_gate_fn ev_step_gate[];
extern const pv_note_fn ev_step_note[];

/* ---- the clock and the pattern (UI task; the clock also at interrupt level) ---- */

extern struct live_clock pv_clocks[PV_TRACKS];
extern int pv_lens[PV_TRACKS];          /* each track's length, 1..64 */
extern unsigned char pv_note[PV_SYNTH]; /* NOTE (track_t + 0x3c0) */
extern signed char pv_kscale[PV_SYNTH]; /* keyboard SCALE (+0x3ce): -1 chromatic, 0..34 */
extern unsigned char pv_kroot[PV_SYNTH];/* keyboard ROOT (+0x3cb), a MIDI note */
extern gen_mask pv_stored[PV_SYNTH];    /* stored note trigs, bit s = step s */
extern int pv_ready;                    /* the above hold a pattern (this tick) */
/* UI task: a mod's engine changed these tracks' next steps: while stopped,
 * the sequencer prepares the first step again (not on the first tick). */
void pv_rearm(unsigned tracks);
int pv_playing(void);

/* ---- the register (a descriptor through a table) ---- */

struct pv_register {
    struct euc_reg reg;                 /* what the rhythm's SR parts read */
    int (*note)(int t, unsigned b, int step);   /* the step's note in buffer b, -1 pitch off */
    int (*pitch)(int t);                /* its PTCH mode (tur.h enum tur_pitch) */
};
extern const struct pv_register *const pv_register[];

/* ---- the SEQUENCER page ---- */

#define PV_SECTIONS 6                   /* keys TRIG, SYN1, SYN2, FLTR, AMP, LFO */
#define PV_KEY_FUNC 1
#define PV_KEY_YES  13
#define PV_KEY_NO   14
#define PV_SW_TICKS 30                  /* ~1 s of UI ticks: a switch's ON/OFF, an error */
#define PV_TITLE_X 72                   /* a title's centre (on the bar, x 16-127; y 57) */

/* a slot's value as drawn: the section's get() */
enum {
    PV_F_NUM,       /* %d */
    PV_F_SIGNED,    /* +%d above 0 */
    PV_F_TEXT,      /* text[v], clamped to ntext */
    PV_F_NOTE,      /* a MIDI note, Elektron's names: 60 = C5 */
    PV_F_SWITCH,    /* an on/off switch */
    PV_F_FRAC,      /* v >> 8 "/" v & 0xff */
    PV_F_CLUS,      /* a slider 0..256, Euclid (128) at the middle */
    PV_F_LEN,       /* a change and what it makes: v >> 8 (signed) "(" v & 0xff ")", +8(24) */
    PV_F_CLUS2      /* PV_F_CLUS's slider, its knob at v & 0x1ff, a hollow mark at v >> 9:
                       a value played and the one it is offset from */
};

/* kind, param, mult, when: the section's own */
struct pv_slot {
    const char *name;
    unsigned char kind, param, mult, fmt, when, ntext;
    const char *const *text;
};

struct pv_section {
    const char *name;                   /* the title */
    const struct pv_slot *slot;         /* 8 (A-H) */
    int rows;                           /* slot rows drawn: 0, 1 (A-D; the section draws below) or 2 */
    int (*get)(const struct pv_slot *b);            /* the value drawn */
    void (*add)(const struct pv_slot *b, int steps); /* a turn of steps detents */
    int (*applies)(const struct pv_slot *b);        /* 0: "-", and the knob does nothing */
    /* optional (0: none) */
    const char *(*label)(const struct pv_slot *b);  /* the name shown in b->name's place, or 0 */
    void (*title)(void *bmp);           /* the title in name's place: white text at y 57, centred on
                                         * PV_TITLE_X (the frame inverts the bar after it) */
    void (*draw)(void *bmp);            /* before the slots */
    int (*key)(int id, unsigned flags); /* first refusal on a key with the section shown: 1 taken */
    int (*turn)(int n);                 /* before encoder n's turn: 1 taken (the turn does nothing) */
    void (*push)(int i, int down, int func, int tap);   /* encoder i (0..7) pushed / let go (to the
                                         * section it was pushed on); func: FUNC held at the push;
                                         * tap: let go with no turn */
    void (*again)(void);                /* its key pressed with it shown */
    void (*close)(void);                /* the page closed */
    int (*tick)(int shown);             /* every UI tick, page open or not: 1 redraw */
    unsigned char per_step;             /* redraw at every step played */
    unsigned char page;                 /* its page key: 0 TRIG .. 5 LFO */
};
extern const struct pv_section *const pv_sections[];

void seqpage_open(int section);         /* page key 0..5; not installed: the first installed */
/* a Mod Menu entry (core-dn1 2.2 core_menu): each mod adds its own */
struct pv_menu_entry { const char *name; void (*open)(void *brain, void *ev, int track); };
void seqpage_close(void);
int seqpage_is_open(void);
extern int pv_func_held;                /* FUNC is down */
extern const char *const pv_pc[12];     /* pitch-class names */
int pv_track(void);                     /* the active synth track, 0..3 */
void pv_redraw(void);

typedef void (*fillrect_t)(void *bmp, int x0, int y0, int x1, int y1, int colour);
typedef void (*textf_t)(void *bmp, const void *font, int x, int y, int maxlen, const char *fmt, ...);
/* (bmp, font, x, y, align 0 left / 1 centre / 2 right, deco, template, fmt, ...):
 * clears a box as wide as template (or a default) and draws aligned text */
typedef void (*textbox_t)(void *bmp, const void *font, int x, int y, int align, int deco,
                          const char *tmpl, const char *fmt, ...);
#define FILLRECT ((fillrect_t)FILLRECT_AT)
#define TEXTF    ((textf_t)TEXTF_AT)
#define TEXTBOX  ((textbox_t)TEXTBOX_AT)
#define FONT5    ((const void *)FONT5_AT)

#endif /* PV_H */
