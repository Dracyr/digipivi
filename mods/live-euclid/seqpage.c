/* SPDX-License-Identifier: GPL-2.0-or-later */
/* seqpage: the SEQUENCER page, a full-screen page in "overlay mode". The page
 * knows nothing about how it is opened: adapters (sound.s, trigkey.c)
 * only call seqpage_open(). While open:
 *   ev_draw clears the composed frame and draws the whole page;
 *   ev_key takes every key but PLAY/STOP/RECORD and T1-T4: TRIG..LFO pick
 *     the section, NO closes (and its release is taken too); a track key
 *     goes to the firmware, which selects the track: the page follows it
 *     (seqp_tick redraws on a change of the active track);
 *   ev_enc takes every encoder: value[section][enc-1] += delta.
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
    "EUCLID", "GLOBAL", "SHIFT REG", "PITCH", "MUTATE", "VIEW"
};
/* EUCLID and GLOBAL are bound to the live engine (src/live.h) when the
 * leuclid mod is present (weak imports; 0 when it is not). EUCLID is the DN2
 * layout over parts 1-2 of the track's pv.wtf instance:
 *   PL1/PL2 = part 1/2 density offset (LPP_DENS, against the main density),
 *   RO1/RO2 = part rotation, OP = part 2's logic, TRO = main rotation,
 *   LEN = LP_LEN, ON = LP_ON.  GLOBAL = the track's main values, and
 *   TRIG (H, beside ON) = LP_TRIG, shown as REPL/OR/AND/XOR: how the
 *   generated pattern combines with the track's stored note trigs.
 * SHIFT REG: SRC1-4 = which parts read the register (LPP_SRC, boolean mode),
 *   LEN / PROB (x8: 0 invert, 128 random, 256 lock) / SEED = the register,
 *   LSTN = the part heard.
 * PITCH: PTCH (generated trigs play the register's melody), MODE (absolute /
 *   intervals), SCAL, ROOT, BASE, RNGE, DLTA (walk <-> hop), RHO (fall <-> rise).
 *   Modal, fifths, interval bits, window and anchor: a second page later.
 * Other sections: placeholders (the page's own 0..127). */
enum { S_LOCAL, S_MAIN, S_PART };
struct slot { const char *name; unsigned char kind, part, param, mult; };
static const struct slot bound[4][8] = {
    {{"PL1", S_PART, 0, LPP_DENS, 8}, {"RO1", S_PART, 0, LPP_ROT, 1},
     {"PL2", S_PART, 1, LPP_DENS, 8}, {"RO2", S_PART, 1, LPP_ROT, 1},
     {"OP", S_PART, 1, LPP_LOGIC, 1}, {"TRO", S_MAIN, 0, LP_ROT, 1},
     {"LEN", S_MAIN, 0, LP_LEN, 1},   {"ON", S_MAIN, 0, LP_ON, 1}},
    {{"MODE", S_MAIN, 0, LP_MODE, 1}, {"LSTN", S_MAIN, 0, LP_LISTEN, 1},
     {"DENS", S_MAIN, 0, LP_DENS, 8}, {"CLU", S_MAIN, 0, LP_CLU, 8},
     {"ROT", S_MAIN, 0, LP_ROT, 1},   {"LEN", S_MAIN, 0, LP_LEN, 1},
     {"ON", S_MAIN, 0, LP_ON, 1},     {"TRIG", S_MAIN, 0, LP_TRIG, 1}},
    {{"SRC1", S_PART, 0, LPP_SRC, 1}, {"SRC2", S_PART, 1, LPP_SRC, 1},
     {"SRC3", S_PART, 2, LPP_SRC, 1}, {"SRC4", S_PART, 3, LPP_SRC, 1},
     {"LEN", S_MAIN, 0, LP_SR_LEN, 1}, {"PROB", S_MAIN, 0, LP_SR_PROB, 8},
     {"SEED", S_MAIN, 0, LP_SR_SEED, 1}, {"LSTN", S_MAIN, 0, LP_LISTEN, 1}},
    {{"PTCH", S_MAIN, 0, LP_PITCH, 1}, {"MODE", S_MAIN, 0, LP_P_MODE, 1},
     {"SCAL", S_MAIN, 0, LP_P_SCALE, 1}, {"ROOT", S_MAIN, 0, LP_P_ROOT, 1},
     {"BASE", S_MAIN, 0, LP_P_BASE, 1}, {"RNGE", S_MAIN, 0, LP_P_RANGE, 1},
     {"DLTA", S_MAIN, 0, LP_P_DELTA, 1}, {"RHO", S_MAIN, 0, LP_P_RHO, 1}},
};
static const char *const trig_name[4] = { "REPL", "OR", "AND", "XOR" };   /* LP_TRIG */
static const char *const slot_name[6][8] = {
    {"PL1", "RO1", "PL2", "RO2", "OP", "TRO", "LEN", "ON"},
    {"MODE", "LSTN", "DENS", "CLU", "ROT", "LEN", "ON", "TRIG"},
    {"SRC1", "SRC2", "SRC3", "SRC4", "LEN", "PROB", "SEED", "LSTN"},
    {"PTCH", "MODE", "SCAL", "ROOT", "BASE", "RNGE", "DLTA", "RHO"},
    {"-", "-", "-", "-", "-", "-", "-", "-"},
    {"TRK", "-", "-", "-", "-", "-", "-", "-"},
};

static int open_, section, value[6][8], acc[8];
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
            section = id - KEY_TRIG_;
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
    if (section < 4 && ENGINE && bound[section][i].kind != S_LOCAL)
        return &bound[section][i];
    return 0;
}

static int slot_get(int i)
{
    const struct slot *b = slot_of(i);
    if (!b)
        return value[section][i];
    if (b->kind == S_PART)
        return live_get_part(track(), b->part, b->param);
    return live_get(track(), b->param);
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
    v = slot_get(i) + steps * b->mult;
    if (b->kind == S_PART)
        live_set_part(track(), b->part, b->param, v);   /* clamps */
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
    TEXTBOX(bmp, FONT5, 64, 57, 1, 0, "XXXXXXXXXX", "%s", sec_name[section]);
    TEXTF(bmp, FONT5, 110, 57, -1, "%d/6", section + 1);
    for (i = 0; i < 8; i++) {
        x = 16 + 32 * (i & 3);
        yl = (i < 4) ? 44 : 24;
        TEXTBOX(bmp, FONT5, x, yl, 1, 0, "XXXXX", "%s", slot_name[section][i]);
        if (slot_of(i) && slot_of(i)->param == LP_TRIG && slot_of(i)->kind == S_MAIN)
            TEXTBOX(bmp, FONT5, x, yl - 9, 1, 0, "XXXX", "%s", trig_name[slot_get(i) & 3]);
        else
            TEXTBOX(bmp, FONT5, x, yl - 9, 1, 0, "XXXX", "%d", slot_get(i));
    }
    for (i = 0; i < 6; i++)                            /* section tabs */
        FILLRECT(bmp, 4 + 20 * i, 0, 20 + 20 * i, 1, i == section);
#ifdef LE_TEST
    /* evidence in test builds: opens, selects, encoder events, last encoder and delta */
    TEXTF(bmp, FONT5, 2, 4, -1, "%s o%u s%u e%u E%u d%d", ENGINE ? "live" : "demo", seqp_n_open, seqp_n_select, seqp_n_enc,
          seqp_last_enc, seqp_last_delta);
#endif
}
