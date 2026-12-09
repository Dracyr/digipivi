/* SPDX-License-Identifier: GPL-2.0-or-later */
/* pv: pvbase's interface to the mods built on it (docs/plans/split.md):
 * pveuclid (the rhythm), pvturing (the register and its melody), pvpunch
 * (performance effects) and pvperform (scenes and macros), each optional. Everything goes through tables
 * pvbase declares (mod.json collections: an entry per contributing mod,
 * sorted by order, ending in 0), so a mod that is not installed is simply
 * not in them.
 *
 * The step fire is seq-events' (elekloader's mods/seq-events-dn1: its tables,
 * ev_fire_step ... ev_fire_locks, the step clocks sq_clock, sq_track_info,
 * sq_stored, sq_rearm; seq-events.h through digitone-mk1/seq.h); each audio
 * block's sound parameters (ev_render_params) and the key-LED frame
 * (ev_key_leds) are core-dn1's. pvbase adds, in the UI task:
 *   pv_sections   the SEQUENCER page's sections (struct pv_section), by key.
 *   pv_register   a shift register (pvturing): struct pv_register.
 *   pv_rhythm     a rhythm (pveuclid): struct pv_rhythm.
 */
#ifndef PV_H
#define PV_H

#include "base/defs.h"
#include "base/clock.h"
#include "base/reg.h"

/* core-dn1 (elekloader's SDK, on the include path): core's descriptors (struct
 * core_menu_item, core_projdata), its events and the firmware as exports the linker
 * resolves; seq-events' API */
#include "digitone-mk1/core3.h"
#include "digitone-mk1/seq.h"

/* core-dn1 5.4-pv1, our fork of 5.4 (docs/findings/menukey.md): the Mod Menu from a key
 * handler. The fork's core3.h has them; the SDK on our include path (upstream ec10b58) not. */
extern int32_t core_menu_show(int32_t track);   /* -> 1 opened at its root, 0 no entries */
extern int32_t core_menu_shown(void);           /* -> 1 while it (or a submenu) is open */

/* A weak import (mod.json "weak") that no mod provides resolves to core's core_zero
 * (elekloader's docs/FORMAT.md). gcc takes two declared symbols for two addresses and
 * folds the compare, even for weak ones: the asm hides where sym points. */
extern const unsigned char core_zero[];
static inline int pv_have(const void *sym)
{
    __asm__("" : "+r"(sym));
    return sym != (const void *)core_zero;
}
#define PV_HAVE(sym) pv_have((const void *)(sym))

#define PV_TRACKS SQ_TRACKS             /* synth 0-3, MIDI 4-7 */
#define PV_SYNTH SQ_AUDIO
#define PV_VOICES 8
#define PV_SLOTS CORE_PARAMS_VOICE      /* a voice's parameter words (ev_render_params) */
#define PV_FX_RECORD CORE_PARAMS_FX     /* the global FX's */

/* seq-events' step clocks as the engines read them (clock.h: the same layout) */
typedef char pv_clock_layout[sizeof(struct live_clock) == sizeof(struct sq_clock) ? 1 : -1];
#define PV_CLOCKS ((const struct live_clock *)sq_clock)

static inline int pv_playing(void)
{
    return fw_transport == 1;
}

static inline int pv_stopped(void)      /* STOP (a pause is neither: 2, the playheads kept) */
{
    return fw_transport == 0;
}

static inline int pv_track(void)        /* the active synth track, 0..3 */
{
    int t = fw_active_track;
    return (t >= 0 && t < 4) ? t : 0;
}

/* stock's views (1.44): the key dispatcher's view list, its sentinel's nodes {prev, next, view} */
#define PV_VIEW_LIST 0x41a0a7f4u
#define PV_SOUND_VT  0x401a6a04u        /* SoundSetupMenuView's vtable, at a node's view - 0x38 */
#define PV_VIEWS_MAX 8u                 /* the list held 1-2 views in every state probed; room */

/* -> 1 while stock's SOUND menu (FUNC+TRIG) is in the view list (a submenu or FUNC's own
 * view may be above it): the walk stops at the sentinel, or at PV_VIEWS_MAX views (a list
 * we do not know: no) */
static inline int pv_sound_menu_up(void)
{
    const volatile unsigned *node = (const volatile unsigned *)PV_VIEW_LIST;
    unsigned i;
    for (i = 0; i < PV_VIEWS_MAX; i++) {
        node = (const volatile unsigned *)node[1];
        if ((unsigned)node == PV_VIEW_LIST)
            return 0;
        if (*(const volatile unsigned *)(node[2] - 0x38) == PV_SOUND_VT)
            return 1;
    }
    return 0;
}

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

#define PV_ENC_STEP 4                   /* raw encoder counts per continuous step */
#define PV_ENC_DISCRETE 16              /* raw counts per discrete/enum step (matches stock) */

/* kind, param, mult, when: the section's own; step: counts/step (0: default) */
struct pv_slot {
    const char *name;
    unsigned char kind, param, mult, fmt, when, ntext, step;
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
    /* optional: the popup's value for a PV_F_TEXT slot, longer than its cell's text; 0: that */
    const char *(*value)(const struct pv_slot *b, int v);
    unsigned char per_step;             /* redraw at every step played */
    unsigned char page;                 /* its page key: 0 TRIG .. 5 LFO */
};
extern const struct pv_section *const pv_sections[];

void seqpage_open(int section);         /* page key 0..5; not installed: the first installed */
void seqpage_close(void);
int seqpage_is_open(void);
extern int pv_func_held;                /* FUNC is down */
extern const char *const pv_pc[12];     /* pitch-class names */
void pv_redraw(void);

typedef void (*fillrect_t)(void *bmp, int x0, int y0, int x1, int y1, int colour);
typedef void (*textf_t)(void *bmp, const void *font, int x, int y, int maxlen, const char *fmt, ...);
#define TEXTBOX  fw_textbox             /* (bmp, font, x, y, align 0 left / 1 centre / 2 right, deco,
                                         * template, fmt, ...): clears a box as wide as template (or a
                                         * default) and draws aligned text */
#define FILLRECT fw_fillrect
#define TEXTF    fw_textf
#define FONT5    ((const void *)fw_font5)

#endif /* PV_H */
