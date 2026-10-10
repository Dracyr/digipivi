/* SPDX-License-Identifier: GPL-2.0-or-later */
/* pvturing's section of pvbase's SEQUENCER page (src/pv.h descriptors),
 * bound to the register engine (src/tur.h) of the active synth track:
 *   SHIFT REG (SYN2): PTCH LEN PROB DLTA / WIN RNGE SEED RHO; the register's
 *                     bits (newest left) at the step playing. PTCH: OFF,
 *                     ABS (the bits are the note), WALK (they move it by an
 *                     interval, back to the centre as the pattern restarts),
 *                     ABS+ and WALK+ (every trig plays it, a rhythm's or
 *                     not: enum tur_pitch). PROB's push (C) held writes 0 at
 *                     the register's head (KILL). DLTA (the interval's
 *                     size), RHO (up or down) and WIN shape WALK.
 *                     RNGE is in octaves (1-5 = 12-60 semitones). The key is
 *                     the keyboard's (SCALE, ROOT), the octave the track's
 *                     NOTE (TRIG page). */

#include "pv.h"
#include "tur.h"

enum { K_MAIN, K_RANGE };
#define SLOT_PROB 2                     /* SHIFT REG C */

static const char *const t_ptch[] = { "OFF", "ABS", "WALK", "ABS+", "WALK+" };   /* enum tur_pitch */
static const char *const t_win[] = { "WRAP", "FOLD", "CLMP" };          /* PITCH_WRAP.. */
#define TXT(t) PV_F_TEXT, 0, sizeof(t) / sizeof(t[0]), t

static const struct pv_slot shift_slot[8] = {
    {"PTCH", K_MAIN, TP_PITCH, 1, TXT(t_ptch)},
    {"LEN", K_MAIN, TP_SR_LEN, 1, PV_F_NUM, 0, 0, 0},
    {"PROB", K_MAIN, TP_SR_PROB, 8, PV_F_NUM, 0, 0, 0},
    {"DLTA", K_MAIN, TP_P_DELTA, 1, PV_F_NUM, 0, 0, 0},
    {"WIN", K_MAIN, TP_P_WINDOW, 1, TXT(t_win)},
    {"RNGE", K_RANGE, TP_P_RANGE, 1, PV_F_NUM, 0, 0, 0},
    {"SEED", K_MAIN, TP_SR_SEED, 1, PV_F_NUM, 0, 0, 0},
    {"RHO", K_MAIN, TP_P_RHO, 1, PV_F_NUM, 0, 0, 0},
};
/* the popup's full names, by slot (docs/findings/pitch.md, "The page") */
static const char *const shift_full[8] = {
    "Pitch Mode", "Register Length", "Probability", "Interval Size",
    "Range Edge", "Range Octaves", "Seed", "Direction"
};

static int kill_track1;                 /* the track PROB's push writes 0s on, + 1; 0 none */

static int get(const struct pv_slot *b)
{
    int v = tur_get(pv_track(), b->param);
    if (b->kind == K_RANGE)             /* octaves: 12..60 semitones = 1..5 */
        v = v < 12 ? 1 : v / 12;
    return v;
}

static int applies(const struct pv_slot *b)
{
    (void)b;
    return 1;
}

static void add(const struct pv_slot *b, int steps)
{
    int v;
    if (b->kind == K_RANGE) {
        v = get(b) + steps;
        tur_set(pv_track(), b->param, 12 * (v < 1 ? 1 : v > 5 ? 5 : v));
        return;
    }
    tur_set(pv_track(), b->param, tur_get(pv_track(), b->param) + steps * b->mult);
}

static void kill_off(void)
{
    if (kill_track1)
        tur_set_write(kill_track1 - 1, 0);
    kill_track1 = 0;
}

static const char *shift_label(const struct pv_slot *b)
{
    return b == &shift_slot[SLOT_PROB] && kill_track1 ? "KILL" : 0;
}

static const char *shift_name(const struct pv_slot *b, int *fmt, int *v, int *n)
{
    (void)fmt; (void)v; (void)n;
    return shift_full[b - shift_slot];
}

static void shift_push(int i, int down, int func, int tap)
{
    (void)func; (void)tap;
    if (i != SLOT_PROB)
        return;
    if (down && !kill_track1) {
        kill_track1 = pv_track() + 1;
        tur_set_write(kill_track1 - 1, 1);
    } else if (!down) {
        kill_off();
    }
}

/* The register's bits as of the step playing, newest (bit 0) left, in a
 * strip at y0..y0+5 (y grows up the screen): a full cell for 1, its floor
 * for 0. */
static void draw_sr(void *bmp, int t, int y0)
{
    const struct gen_sr *sr = &tur_tracks[t].reg.sr_now;
    int n, w, x0, i;
    tur_catch_up(t);
    n = sr->length < 1 ? 1 : sr->length > 32 ? 32 : sr->length;
    w = 124 / n;
    w = w > 8 ? 8 : w;
    x0 = 64 - w * n / 2;
    for (i = 0; i < n; i++) {
        int x = x0 + w * i;
        FILLRECT(bmp, x, y0, x + w - 2, (sr->bits >> i & 1) ? y0 + 5 : y0, 1);
    }
}

static void shift_draw(void *bmp)
{
    draw_sr(bmp, pv_track(), 4);
}

const struct pv_section sec_shift = {
    .name = "SHIFT REG", .slot = shift_slot, .rows = 2,
    .get = get, .add = add, .applies = applies, .label = shift_label,
    .draw = shift_draw, .push = shift_push, .close = kill_off, .full = shift_name, .per_step = 1, .page = 2,
};

/* the Mod Menu entry (core_menu): the page on SHIFT REG */
static void menu_open(void *brain, void *ev, int track)
{
    (void)brain; (void)ev; (void)track;   /* the track key held is the active track */
    seqpage_open(2);
}

/* its icon in the Mod Menu's grid (core-dn1 2.3+), 16 rows, bit 15 the left:
 * a tape of bits, 1011, and the head under it */
static const unsigned short tur_icon[16] = {
    0x0000, 0x0000, 0xffff, 0x0000, 0x2722, 0x6566, 0x2522, 0x2522,
    0x7777, 0x0000, 0xffff, 0x0000, 0x0020, 0x0070, 0x00f8, 0x0000
};

const struct core_menu_item tur_menu = { "TURING MACHINE", menu_open, CORE_MENU_ICON, tur_icon };
