/* SPDX-License-Identifier: GPL-2.0-or-later */
/* pvturing's sections of pvbase's SEQUENCER page (src/pv.h descriptors),
 * bound to the register engine (src/tur.h) of the active synth track:
 *   SHIFT REG (SYN1): P.MODE LEN PROB DLTA / RHO WIN ANCH SEED; the
 *                     register's bits (newest left) at the step playing.
 *                     PROB's push (C) held writes 0 at the register's head
 *                     (KILL).
 *   QUANTIZER (SYN2): PTCH SCAL MODE RNGE / FIFT KEY KBD - (PTCH: OFF, TRIG
 *                     generated trigs, REPL every trig: enum tur_pitch)
 *                     (SCAL: our 8 scales or KBD, the default: the track's
 *                     keyboard scale; KEY, KBD: read only, the key the
 *                     melody is in and the keyboard's scale). RNGE is in
 *                     octaves (1-5 = 12-60 semitones). The octave is the
 *                     track's NOTE (TRIG page), the root the keyboard's
 *                     ROOT (SCAL KBD with a keyboard scale) or the NOTE's;
 *                     FIFT a circle-of-fifths transpose on top. Interval
 *                     bits stay at 6.
 *   VIEW (LFO):       the register's bits, the loop's generated trigs (a
 *                     rhythm's, pv_rhythm), the playhead and the note. */

#include "pv.h"
#include "tur.h"

enum { K_MAIN, K_RANGE, K_NONE, K_INFO };
#define SLOT_PROB 2                     /* SHIFT REG C */

static const char *const t_ptch[] = { "OFF", "TRIG", "REPL" };          /* enum tur_pitch */
static const char *const t_pmode[] = { "ABS", "INT" };                  /* PITCH_ABSOLUTE.. */
static const char *const t_win[] = { "WRAP", "FOLD", "CLMP" };          /* PITCH_WRAP.. */
static const char *const t_scale[] = { "CHRO", "MAJ", "HMIN", "MMIN", "PENT", "BLUE", "WHOL", "DIM", "KBD" };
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
static const struct pv_slot quant_slot[8] = {
    {"PTCH", K_MAIN, TP_PITCH, 1, TXT(t_ptch)},
    {"SCAL", K_MAIN, TP_P_SCALE, 1, TXT(t_scale)},
    {"MODE", K_MAIN, TP_P_MODAL, 1, PV_F_NUM, 0, 0, 0},
    {"RNGE", K_RANGE, TP_P_RANGE, 1, PV_F_NUM, 0, 0, 0},
    {"FIFT", K_MAIN, TP_P_FIFTHS, 1, PV_F_SIGNED, 0, 0, 0},
    {"KEY", K_INFO, 0, 0, PV_F_NOTE, 0, 0, 0},      /* the key played: base + root + FIFT */
    {"KBD", K_INFO, 1, 0, TXT(t_kbd)},              /* the keyboard's scale */
    {"-", K_NONE, 0, 0, PV_F_NUM, 0, 0, 0},
};

static int kill_track = -1;             /* the track PROB's push writes 0s on, -1 none */

static int get(const struct pv_slot *b)
{
    int t = pv_track(), v;
    if (b->kind == K_INFO && b->param) {    /* KBD */
        v = tur_tracks[t].kscale + 1;
        return v < 0 || v > TUR_KBD_SCALES ? 0 : v;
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
    tur_set(pv_track(), b->param, tur_get(pv_track(), b->param) + steps * b->mult);
}

static void kill_off(void)
{
    if (kill_track >= 0)
        tur_set_write(kill_track, 0);
    kill_track = -1;
}

static const char *shift_label(const struct pv_slot *b)
{
    return b == &shift_slot[SLOT_PROB] && kill_track >= 0 ? "KILL" : 0;
}

static void shift_push(int i, int down, int func, int tap)
{
    (void)func; (void)tap;
    if (i != SLOT_PROB)
        return;
    if (down && kill_track < 0) {
        kill_track = pv_track();
        tur_set_write(kill_track, 1);
    } else if (!down) {
        kill_off();
    }
}

/* The step playing: a rhythm's (as it shows its loop), else the clock's;
 * -1 stopped (or the rhythm off). */
static int step_now(int t)
{
    unsigned last = pv_clocks[t].last;
    if (pv_rhythm[0])
        return pv_playing() ? pv_rhythm[0]->now(t) : -1;
    return pv_playing() && last != CLOCK_NONE ? (int)last : -1;
}

/* The register's bits at the step playing, newest (bit 0) left, in a strip
 * at y0..y0+5 (y grows up the screen): a full cell for 1, its floor for 0.
 * -> the step, or -1. */
static int draw_sr(void *bmp, int t, int y0)
{
    const struct gen_sr *sr = &tur_tracks[t].reg.sr_now;
    int step, n, w, x0, i;
    tur_catch_up(t);
    step = step_now(t);
    n = sr->length < 1 ? 1 : sr->length > 32 ? 32 : sr->length;
    w = 124 / n;
    w = w > 8 ? 8 : w;
    x0 = 64 - w * n / 2;
    for (i = 0; i < n; i++) {
        int x = x0 + w * i;
        FILLRECT(bmp, x, y0, x + w - 2, (sr->bits >> i & 1) ? y0 + 5 : y0, 1);
    }
    return step;
}

static void shift_draw(void *bmp)
{
    draw_sr(bmp, pv_track(), 4);
}

const struct pv_section sec_shift = {
    .name = "SHIFT REG", .slot = shift_slot, .rows = 2,
    .get = get, .add = add, .applies = applies, .label = shift_label,
    .draw = shift_draw, .push = shift_push, .close = kill_off, .per_step = 1, .page = 1,
};

const struct pv_section sec_quant = {
    .name = "QUANTIZER", .slot = quant_slot, .rows = 2,
    .get = get, .add = add, .applies = applies, .page = 2,
};

/* VIEW, top down: the step and its note, the register's LEN and PROB, its
 * bits, the loop's generated trigs and the playhead under them */
static void view_draw(void *bmp)
{
    int t = pv_track(), len = pv_lens[t], step, w, i;
    gen_mask m;
    tur_catch_up(t);
    m = pv_rhythm[0] ? pv_rhythm[0]->display(t) : 0;
    step = draw_sr(bmp, t, 24);
    len = len < 1 ? 1 : len > 64 ? 64 : len;
    w = 128 / len;
    w = w > 8 ? 8 : w;
    for (i = 0; i < len; i++) {
        int x = 64 - w * len / 2 + w * i, x1 = x + (w > 2 ? w - 2 : w - 1);
        FILLRECT(bmp, x, 12, x1, (m >> i & 1) ? 17 : 12, 1);
        if (i == step)
            FILLRECT(bmp, x, 8, x1, 9, 1);
    }
    if (step < 0)
        TEXTF(bmp, FONT5, 3, 44, -1, "%s  SEED %d", pv_rhythm[0] && pv_rhythm[0]->on(t) ? "STOPPED" : "OFF",
              tur_get(t, TP_SR_SEED));
    else if (tur_get(t, TP_PITCH)) {
        int note = tur_note(t, pv_clocks[t].parity, step);
        TEXTF(bmp, FONT5, 3, 44, -1, "STEP %d/%d  %s%d", step + 1, len, pv_pc[note % 12], note / 12);
    } else
        TEXTF(bmp, FONT5, 3, 44, -1, "STEP %d/%d  PTCH OFF", step + 1, len);
    TEXTF(bmp, FONT5, 3, 35, -1, "LEN %d  PROB %d", tur_get(t, TP_SR_LEN), tur_get(t, TP_SR_PROB));
}

const struct pv_section sec_view = {
    .name = "VIEW", .draw = view_draw, .per_step = 1, .page = 5,
};
