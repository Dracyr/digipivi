/* SPDX-License-Identifier: GPL-2.0-or-later */
/* seqpage: the SEQUENCER page, a full-screen page in "overlay mode". The page
 * knows nothing about how it is opened: adapters (sound.s, trigkey.c)
 * only call seqpage_open(). While open:
 *   ev_draw clears the composed frame and draws the whole page;
 *   ev_key takes every key but PLAY/STOP/RECORD and T1-T4: TRIG..LFO pick
 *     the section (FLTR again: the next PART), NO closes (and its release is taken too); a track key
 *     goes to the firmware, which selects the track: the page follows it
 *     (seqp_tick redraws on a change of the active track);
 *   ev_enc takes every encoder: the slot's engine value += steps * mult.
 * The stock view underneath (the SOUND menu) stays where it was.
 * Nothing is drawn and no redraw is forced before the first key event.
 * Addresses per OS come from mod.json cflags (FILLRECT_AT, TEXTF_AT,
 * TEXTBOX_AT, FONT5_AT). Slot names follow src/live.h (LP_*). */

#include "seqpage.h"
#include "live.h"

#ifndef ACTIVE_TRACK_AT
#error ACTIVE_TRACK_AT (s32 active track 0..7) comes from mod.json
#endif
/* the engine is part of the same mod (live.c) */
#define ENGINE 1

#define KEY_PLAY_ 11
#define KEY_STOP_ 12
#define KEY_REC_  10
#define KEY_NO_   14
#define KEY_TRIG_ 20
#define KEY_LFO_  25
#define KEY_T1_   42
#define KEY_T4_   45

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

static const char *const sec_name[6] = {
    "EUCLID", "SHIFT REG", "QUANTIZER", "PART", "MUTATE", "VIEW"
};
/* The page (leuclid 0.8, PV's layout; docs/findings/seqpage08.md), bound to
 * the live engine (src/live.h) of the active synth track. Every setting
 * appears once:
 *   EUCLID (TRIG):    ON DENS CLU ROT / TRIG MODE LSTN -
 *   SHIFT REG (SYN1): P.MODE LEN PROB DLTA / RHO WIN ANCH SEED
 *   QUANTIZER (SYN2): PTCH SCAL MODE RNGE / FIFT KEY KBD -
 *                     (SCAL: our 8 scales or KBD, the default: the track's
 *                     keyboard scale; KEY, KBD: read only, the key the
 *                     melody is in and the keyboard's scale)
 *   PART n (FLTR):    DENS LEN CLU ROT / INV LOGIC SRC EN (part n's own
 *                     values; FLTR again steps the part 1 > 2 > 3 > 4 > 1)
 * A value that does not apply in the track's MODE shows "-" and ignores
 * its knob: a part's LEN and EN (locked only), LOGIC (boolean, parts 2-4),
 * SRC and LSTN (boolean only). Part offsets show signed. RNGE is in octaves
 * (1-5 = 12-60 semitones). The octave is the track's NOTE (TRIG page), the
 * root the keyboard's ROOT (SCAL KBD with a keyboard scale) or the NOTE's;
 * FIFT a circle-of-fifths transpose on top; LEN (LP_LEN) is gone: the
 * track's length is used. Interval bits stay at 6.
 * MUTATE and VIEW: placeholders (the page's own 0..127). */
enum { S_LOCAL, S_MAIN, S_PART, S_RANGE, S_NONE, S_INFO };
enum { F_NUM, F_SIGNED, F_TEXT, F_PLUS1, F_NOTE, F_KBD };
enum { A_ANY, A_LOCKED, A_BOOLEAN, A_BOOL24 };
struct slot {
    const char *name;
    unsigned char kind, param, mult, fmt, when, ntext;
    const char *const *text;
};
static const char *const t_trig[] = { "REPL", "OR", "AND", "XOR" };     /* LP_TRIG */
static const char *const t_mode[] = { "LOCK", "BOOL" };                 /* PARTS_* */
static const char *const t_pmode[] = { "ABS", "INT" };                  /* PITCH_ABSOLUTE.. */
static const char *const t_win[] = { "WRAP", "FOLD", "CLMP" };          /* PITCH_WRAP.. */
static const char *const t_scale[] = { "CHRO", "MAJ", "HMIN", "MMIN", "PENT", "BLUE", "WHOL", "DIM", "KBD" };
/* the keyboard's scales, the firmware's own short names (DN_KB_SCALE_SHORT), [SCALE + 1] */
static const char *const t_kbd[LIVE_KBD_SCALES + 1] = {
    "CHRO", "ION", "DOR", "PHRY", "LYD", "MIXO", "AEOL", "LOCR", "PNMI", "PNMA", "MLMI", "HRMI",
    "WHTN", "BLUE", "COMB", "PERS", "IWAT", "INSN", "HIRJ", "PELG", "PHYD", "WHDI", "HWDI", "SPAN",
    "MAJL", "SPRL", "DOR2", "LYAU", "LYDO", "DBLH", "LY26", "ULTR", "HUNG", "ORIE", "IO25", "LO37"
};
static const char *const t_pc[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
static const char *const t_logic[] = { "NONE", "AND", "OR", "XOR", "NAND", "NOR", "MASK" };  /* gen_logic */
static const char *const t_src[] = { "EUC", "SR" };
#define TXT(t) F_TEXT, A_ANY, sizeof(t) / sizeof(t[0]), t
#define NONE_ { "-", S_NONE, 0, 0, F_NUM, A_ANY, 0, 0 }
static const struct slot bound[4][8] = {
    {{"ON", S_MAIN, LP_ON, 1, F_NUM, A_ANY, 0, 0},
     {"DENS", S_MAIN, LP_DENS, 8, F_NUM, A_ANY, 0, 0},
     {"CLU", S_MAIN, LP_CLU, 8, F_NUM, A_ANY, 0, 0},
     {"ROT", S_MAIN, LP_ROT, 1, F_NUM, A_ANY, 0, 0},
     {"TRIG", S_MAIN, LP_TRIG, 1, TXT(t_trig)},
     {"MODE", S_MAIN, LP_MODE, 1, TXT(t_mode)},
     {"LSTN", S_MAIN, LP_LISTEN, 1, F_PLUS1, A_BOOLEAN, 0, 0},
     NONE_},
    {{"P.MODE", S_MAIN, LP_P_MODE, 1, TXT(t_pmode)},
     {"LEN", S_MAIN, LP_SR_LEN, 1, F_NUM, A_ANY, 0, 0},
     {"PROB", S_MAIN, LP_SR_PROB, 8, F_NUM, A_ANY, 0, 0},
     {"DLTA", S_MAIN, LP_P_DELTA, 1, F_NUM, A_ANY, 0, 0},
     {"RHO", S_MAIN, LP_P_RHO, 1, F_NUM, A_ANY, 0, 0},
     {"WIN", S_MAIN, LP_P_WINDOW, 1, TXT(t_win)},
     {"ANCH", S_MAIN, LP_P_ANCHOR, 1, F_NUM, A_ANY, 0, 0},
     {"SEED", S_MAIN, LP_SR_SEED, 1, F_NUM, A_ANY, 0, 0}},
    {{"PTCH", S_MAIN, LP_PITCH, 1, F_NUM, A_ANY, 0, 0},
     {"SCAL", S_MAIN, LP_P_SCALE, 1, TXT(t_scale)},
     {"MODE", S_MAIN, LP_P_MODAL, 1, F_NUM, A_ANY, 0, 0},
     {"RNGE", S_RANGE, LP_P_RANGE, 1, F_NUM, A_ANY, 0, 0},
     {"FIFT", S_MAIN, LP_P_FIFTHS, 1, F_SIGNED, A_ANY, 0, 0},
     {"KEY", S_INFO, 0, 0, F_NOTE, A_ANY, 0, 0},      /* the key played: base + root + FIFT */
     {"KBD", S_INFO, 1, 0, F_KBD, A_ANY, 0, 0},       /* the keyboard's scale */
     NONE_},
    {{"DENS", S_PART, LPP_DENS, 8, F_SIGNED, A_ANY, 0, 0},
     {"LEN", S_PART, LPP_LEN, 64, F_SIGNED, A_LOCKED, 0, 0},
     {"CLU", S_PART, LPP_CLU, 8, F_SIGNED, A_ANY, 0, 0},
     {"ROT", S_PART, LPP_ROT, 1, F_SIGNED, A_ANY, 0, 0},
     {"INV", S_PART, LPP_INV, 1, F_NUM, A_ANY, 0, 0},
     {"LOGIC", S_PART, LPP_LOGIC, 1, F_TEXT, A_BOOL24, 7, t_logic},
     {"SRC", S_PART, LPP_SRC, 1, F_TEXT, A_BOOLEAN, 2, t_src},
     {"EN", S_PART, LPP_EN, 1, F_NUM, A_LOCKED, 0, 0}},
};
#define S_PARTS 3                       /* the PART section */
static const char *const slot_name[2][8] = {
    {"-", "-", "-", "-", "-", "-", "-", "-"},
    {"TRK", "-", "-", "-", "-", "-", "-", "-"},
};

static int open_, section, part, value[6][8], acc[8];   /* part: the PART sub-page, 0..3 */
static int swallow_no_release, keys_seen, dirty;
/* evidence counters, shown on the page's bottom row */
extern unsigned seqp_n_select;     /* item.s (menu adapters) */
unsigned seqp_n_open, seqp_n_enc, seqp_last_enc, seqp_n_key;
int seqp_last_delta;

void seqpage_open(int sec)
{
    if (sec >= 0 && sec < 6)
        section = sec;
    seqp_n_open++;
    open_ = 1;
    dirty = 1;
    keys_seen = 1;          /* opened by a user action: redraws may start */
}

void seqpage_close(void)
{
    open_ = 0;
    dirty = 1;
}

int seqpage_is_open(void)
{
    return open_;
}

int seqp_key(void *brain, void *ev)
{
    int id = *(int *)((char *)ev + 12);
    unsigned flags = *(unsigned *)((char *)ev + 16);
    int press = (flags & 1) && !(flags & 8);
    (void)brain;
    keys_seen = 1;
    if (!open_) {
        if (swallow_no_release && id == KEY_NO_ && !(flags & 1)) {
            swallow_no_release = 0;     /* the closing NO's release */
            return 1;
        }
        return 0;
    }
    seqp_n_key++;
    if (id == KEY_PLAY_ || id == KEY_STOP_ || id == KEY_REC_)
        return 0;
    if (id >= KEY_T1_ && id <= KEY_T4_) {
        dirty = 1;
        return 0;                       /* stock selects the track */
    }
    if (press) {
        if (id == KEY_NO_) {
            seqpage_close();
            swallow_no_release = 1;
        } else if (id >= KEY_TRIG_ && id <= KEY_LFO_) {
            if (id - KEY_TRIG_ == S_PARTS && section == S_PARTS)
                part = (part + 1) & 3;  /* FLTR again: the next part */
            section = id - KEY_TRIG_;   /* a section opens on its last sub-page */
        }
        dirty = 1;
    }
    return 1;
}

static int track(void)
{
    int t = *(volatile int *)ACTIVE_TRACK_AT;
    return (t >= 0 && t < 4) ? t : 0;      /* synth tracks only */
}

static const struct slot *slot_of(int i)
{
    if (section < 4 && ENGINE)
        return &bound[section][i];
    return 0;
}

static int raw_get(const struct slot *b)
{
    if (b->kind == S_INFO) {            /* KEY: base + root + FIFT's shift, as pitch.c's to_note */
        int t = track(), f = live_get(t, LP_P_FIFTHS) * 7 % 12;
        return b->param ? live_tracks[t].kscale + 1
                        : live_get(t, LP_P_BASE) + live_get(t, LP_P_ROOT) + (f < 0 ? f + 12 : f);
    }
    if (b->kind == S_PART)
        return live_get_part(track(), part, b->param);
    return live_get(track(), b->param);
}

/* Does the slot apply in the track's mode? (else "-", and its knob does nothing) */
static int applies(const struct slot *b)
{
    int boolean = live_get(track(), LP_MODE) == PARTS_BOOLEAN;
    if (b->kind == S_NONE)
        return 0;
    switch (b->when) {
    case A_LOCKED:  return !boolean;
    case A_BOOLEAN: return boolean;
    case A_BOOL24:  return boolean && part > 0;
    }
    return 1;
}

static int slot_get(int i)
{
    const struct slot *b = slot_of(i);
    int v;
    if (!b)
        return value[section][i];
    v = raw_get(b);
    if (b->kind == S_RANGE)             /* octaves: 12..60 semitones = 1..5 */
        v = v < 12 ? 1 : v / 12;
    return v;
}

static void slot_add(int i, int steps)
{
    const struct slot *b = slot_of(i);
    int v;
    if (!b) {
        v = value[section][i] + steps;
        value[section][i] = v < 0 ? 0 : v > 127 ? 127 : v;
        return;
    }
    if (!applies(b) || b->kind == S_INFO)
        return;
    if (b->kind == S_RANGE) {
        v = slot_get(i) + steps;
        live_set(track(), b->param, 12 * (v < 1 ? 1 : v > 5 ? 5 : v));
        return;
    }
    v = raw_get(b) + steps * b->mult;
    if (b->kind == S_PART)
        live_set_part(track(), part, b->param, v);      /* clamps */
    else
        live_set(track(), b->param, v);
}

int seqp_enc(void *brain, void *ev)
{
    int n = *(int *)((char *)ev + 12);
    int d = *(int *)((char *)ev + 16);
    (void)brain;
    if (!open_)
        return 0;
    seqp_n_enc++; seqp_last_enc = n; seqp_last_delta = d;
    if (n >= 1 && n <= 8) {
        /* digiemu sends 4 counts per detent: one step per 4 counts */
        acc[n - 1] += d;
        d = acc[n - 1] / 4;
        acc[n - 1] -= 4 * d;
        if (d)
            slot_add(n - 1, d);
    }
    dirty = 1;
    return 1;
}

void seqp_tick(void *ctrl)
{
    static int shown = -1;              /* the track the page last showed */
    if (open_ && track() != shown) {
        shown = track();
        dirty = 1;
    }
    if (dirty && keys_seen) {
        *((unsigned char *)ctrl + 0x20) = 1;
        dirty = 0;
    }
}

void seqp_draw(void *bmp, void *ctrl)
{
    int i, x, yl;
    (void)ctrl;
    if (!open_)
        return;
    FILLRECT(bmp, 0, 0, 127, 63, 0);                   /* the whole frame is ours */
    FILLRECT(bmp, 0, 54, 127, 63, 1);                  /* title bar */
    FILLRECT(bmp, 1, 55, 126, 62, 0);
    TEXTF(bmp, FONT5, 3, 57, -1, "T%d", track() + 1);
    if (section == S_PARTS)
        TEXTBOX(bmp, FONT5, 64, 57, 1, 0, "XXXXXXXXXX", "PART %d/4", part + 1);
    else
        TEXTBOX(bmp, FONT5, 64, 57, 1, 0, "XXXXXXXXXX", "%s", sec_name[section]);
    TEXTF(bmp, FONT5, 110, 57, -1, "%d/6", section + 1);
    for (i = 0; i < 8; i++) {
        const struct slot *b = slot_of(i);
        int v = slot_get(i);
        x = 16 + 32 * (i & 3);
        yl = (i < 4) ? 44 : 24;
        TEXTBOX(bmp, FONT5, x, yl, 1, 0, "XXXXXX", "%s", b ? b->name : slot_name[section - 4][i]);
        if (b && !applies(b))
            TEXTBOX(bmp, FONT5, x, yl - 9, 1, 0, "XXXXX", "-");
        else if (b && b->fmt == F_TEXT)
            TEXTBOX(bmp, FONT5, x, yl - 9, 1, 0, "XXXXX", "%s",
                    b->text[v < 0 ? 0 : v >= b->ntext ? b->ntext - 1 : v]);
        else if (b && b->fmt == F_NOTE)     /* Elektron's names: 60 = C5 */
            TEXTBOX(bmp, FONT5, x, yl - 9, 1, 0, "XXXXX", "%s%d", t_pc[v % 12], v / 12);
        else if (b && b->fmt == F_KBD)
            TEXTBOX(bmp, FONT5, x, yl - 9, 1, 0, "XXXXX", "%s", t_kbd[v < 0 ? 0 : v > LIVE_KBD_SCALES ? 0 : v]);
        else if (b && b->fmt == F_SIGNED && v > 0)
            TEXTBOX(bmp, FONT5, x, yl - 9, 1, 0, "XXXXX", "+%d", v);
        else
            TEXTBOX(bmp, FONT5, x, yl - 9, 1, 0, "XXXXX", "%d", b && b->fmt == F_PLUS1 ? v + 1 : v);
    }
    for (i = 0; i < 6; i++)                            /* section tabs */
        FILLRECT(bmp, 4 + 20 * i, 0, 20 + 20 * i, 1, i == section);
#ifdef LE_TEST
    /* evidence in test builds: opens, selects, encoder events, last encoder and delta */
    TEXTF(bmp, FONT5, 2, 4, -1, "%s o%u s%u e%u E%u d%d", ENGINE ? "live" : "demo", seqp_n_open, seqp_n_select, seqp_n_enc,
          seqp_last_enc, seqp_last_delta);
#endif
}
