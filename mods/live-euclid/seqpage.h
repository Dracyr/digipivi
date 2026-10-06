/* SPDX-License-Identifier: GPL-2.0-or-later */
/* seqpage: a full-screen mod page, independent of how it is opened; its six
 * sections (TRIG..LFO) are descriptors (struct pv_section) the page frame
 * (seqpage.c) knows nothing else about. Split step 2 (docs/plans/split.md):
 * still one mod; the table becomes a cross-mod one in step 4. */
#ifndef SEQPAGE_H
#define SEQPAGE_H
void seqpage_open(int section);   /* section 0..5 (EUCLID..VIEW) */
void seqpage_close(void);
int seqpage_is_open(void);

/* ---- for sections ---------------------------------------------------- */

#define PV_SECTIONS 6
#define PV_KEY_FUNC 1
#define PV_KEY_YES  13
#define PV_KEY_NO   14
#define PV_SW_TICKS 30                  /* ~1 s of UI ticks: a switch's ON/OFF, an error */

/* a slot's value as drawn: the section's get() */
enum {
    PV_F_NUM,       /* %d */
    PV_F_SIGNED,    /* +%d above 0 */
    PV_F_TEXT,      /* text[v], clamped to ntext */
    PV_F_NOTE,      /* a MIDI note, Elektron's names: 60 = C5 */
    PV_F_SWITCH,    /* an on/off switch */
    PV_F_FRAC,      /* v >> 8 "/" v & 0xff */
    PV_F_CLUS       /* a slider 0..256, Euclid (128) at the middle */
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
    void (*title)(void *bmp);           /* the title in name's place */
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
};

extern const struct pv_section *const pv_sections[PV_SECTIONS];
extern int pv_func_held;                /* FUNC is down */
extern const char *const pv_pc[12];     /* pitch-class names */
int pv_track(void);                     /* the active synth track, 0..3 */
int pv_playing(void);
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
#endif
