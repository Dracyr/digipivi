/* SPDX-License-Identifier: GPL-2.0-or-later */
/* the register's section of the SEQUENCER page (src/pv.h descriptors),
 * bound to the register engine (src/tur.h) of the active synth track:
 *   SHIFT REG (SYN2): PTCH LEN PROB SPRD / WIN RNGE SEED DIR; the register's
 *                     bits (newest left) at the step playing. PTCH: OFF,
 *                     TUR (the bits are the note), WALK (they move it by an
 *                     interval, back to the root as the pattern restarts),
 *                     TUR+ and WALK+ (every trig plays it, a rhythm's or
 *                     not: enum tur_pitch). PROB's push (C) held writes 0 at
 *                     the register's head (KILL). SPRD (how far a step goes),
 *                     DIR (which way, -8..+8) and WIN shape WALK; SPRD and
 *                     DIR share one widget in column D/H, the ladder: the
 *                     intervals -4..+4 (+4 at the top), each bar its chance,
 *                     the last step's move marked beside its rung; under WIN
 *                     CLMP, playing, the moves the range's edge holds back
 *                     hollow (draw_ladder).
 *                     RNGE is in octaves up from the root or below it (-5..5,
 *                     1/2, 0: the root only). The key is
 *                     the keyboard's (SCALE, ROOT), the octave the track's
 *                     NOTE (TRIG page). */

#include "base/pv.h"
#include "turing/turing.h"

enum { K_MAIN, K_RANGE, K_DIR };
#define SLOT_PROB 2                     /* SHIFT REG C */

static const char *const t_ptch[] = { "OFF", "TUR", "WALK", "TUR+", "WALK+" };   /* enum tur_pitch */
static const char *const t_ptch_full[] = { "OFF", "Turing", "Walk", "Turing, replace", "Walk, replace" };
/* RNGE: octaves up from the root, or below it; half an octave; the root only */
static const char *const t_rnge[] = { "-5", "-4", "-3", "-2", "-1", "-1/2", "0", "1/2", "1", "2", "3", "4", "5" };
static const signed char rnge_semis[] = { -60, -48, -36, -24, -12, -7, 0, 7, 12, 24, 36, 48, 60 };
#define RNGES ((int)sizeof(rnge_semis))
static const char *const t_win[] = { "WRAP", "FOLD", "CLMP" };          /* PITCH_WRAP.. */
#define TXT(t) PV_F_TEXT, 0, sizeof(t) / sizeof(t[0]), 0, t

static const struct pv_slot shift_slot[8] = {
    {"PTCH", K_MAIN, TP_PITCH, 1, TXT(t_ptch)},
    {"LEN", K_MAIN, TP_SR_LEN, 1, PV_F_NUM, 0, 0, 0, 0},
    {"PROB", K_MAIN, TP_SR_PROB, 8, PV_F_NUM, 0, 0, 0, 0},
    {"SPRD", K_MAIN, TP_P_DELTA, 1, PV_F_DRAWN, 0, 0, 0, 0},
    {"WIN", K_MAIN, TP_P_WINDOW, 1, TXT(t_win)},
    {"RNGE", K_RANGE, TP_P_RANGE, 1, PV_F_TEXT, 0, RNGES, PV_ENC_DISCRETE, t_rnge},
    {"SEED", K_MAIN, TP_SR_SEED, 1, PV_F_NUM, 0, 0, 0, 0},
    {"DIR", K_DIR, TP_P_RHO, 1, PV_F_DRAWN, 0, 0, 0, 0},
};
/* the popup's full names, by slot (docs/findings/pitch.md, "The page") */
static const char *const shift_full[8] = {
    "Pitch", "Register Length", "Probability", "Spread",
    "Range Edge", "Range Octaves", "Seed", "Direction"
};

static int kill_track1;                 /* the track PROB's push writes 0s on, + 1; 0 none */

static int shift_get(const struct pv_slot *b)
{
    int v = tur_get(pv_track(), b->param);
    int i = 0;
    if (b->kind != K_RANGE)
        return v;
    while (i < RNGES - 1 && rnge_semis[i] < v)   /* semitones -> the first step at or above */
        i++;
    return i;
}

static int shift_applies(const struct pv_slot *b)
{
    (void)b;
    return 1;
}

static void shift_add(const struct pv_slot *b, int steps)
{
    int v;
    if (b->kind == K_RANGE) {
        v = shift_get(b) + steps;
        tur_set(pv_track(), b->param, rnge_semis[v < 0 ? 0 : v >= RNGES ? RNGES - 1 : v]);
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
    (void)n;
    if (b->fmt == PV_F_DRAWN)           /* SPRD 0..16; DIR -8..+8 */
        *fmt = b->kind == K_DIR ? PV_F_SIGNED : PV_F_NUM;
    if (b->kind == K_DIR)
        *v -= PITCH_CENTRE;
    return shift_full[b - shift_slot];
}

static const char *shift_value(const struct pv_slot *b, int v)
{
    return b->param == TP_PITCH && b->kind == K_MAIN && v >= 0 && v < TUR_PITCH_COUNT ? t_ptch_full[v] : 0;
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

/* ---- the ladder (column D/H: x 96-127, y 14-50; y grows up) ---- */
#define LAD_X 96                        /* the column's left edge */
#define LAD_Y 14                        /* rung -4's bottom row */
#define LAD_PITCH 4                     /* rows per rung */
#define LAD_BAR_X 104                   /* the bars' left end */
#define LAD_BAR_MAX 23                  /* the longest bar, to x 127 */
#define LAD_IV 9                        /* the intervals -4..+4 */

/* the last step's move, taken once per step with the SPRD and DIR it played under */
static struct {
    int track, now;                     /* the step it is of; -1: none */
    unsigned seen;                      /* that step's loop (sreg's parity) */
    int rung;                           /* interval + 4; -1: none */
} lad = { -1, -1, 0, -1 };

static int lad_last(int t)
{
    const struct sreg_track *r = &tur_tracks[t].reg;
    if (!pv_playing() || r->now < 0)
        return -1;
    if (t != lad.track || r->now != lad.now || r->seen != lad.seen) {
        lad.track = t;
        lad.now = r->now;
        lad.seen = r->seen;             /* sr_now: the register as step now played */
        lad.rung = pitch_interval(r->pq.delta, r->pq.rho, r->sr_now.bits) + 4;
    }
    return lad.rung;
}

static void draw_ladder(void *bmp, int t)
{
    const struct sreg_track *r = &tur_tracks[t].reg;
    unsigned char count[LAD_IV];
    int walk = r->pitch && r->pq.mode == PITCH_INTERVALS, top = 1, i;
    /* stopped, the pitch is stale (PLAY may anchor): no edge shown */
    int clamp = walk && r->pq.window == PITCH_CLAMP && pv_playing(), deg = pitch_degrees(&r->pq);
    pitch_counts(r->pq.delta, r->pq.rho, count);
    for (i = 0; i < LAD_IV; i++)
        top = count[i] > top ? count[i] : top;
    FILLRECT(bmp, LAD_X - 1, LAD_Y - 2, LAD_X - 1, LAD_Y + LAD_PITCH * LAD_IV - 1, 1);    /* the column's edge */
    for (i = 0; i < LAD_IV; i++) {
        int y = LAD_Y + LAD_PITCH * i, len = count[i] * LAD_BAR_MAX / top, p = r->pc_now.pitch + i - 4;
        FILLRECT(bmp, LAD_BAR_X - 1, y + 1, LAD_BAR_X - 1, y + 1, 1);     /* the rung's tick */
        if (!count[i])
            continue;
        len = len < 2 ? 2 : len;
        if (!walk)                      /* SPRD and DIR shape WALK only: a thin bar */
            FILLRECT(bmp, LAD_BAR_X, y + 1, LAD_BAR_X + len - 1, y + 1, 1);
        else if (clamp && (p < 0 || p >= deg)) {    /* past the range's edge: held there, hollow */
            FILLRECT(bmp, LAD_BAR_X, y, LAD_BAR_X + len - 1, y + 2, 1);
            FILLRECT(bmp, LAD_BAR_X + 1, y + 1, LAD_BAR_X + len - 2, y + 1, 0);
        } else
            FILLRECT(bmp, LAD_BAR_X, y, LAD_BAR_X + len - 1, y + 2, 1);
    }
    i = walk ? lad_last(t) : -1;        /* the last step's move */
    if (i >= 0)
        FILLRECT(bmp, LAD_X + 2, LAD_Y + LAD_PITCH * i, LAD_X + 5, LAD_Y + LAD_PITCH * i + 2, 1);
}

static void shift_draw(void *bmp)
{
    draw_sr(bmp, pv_track(), 4);
    draw_ladder(bmp, pv_track());
}

const struct pv_section sec_shift = {
    .name = "SHIFT REG", .slot = shift_slot, .rows = 2,
    .get = shift_get, .add = shift_add, .applies = shift_applies, .label = shift_label,
    .draw = shift_draw, .push = shift_push, .close = kill_off, .full = shift_name, .value = shift_value,
    .per_step = 1, .page = 2,
};

/* the Mod Menu entry (core_menu): the page on SHIFT REG */
static void shift_menu_open(void *brain, void *ev, int track)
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

const struct core_menu_item tur_menu = { "TURING MACHINE", shift_menu_open, CORE_MENU_ICON, tur_icon };
