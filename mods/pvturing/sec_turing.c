/* SPDX-License-Identifier: GPL-2.0-or-later */
/* pvturing's sections of pvbase's SEQUENCER page (src/pv.h descriptors),
 * bound to the register engine (src/tur.h) of the active synth track:
 *   SHIFT REG (SYN2): P.MODE LEN PROB DLTA / RHO WIN ANCH SEED; the
 *                     register's bits (newest left) at the step playing.
 *                     PROB's push (C) held writes 0 at the register's head
 *                     (KILL). P.MODE ABS: the register's bits are the note;
 *                     WALK (PITCH_INTERVALS): they move the note by an
 *                     interval, back to the centre every ANCH steps (64).
 *   QUANTIZER (FLTR): PTCH SCAL MODE RNGE / FIFT KEY KBD - (PTCH: OFF, TRIG
 *                     generated trigs, REPL every trig: enum tur_pitch)
 *                     (SCAL: KBD, the default and first: the track's
 *                     keyboard scale, its minor pentatonic when chromatic
 *                     (KBD then reads CHRO> PNMI), or our 8 scales; KEY,
 *                     KBD: read only, the key the melody is in and the
 *                     keyboard's scale). RNGE is in
 *                     octaves (1-5 = 12-60 semitones). The octave is the
 *                     track's NOTE (TRIG page), the root the keyboard's
 *                     ROOT (SCAL KBD with a keyboard scale) or the NOTE's;
 *                     FIFT a circle-of-fifths transpose on top. Interval
 *                     bits stay at 6. */

#include "pv.h"
#include "tur.h"

enum { K_MAIN, K_RANGE, K_NONE, K_INFO, K_SCALE };
#define SLOT_PROB 2                     /* SHIFT REG C */

static const char *const t_ptch[] = { "OFF", "TRIG", "REPL" };          /* enum tur_pitch */
static const char *const t_pmode[] = { "ABS", "WALK" };                 /* PITCH_ABSOLUTE.. */
static const char *const t_win[] = { "WRAP", "FOLD", "CLMP" };          /* PITCH_WRAP.. */
/* K_SCALE: KBD (PITCH_MASK) first, so the first turn right leaves it; then enum pitch_scale */
static const char *const t_scale[] = { "KBD", "CHRO", "MAJ", "HMIN", "MMIN", "PENT", "BLUE", "WHOL", "DIM" };
/* the keyboard's scales, the firmware's own short names (DN_KB_SCALE_SHORT), [SCALE + 1] */
static const char *const t_kbd[TUR_KBD_SCALES + 1] = {
    "CHRO", "ION", "DOR", "PHRY", "LYD", "MIXO", "AEOL", "LOCR", "PNMI", "PNMA", "MLMI", "HRMI",
    "WHTN", "BLUE", "COMB", "PERS", "IWAT", "INSN", "HIRJ", "PELG", "PHYD", "WHDI", "HWDI", "SPAN",
    "MAJL", "SPRL", "DOR2", "LYAU", "LYDO", "DBLH", "LY26", "ULTR", "HUNG", "ORIE", "IO25", "LO37"
};
#define TXT(t) PV_F_TEXT, 0, sizeof(t) / sizeof(t[0]), t

static const struct pv_slot shift_slot[8] = {
    {"P.MODE", K_MAIN, TP_P_MODE, 1, TXT(t_pmode)},
    {"LEN", K_MAIN, TP_SR_LEN, 1, PV_F_NUM, 0, 0, 0},
    {"PROB", K_MAIN, TP_SR_PROB, 8, PV_F_NUM, 0, 0, 0},
    {"DLTA", K_MAIN, TP_P_DELTA, 1, PV_F_NUM, 0, 0, 0},
    {"RHO", K_MAIN, TP_P_RHO, 1, PV_F_NUM, 0, 0, 0},
    {"WIN", K_MAIN, TP_P_WINDOW, 1, TXT(t_win)},
    {"ANCH", K_MAIN, TP_P_ANCHOR, 1, PV_F_NUM, 0, 0, 0},
    {"SEED", K_MAIN, TP_SR_SEED, 1, PV_F_NUM, 0, 0, 0},
};
/* the popup's full names, by slot (docs/findings/pitch.md, "The page") */
static const char *const shift_full[8] = {
    "Pitch Mode", "Register Length", "Probability", "Interval Size",
    "Direction", "Range Edge", "Anchor Steps", "Seed"
};
static const struct pv_slot quant_slot[8] = {
    {"PTCH", K_MAIN, TP_PITCH, 1, TXT(t_ptch)},
    {"SCAL", K_SCALE, TP_P_SCALE, 1, TXT(t_scale)},
    {"MODE", K_MAIN, TP_P_MODAL, 1, PV_F_NUM, 0, 0, 0},
    {"RNGE", K_RANGE, TP_P_RANGE, 1, PV_F_NUM, 0, 0, 0},
    {"FIFT", K_MAIN, TP_P_FIFTHS, 1, PV_F_SIGNED, 0, 0, 0},
    {"KEY", K_INFO, 0, 0, PV_F_NOTE, 0, 0, 0},      /* the key played: base + root + FIFT */
    {"KBD", K_INFO, 1, 0, TXT(t_kbd)},              /* the keyboard's scale */
    {"-", K_NONE, 0, 0, PV_F_NUM, 0, 0, 0},
};
static const char *const quant_full[8] = {
    "Pitch Trigs", "Scale", "Modal Shift", "Range Octaves", "Fifths", 0, 0, 0
};

/* SCAL KBD over a chromatic keyboard: plays TUR_KBD_FALLBACK's scale */
static int kbd_fallback(int t)
{
    return tur_get(t, TP_P_SCALE) == PITCH_MASK && tur_tracks[t].kscale < 0;
}

static int kill_track1;                 /* the track PROB's push writes 0s on, + 1; 0 none */

static int get(const struct pv_slot *b)
{
    int t = pv_track(), v;
    if (b->kind == K_INFO && b->param) {    /* KBD: the scale it plays */
        v = kbd_fallback(t) ? TUR_KBD_FALLBACK + 1 : tur_tracks[t].kscale + 1;
        return v < 0 || v > TUR_KBD_SCALES ? 0 : v;
    }
    if (b->kind == K_SCALE) {           /* KBD first */
        v = tur_get(t, b->param);
        return v == PITCH_MASK ? 0 : v + 1;
    }
    if (b->kind == K_INFO) {            /* KEY: base + root + FIFT's shift, as pitch.c's to_note */
        int f = tur_get(t, TP_P_FIFTHS) * 7 % 12;
        return tur_get(t, TP_P_BASE) + tur_get(t, TP_P_ROOT) + (f < 0 ? f + 12 : f);
    }
    if (b->kind == K_NONE)
        return 0;
    v = tur_get(t, b->param);
    if (b->kind == K_RANGE)             /* octaves: 12..60 semitones = 1..5 */
        v = v < 12 ? 1 : v / 12;
    return v;
}

static int applies(const struct pv_slot *b)
{
    return b->kind != K_NONE;
}

static void add(const struct pv_slot *b, int steps)
{
    int v;
    if (b->kind == K_NONE || b->kind == K_INFO)
        return;
    if (b->kind == K_RANGE) {
        v = get(b) + steps;
        tur_set(pv_track(), b->param, 12 * (v < 1 ? 1 : v > 5 ? 5 : v));
        return;
    }
    if (b->kind == K_SCALE) {
        v = get(b) + steps;
        v = v < 0 ? 0 : v > PITCH_MASK ? PITCH_MASK : v;
        tur_set(pv_track(), b->param, v == 0 ? PITCH_MASK : v - 1);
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

/* KBD's name says when a chromatic keyboard was swapped for its fallback */
static const char *quant_label(const struct pv_slot *b)
{
    return b->kind == K_INFO && b->param && kbd_fallback(pv_track()) ? "CHRO>" : 0;
}

static const char *shift_name(const struct pv_slot *b, int *fmt, int *v, int *n)
{
    (void)fmt; (void)v; (void)n;
    return shift_full[b - shift_slot];
}

static const char *quant_name(const struct pv_slot *b, int *fmt, int *v, int *n)
{
    (void)fmt; (void)v; (void)n;
    return quant_full[b - quant_slot];   /* KEY, KBD: read only, nothing turned */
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

const struct pv_section sec_quant = {
    .name = "QUANTIZER", .slot = quant_slot, .rows = 2,
    .get = get, .add = add, .applies = applies, .label = quant_label, .full = quant_name, .page = 3,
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
