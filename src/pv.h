/* SPDX-License-Identifier: GPL-2.0-or-later */
/* pv: pvbase's interface to the mods built on it (docs/plans/split.md):
 * pveuclid (the rhythm), pvturing (the register and its melody), pvpunch
 * (performance effects) and pvperform (scenes and macros), each optional. Everything goes through tables
 * pvbase declares (mod.json collections: an entry per contributing mod,
 * sorted by order, ending in 0), so a mod that is not installed is simply
 * not in them.
 *
 * Decisions (interrupt level, synth tracks 0-3; the first answer decides):
 *   ev_step_gate  does a step fire? Handlers in order until one returns
 *                 other than -1.
 *   ev_step_note  the 8 notes a fired step plays: handlers in order until
 *                 one returns non-0; else a generated trig (fired with no
 *                 stored note trig) plays the track's NOTE.
 * Filters (interrupt level, every track: synth 0-3 and MIDI 4-7; each
 * handler gets what the one before it returned, the first what the stock
 * step and the decisions made):
 *   ev_fire_step  the step the fire reads (before anything reads it).
 *   ev_fire_word  the step word's bits 0-1 (note trig, lock trig) as fired.
 *   ev_fire_cond  a trig condition's or probability's outcome.
 *   ev_fire_notes the notes a fired note trig plays.
 *   ev_fire_vel   its velocity.
 *   ev_fire_locks parameter locks added to the step (synth tracks).
 * So a filter wraps the decisions: the rhythm and the register answer for
 * the step it reads, and it changes what they decided (docs/findings/punch.md).
 * Audio interrupt (once per audio block, ~1500 a second):
 *   ev_audio_block the block's sound parameter words, every voice and the
 *                 global FX, before the stock controllers and LFOs: each
 *                 handler in order changes what the one before it left
 *                 (pvperform; docs/findings/perform.md).
 * UI task:
 *   ev_key_leds   the key-LED frame, after the page's keys, before the views.
 *   pv_sections   the SEQUENCER page's sections (struct pv_section), by key.
 *   pv_register   a shift register (pvturing): struct pv_register.
 *   pv_rhythm     a rhythm (pveuclid): struct pv_rhythm.
 *
 * pvbase also keeps the step clocks (advanced at every step of every track,
 * by the real step, whatever is installed) and reads per track what the
 * firmware's pattern says (length, NOTE, keyboard, stored note trigs) when
 * asked: no copy, so a fire never sees an older pattern's key. */
#ifndef PV_H
#define PV_H

#include "gen.h"
#include "clock.h"
#include "euc.h"

#define PV_TRACKS 8                     /* clocks, lengths, filters; the decisions run for 0-3 */
#define PV_SYNTH 4

/* ---- the step decisions (interrupt level: lookups only, no firmware calls) ---- */

/* step: the step the fire reads (ev_fire_step's); word: its word as read
 * (bit 0: a stored note trig); first: the trig test's read (the clock has
 * just seen the real step), 0: the fire path's second read. -> -1 no
 * opinion, 0 the step does not fire, 1 it fires. */
typedef int (*pv_gate_fn)(int t, int step, int first, unsigned word);
/* word: as fired (bit 0 set); generated: it fires with no stored note trig;
 * trk: the track's track_t. -> 8 notes (0 = none after the first), or 0. */
typedef const signed char *(*pv_note_fn)(int t, int step, unsigned word, int generated,
                                         const unsigned char *trk);
extern const pv_gate_fn ev_step_gate[];
extern const pv_note_fn ev_step_note[];

/* ---- the fire filters (interrupt level: lookups only, no firmware calls) ---- */

/* step: the step to read so far (the first handler gets the real one,
 * pv_clocks[t].last); len: the track's length, 1..64. -> the step to read
 * (outside 0..len-1: step). */
typedef int (*pv_step_fn)(int t, int step, int len);
/* word: the step word, bits 0-1 as decided so far; first: as for
 * pv_gate_fn. -> the word: pvbase takes its bits 0-1. The two reads of a
 * step must get the same answer. */
typedef unsigned (*pv_word_fn)(int t, int step, int first, unsigned word);
/* pass: 1 the step's trig condition passed, 0 it failed, -1 a probability
 * not asked yet. -> 1 or 0, or -1: the probability decides. */
typedef int (*pv_cond_fn)(int t, int step, int pass);
/* notes: the 8 notes the step plays so far (byte 0 the note, -1 none;
 * bytes 1-7 not 0 add intervals to it: a chord); trk: the track's track_t.
 * -> the 8 notes: notes itself, or a buffer of the handler's own. */
typedef const signed char *(*pv_notes_fn)(int t, int step, const signed char *notes,
                                          const unsigned char *trk);
/* velocity 0..127 -> the velocity (clamped to 0..127) */
typedef int (*pv_vel_fn)(int t, int step, int velocity);
/* a parameter lock: the synth's parameter slot and its 8.8 value */
struct pv_lock { unsigned short slot; short value; };
#define PV_LOCKS 8                      /* added per step, by all handlers */
/* out: room free entries. -> the entries written (a later one wins a slot; one outside
 * 0..PV_SLOTS-1 is dropped) */
typedef int (*pv_locks_fn)(int t, int step, struct pv_lock *out, int room);
extern const pv_step_fn ev_fire_step[];
extern const pv_word_fn ev_fire_word[];
extern const pv_cond_fn ev_fire_cond[];
extern const pv_notes_fn ev_fire_notes[];
extern const pv_vel_fn ev_fire_vel[];
extern const pv_locks_fn ev_fire_locks[];

/* ---- the audio block (audio interrupt: lookups and arithmetic, no firmware calls) ---- */

#define PV_VOICES 8
#define PV_SLOTS 79                     /* a voice's parameter words (the synth's PARAMS slots) */
#define PV_FX_RECORD PV_VOICES          /* the global FX (chorus, delay, reverb, master): record 8 */
/* words: the block's parameter words (8.8 fixed point), voice v's slot s at
 * words[PV_SLOTS * v + s], the global FX's slot s at words[PV_SLOTS *
 * PV_FX_RECORD + s]. The firmware refills them from its smoothing every
 * block, so a change lasts one block and never accumulates; the kit is not
 * touched. voice_track[v]: the track voice v plays (0-3; else none). */
typedef void (*pv_block_fn)(short *words, const int *voice_track);
extern const pv_block_fn ev_audio_block[];

/* ---- the key LEDs (UI task) ---- */

/* mgr: the LedManager, before the stock views set theirs (the first setter wins) */
typedef void (*pv_leds_fn)(void *mgr);
extern const pv_leds_fn ev_key_leds[];

/* ---- the clock and the pattern (UI task; the clock also at interrupt level) ---- */

extern struct live_clock pv_clocks[PV_TRACKS];
/* the active pattern's track t (0..7), read when called: UI task or
 * interrupt level, a few loads. Fills at most size bytes of out (a mod built
 * against a shorter struct gets its fields). -> 0, or -1: no pattern yet (out
 * untouched). */
struct pv_track_info {
    int len;                            /* 1..64, as it plays now */
    int master;                         /* the steps after which the pattern restarts (normal
                                         * mode: the length), 0 never (per-track mode INF) */
    unsigned char note;                 /* NOTE (track_t + 0x3c0) */
    unsigned char root;                 /* keyboard ROOT (+0x3cb), a MIDI note */
    signed char scale;                  /* keyboard SCALE (+0x3ce): -1 chromatic, 0..34 */
    unsigned char pad;
};
int pv_track_info(int t, struct pv_track_info *out, unsigned size);
/* track t's stored note trigs, bit s = step s; 0 with no pattern. UI task:
 * a loop over the steps, not for a fire. */
gen_mask pv_stored(int t);
/* UI task: a mod's engine changed these tracks' next steps: while stopped,
 * the sequencer prepares the first step again (not on the first tick). */
void pv_rearm(unsigned tracks);
int pv_playing(void);
int pv_stopped(void);                   /* STOP (a pause is neither) */

/* ---- the register (a descriptor through a table) ---- */

struct pv_register {
    struct euc_reg reg;                 /* what the rhythm's SR parts read */
    int (*note)(int t, unsigned b, int step);   /* the step's note in buffer b, -1 pitch off */
    int (*pitch)(int t);                /* its PTCH mode (tur.h enum tur_pitch) */
    void (*baked)(int t);               /* UI task: track t's trigs now hold its melody (a
                                         * freeze): PTCH OFF, so the register leaves them */
};
extern const struct pv_register *const pv_register[];

/* ---- the rhythm (a descriptor through a table) ---- */

struct pv_rhythm {
    int (*on)(int t);                   /* either thread: it plays track t's trigs */
};
extern const struct pv_rhythm *const pv_rhythm[];

/* ---- the SEQUENCER page ---- */

#define PV_SECTIONS 6                   /* keys TRIG, SYN1, SYN2, FLTR, AMP, LFO */
#define PV_KEY_FUNC 1
#define PV_KEY_YES  13
#define PV_KEY_NO   14
#define PV_SW_TICKS 30                  /* ~1 s of UI ticks: a switch's ON/OFF, an error */
#define PV_POPUP_TICKS 120              /* ~4 s: the parameter popup, as stock's (0x400ae1dc) */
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
    PV_F_CLUS2,     /* PV_F_CLUS's slider, its knob at v & 0x1ff, a hollow mark at v >> 9:
                       a value played and the one it is offset from */
    PV_F_DRAWN      /* nothing, name nor value: the section's draw() fills the cell (one
                       widget over several); the popup shows v as full() says */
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
    /* The parameter popup: the slot turned last, in the title bar for
     * PV_POPUP_TICKS as stock shows a parameter ("Frequency=105.50"): its
     * full name, *n after it (1-4: " 2"; 0 none), "=", the value as *fmt
     * shows *v (PV_F_*; preset: b->fmt and get(b); PV_F_TEXT reads
     * b->text). -> the full name, or 0: no popup (the title stays). */
    const char *(*full)(const struct pv_slot *b, int *fmt, int *v, int *n);
    unsigned char per_step;             /* redraw at every step played */
    unsigned char page;                 /* its page key: 0 TRIG .. 5 LFO */
};
extern const struct pv_section *const pv_sections[];

void seqpage_open(int section);         /* page key 0..5; not installed: the first installed */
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
#define TEXTBOX  ((textbox_t)TEXTBOX_AT)

/* core-dn1 3.0 (elekloader's SDK, on the include path): core's descriptors (struct
 * core_menu_item, core_projdata) and the firmware's drawing as exports the linker resolves */
#include "digitone-mk1/core3.h"
#define FILLRECT fw_fillrect
#define TEXTF    fw_textf
#define FONT5    ((const void *)fw_font5)

#endif /* PV_H */
