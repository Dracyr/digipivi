/* SPDX-License-Identifier: GPL-2.0-or-later */
/* pveuclid's sections of pvbase's SEQUENCER page (src/pv.h descriptors),
 * bound to the rhythm engine (src/euc.h) of the active synth track
 * (leuclid 0.8/0.9, PV's layout; docs/findings/seqpage08.md, seqpage09.md):
 *   EUCLID (TRIG):  EUCL DENS CLUS MODE, E-H split 1-4's CLUS (FUNC: DENS;
 *                   a tap, a push with no turn, resets both of that
 *                   split's offsets), no text: the pattern below shows
 *                   them. A tap on DENS: 4/16, on CLUS: Euclid (128), and
 *                   every split's offset of it to 0. EUCL is the track's
 *                   ON, a switch as stock's, its name ON/OFF for a second
 *                   after a turn; DENS shows the loop's hits, e.g. 5/16,
 *                   and turns a Euclid pulse per detent (euc_dens_step);
 *                   MODE: SPLT1-4 the loop in splits one after another,
 *                   BOOL1-4 layers chained by their logic, hearing the
 *                   last; the pattern: SPLT the loop with the splits'
 *                   bounds, BOOL a row per layer.
 *                   FUNC held while EUCL is turned off asks FREEZE? (as the
 *                   DN2's FUNC + Euclidean off): YES writes the loop into
 *                   the track's trigs and turns EUCL off (glue.c euc_freeze);
 *                   NO, any other key or another knob cancels.
 *   SPLIT n (SYN1; LAYER n in BOOL): DENS LEN CLUS ROT / INV LOGIC SRC -,
 *                   what the split changes from the main values: DENS the
 *                   pulses its offset adds (+2), LEN the steps over an even
 *                   share and its length, +8(24), the next length every
 *                   LEN_DETENTS detents (euc_len_step), CLUS the slider
 *                   with the main value hollow and the split's solid; SRC
 *                   EUC, SR (with pvturing) or TRK: the track's own trigs;
 *                   SYN1 again steps through the splits in play.
 * The engine calls splits and layers parts (src/parts.h). A value that does
 * not apply in the track's MODE shows "-" and ignores its knob: LEN (SPLT
 * only), LOGIC (BOOL, layers 2-4), SRC (BOOL only), DENS and CLUS (a Euclid
 * source only). CLUS draws a slider: start-cluster left, Euclid at the
 * middle tick, end-cluster right. Offsets show signed. No track ROT: a
 * split's own (SPLT1, the default, for one over the whole loop). A turned
 * knob shows its full name and value in the title bar (full(): "Density
 * Split 2=10/32"): DENS as the hits it plays, CLUS as Euclid or how far
 * towards a cluster. */

#include "base/pv.h"
#include "rhythm/rhythm.h"

enum { K_MAIN, K_PART, K_NONE, K_SPLIT, K_PARTK };
enum { A_ANY, A_LOCKED, A_BOOLEAN, A_BOOL24, A_EUC };
#define SLOT_DENS 1                     /* EUCLID B */
#define LEN_DETENTS 3                   /* a split's LEN: detents to its next length */
#define SLOT_CLUS 2                     /* EUCLID C */

/* K_SPLIT: 0-3 = 1-4 locked parts (the first n enabled), 4-7 = boolean,
 * hearing part 1-4 */
static const char *const t_split[] = { "SPLT1", "SPLT2", "SPLT3", "SPLT4", "BOOL1", "BOOL2", "BOOL3", "BOOL4" };
static const char *const t_logic[] = { "NONE", "AND", "OR", "XOR", "NAND", "NOR", "MASK" };  /* gen_logic */
static const char *const t_src[] = { "EUC", "SR", "TRK" };          /* PARTS_SRC_* */

static const struct pv_slot euclid_slot[8] = {
    {"EUCL", K_MAIN, EP_ON, 1, PV_F_SWITCH, A_ANY, 0, 0, 0},
    {"DENS", K_MAIN, EP_DENS, 8, PV_F_FRAC, A_ANY, 0, 0, 0},
    {"CLUS", K_MAIN, EP_CLU, 8, PV_F_CLUS, A_ANY, 0, 0, 0},
    {"MODE", K_SPLIT, 0, 1, PV_F_TEXT, A_ANY, 8, 0, t_split},
    /* E-H: split 1-4's CLUS, with FUNC its DENS (no text: the pattern shows it) */
    {"", K_PARTK, 0, 8, PV_F_NUM, A_ANY, 0, 0, 0},
    {"", K_PARTK, 1, 8, PV_F_NUM, A_ANY, 0, 0, 0},
    {"", K_PARTK, 2, 8, PV_F_NUM, A_ANY, 0, 0, 0},
    {"", K_PARTK, 3, 8, PV_F_NUM, A_ANY, 0, 0, 0},
};
static const struct pv_slot part_slot[8] = {
    {"DENS", K_PART, EPP_DENS, 8, PV_F_SIGNED, A_EUC, 0, 0, 0},
    {"LEN", K_PART, EPP_LEN, 64, PV_F_LEN, A_LOCKED, 0, 0, 0},
    {"CLUS", K_PART, EPP_CLU, 8, PV_F_CLUS2, A_EUC, 0, 0, 0},
    {"ROT", K_PART, EPP_ROT, 1, PV_F_SIGNED, A_ANY, 0, 0, 0},
    {"INV", K_PART, EPP_INV, 1, PV_F_NUM, A_ANY, 0, PV_ENC_DISCRETE, 0},
    {"LOGIC", K_PART, EPP_LOGIC, 1, PV_F_TEXT, A_BOOL24, 7, 0, t_logic},
    {"SRC", K_PART, EPP_SRC, 1, PV_F_TEXT, A_BOOLEAN, 3, 0, t_src},
    {"-", K_NONE, 0, 0, PV_F_NUM, A_ANY, 0, 0, 0},
};

/* the popup's full names: EUCLID's A-D, then by split slot, [BOOL] (E-H: DENS or CLUS) */
static const char *const euclid_full[4] = { "Euclid", "Density", "Cluster", "Mode" };
static const char *const part_full[2][7] = {
    { "Density Split", "Length Split", "Cluster Split", "Rotation Split", "Invert Split", "Logic Split",
      "Source Split" },
    { "Density Layer", "Length Layer", "Cluster Layer", "Rotation Layer", "Invert Layer", "Logic Layer",
      "Source Layer" },
};

static int part;                        /* the PART sub-page, 0..3 */
static int partk_dens;                  /* E-H turned last with FUNC: its DENS (the popup) */
static int sw_shown;                    /* ticks left showing EUCL's ON/OFF as its name */
static int freeze_t1;                   /* FREEZE? asked for track freeze_t1 - 1; 0 none */
static int swallow_yes_release;
static int freeze_err;                  /* ticks left showing a failed freeze */
int euc_freeze(int t);                  /* glue.c */

/* MODE as a split (K_SPLIT): 0-3 locked with the first 1-4 parts enabled,
 * 4-7 boolean hearing part 1-4 */
static int split_get(int t)
{
    int i, n = 0;
    if (euc_get(t, EP_MODE) == PARTS_BOOLEAN)
        return 4 + euc_get(t, EP_LISTEN);
    for (i = 0; i < PARTS_N; i++)
        n += euc_get_part(t, i, EPP_EN);
    return n ? n - 1 : 0;
}

static void split_set(int t, int v)
{
    int i;
    euc_set(t, EP_MODE, v >= 4 ? PARTS_BOOLEAN : PARTS_LOCKED);
    euc_set(t, EP_LISTEN, v >= 4 ? v - 4 : 0);
    for (i = 0; i < PARTS_N; i++)
        euc_set_part(t, i, EPP_EN, v >= 4 || i <= v);
}

/* the parts in play: SYN1 again steps through these */
static int nparts(void)
{
    int v = split_get(pv_track());
    return v >= 4 ? v - 3 : v + 1;
}

static void part_clamp(void)
{
    if (part >= nparts())               /* the split shrank */
        part = 0;
}

/* E-H on EUCLID turn part k only while it is in play with a Euclid source */
static int partk_live(int t, int k)
{
    return k < nparts() && (euc_get(t, EP_MODE) != PARTS_BOOLEAN || euc_get_part(t, k, EPP_SRC) == PARTS_SRC_EUC);
}

static int raw_get(const struct pv_slot *b)
{
    if (b->kind == K_PART)
        return euc_get_part(pv_track(), part, b->param);
    if (b->kind == K_SPLIT)
        return split_get(pv_track());
    if (b->kind == K_MAIN)
        return euc_get(pv_track(), b->param);
    return 0;
}

static int get(const struct pv_slot *b)
{
    int t = pv_track();
    if (b->fmt == PV_F_FRAC && b->kind == K_MAIN)       /* the hits in a loop of the track */
        return euc_hits(t) << 8 | euc_tracks[t].len;
    if (b->kind == K_PART && b->param == EPP_DENS)      /* the pulses its offset adds */
        return euc_part_pulse_diff(t, part);
    if (b->fmt == PV_F_LEN) {                           /* steps over an even share, its length */
        int lens[PARTS_N], pulses[PARTS_N], i, n = nparts(), all = 0;
        euc_part_counts(t, lens, pulses);
        for (i = 0; i < n; i++)
            all += lens[i];
        return (lens[part] - (all + n / 2) / n) * 256 + lens[part];
    }
    if (b->fmt == PV_F_CLUS2) {                         /* the clustering it plays, the main's */
        int main = euc_get(t, EP_CLU), v = raw_get(b) + main;
        return main << 9 | (v < 0 ? 0 : v > GEN_ONE ? GEN_ONE : v);
    }
    return raw_get(b);
}

/* Does the slot apply in the track's mode? (else "-", and its knob does nothing) */
static int applies(const struct pv_slot *b)
{
    int boolean = euc_get(pv_track(), EP_MODE) == PARTS_BOOLEAN;
    if (b->kind == K_NONE)
        return 0;
    switch (b->when) {
    case A_LOCKED:  return !boolean;
    case A_BOOLEAN: return boolean;
    case A_BOOL24:  return boolean && part > 0;
    case A_EUC:     return !boolean || euc_get_part(pv_track(), part, EPP_SRC) == PARTS_SRC_EUC;
    }
    return 1;
}

static void add(const struct pv_slot *b, int steps)
{
    int t = pv_track(), v;
    if (b->kind == K_PARTK) {           /* a part in play, its Euclid source (BOOL: SRC EUC) */
        int k = b->param;
        if (!partk_live(t, k))
            return;
        partk_dens = pv_func_held;
        if (pv_func_held)
            euc_dens_step(t, k, steps);
        else
            euc_set_part(t, k, EPP_CLU, euc_get_part(t, k, EPP_CLU) + steps * b->mult);
        return;
    }
    if (!applies(b))
        return;
    if (b->fmt == PV_F_SWITCH && pv_func_held && steps < 0 && raw_get(b)) {
        freeze_t1 = t + 1;                   /* FUNC + off: ask first */
        return;
    }
    if (b->fmt == PV_F_SWITCH)
        sw_shown = PV_SW_TICKS;         /* the name shows the new state for a while */
    if (b->kind == K_SPLIT) {
        v = raw_get(b) + steps;
        split_set(t, v < 0 ? 0 : v > 7 ? 7 : v);
        return;
    }
    if (b->param == (b->kind == K_PART ? EPP_DENS : EP_DENS)) {   /* DENS: a pulse per step */
        euc_dens_step(t, b->kind == K_PART ? part : -1, steps);
        return;
    }
    if (b->fmt == PV_F_LEN) {           /* LEN: the next length every LEN_DETENTS detents */
        static int acc;
        if ((acc < 0) != (steps < 0))
            acc = 0;                    /* turned back: start over */
        acc += steps;
        if (acc / LEN_DETENTS)
            euc_len_step(t, part, acc / LEN_DETENTS);
        acc %= LEN_DETENTS;
        return;
    }
    v = raw_get(b) + steps * b->mult;
    if (b->kind == K_PART && b->param == EPP_SRC && v == PARTS_SRC_SR && !pv_register[0])
        v += steps < 0 ? -1 : 1;        /* no register installed (pvturing): no SR source */
    if (b->kind == K_PART)
        euc_set_part(t, part, b->param, v);    /* clamps */
    else
        euc_set(t, b->param, v);
}

static const char *euclid_label(const struct pv_slot *b)
{
    if (b->fmt != PV_F_SWITCH)
        return 0;
    if (freeze_err)
        return "ERROR";
    if (sw_shown)                       /* just turned: the new state */
        return raw_get(b) ? "ON" : "OFF";
    return 0;
}

static int euclid_key(int id, unsigned flags)
{
    int press = (flags & 1) && !(flags & 8);
    if (id == PV_KEY_YES && (freeze_t1 || swallow_yes_release)) {   /* ours, FUNC or not */
        if (press && freeze_t1) {
            if (euc_freeze(freeze_t1 - 1))
                freeze_err = PV_SW_TICKS;
            else
                sw_shown = PV_SW_TICKS; /* the switch's name shows OFF */
            freeze_t1 = 0;
            swallow_yes_release = 1;
        } else if (!(flags & 1)) {
            swallow_yes_release = 0;
        }
        pv_redraw();
        return 1;
    }
    if (freeze_t1 && press && id != PV_KEY_FUNC) {
        freeze_t1 = 0;                  /* NO or any other key: no freeze */
        pv_redraw();
        return id == PV_KEY_NO;
    }
    return 0;
}

static int euclid_turn(int n)
{
    if (!freeze_t1)
        return 0;
    if (n == 1)
        return 1;                       /* still turning EUCL (knob A): keep FREEZE? up */
    freeze_t1 = 0;                      /* another knob: no freeze, and the turn does nothing */
    return 1;
}

static void euclid_push(int i, int down, int func, int tap)
{
    if (down || !tap)
        return;
    int t = pv_track(), k;
    (void)func;
    if (i >= 4 && partk_live(t, i - 4)) {          /* E-H tapped: the split's offsets back to 0 */
        euc_set_part(t, i - 4, EPP_DENS, 0);
        euc_set_part(t, i - 4, EPP_CLU, 0);
    } else if (i == SLOT_DENS || i == SLOT_CLUS) {  /* DENS: 4/16, CLUS: Euclid; every split's too */
        euc_set(t, i == SLOT_DENS ? EP_DENS : EP_CLU, i == SLOT_DENS ? GEN_ONE / 4 : GEN_ONE / 2);
        for (k = 0; k < PARTS_N; k++)
            euc_set_part(t, k, i == SLOT_DENS ? EPP_DENS : EPP_CLU, 0);
    }
}

static void euclid_close(void)
{
    freeze_t1 = 0;
}

static int euclid_tick(int shown)
{
    int r = 0;
    if (sw_shown && !--sw_shown)
        r = 1;                          /* back to the switch's own name */
    if (freeze_err && !--freeze_err)
        r = 1;
    if (freeze_t1 && (!shown || pv_track() + 1 != freeze_t1)) {
        freeze_t1 = 0;                  /* the page, track or section moved on */
        r = 1;
    }
    return r;
}

/* The loop's steps in a row, VIEW's geometry: hit cells y0..y1; a 0 draws
 * its floor (y0, the baseline) only within steps s0..s1-1 (all, or the
 * part a PART page is on). -> the cell width; *x0 the first cell's left. */
static int cells(void *bmp, gen_mask m, int len, int y0, int y1, int *x0, int s0, int s1)
{
    int w = 128 / len, i;
    w = w > 8 ? 8 : w;
    *x0 = 64 - w * len / 2;
    for (i = 0; i < len; i++) {
        int x = *x0 + w * i, x1 = x + (w > 2 ? w - 2 : w - 1);
        if (m >> i & 1)
            FILLRECT(bmp, x, y0, x1, y1, 1);
        else if (i >= s0 && i < s1)
            FILLRECT(bmp, x, y0, x1 + (w > 2 ? 1 : 0), y0, 1);   /* a line under the part */
    }
    return w;
}

/* The pattern, under the knobs of EUCLID and PART (y 0..13): the loop as
 * it plays (euc_display_mask) and the playhead at the bottom. SPLT: the
 * parts' bounds as ticks through the row; BOOL: a row per part, 1 at the
 * top, the last the one heard. On a PART page only its part (sel; -1 none:
 * all) draws its baseline. */
static void draw_pattern(void *bmp, int sel)
{
    gen_mask rows[PARTS_N];
    const gen_mask *r;
    int t = pv_track(), len = euc_tracks[t].len, step = pv_playing() ? euc_now(t) : -1, w = 1, x0 = 0, n;
    len = len < 1 ? 1 : len > 64 ? 64 : len;
    n = euc_part_rows(t, rows);
    if (n) {
        int p = n == 1 ? 11 : n == 2 ? 5 : n == 3 ? 4 : 3, top = 13, k = 0;
        for (r = rows; r < rows + n; r++, top -= p, k++)
            w = cells(bmp, *r, len, top - (p - 2), top, &x0, 0, sel < 0 || k == sel ? len : 0);
    } else {
        int lens[PARTS_N], pulses[PARTS_N], k, at = 0, loop = 0, s0 = 0, s1 = sel < 0 ? len : 0;
        euc_part_counts(t, lens, pulses);
        for (k = 0; k < PARTS_N; k++) {
            if (k == sel)
                s0 = at, s1 = at + lens[k];
            at += lens[k];
        }
        loop = at;
        w = cells(bmp, euc_display_mask(t), len, 3, 12, &x0, s0, s1);
        for (k = 0, at = 0; k < PARTS_N && loop; k++) {   /* the bounds, in every repeat of the loop */
            int s;
            for (s = at; k && lens[k] && s < len; s += loop)
                FILLRECT(bmp, x0 + w * s - 1, 2, x0 + w * s - 1, 13, 1);
            at += lens[k];
        }
    }
    if (step >= 0)
        FILLRECT(bmp, x0 + w * step, 0, x0 + w * step + (w > 2 ? w - 2 : w - 1), 1, 1);
}

static void euclid_draw(void *bmp)
{
    if (freeze_t1) {
        TEXTBOX(bmp, FONT5, 64, 22, 1, 0, "XXXXXXXXXXXXXXXXXXXX", "FREEZE TO TRIGS?");
        TEXTBOX(bmp, FONT5, 64, 10, 1, 0, "XXXXXXXXXXXXXXXXXXXX", "YES / NO");
    } else {
        draw_pattern(bmp, -1);
    }
}

/* Split or layer k's popup value: DENS its hits (PV_F_FRAC), CLUS the
 * clustering it plays and the main's (PV_F_CLUS2). */
static void part_value(int k, int dens, int *fmt, int *v)
{
    int t = pv_track(), lens[PARTS_N], pulses[PARTS_N], main, c;
    if (dens) {
        euc_part_counts(t, lens, pulses);
        *fmt = PV_F_FRAC;
        *v = pulses[k] << 8 | (lens[k] & 0xff);
        return;
    }
    main = euc_get(t, EP_CLU);
    c = main + euc_get_part(t, k, EPP_CLU);
    *fmt = PV_F_CLUS2;
    *v = main << 9 | (c < 0 ? 0 : c > GEN_ONE ? GEN_ONE : c);
}

static const char *euclid_name(const struct pv_slot *b, int *fmt, int *v, int *n)
{
    int k = b->param, boolean = euc_get(pv_track(), EP_MODE) == PARTS_BOOLEAN;
    if (freeze_t1)
        return 0;                       /* FREEZE? asked: the turn changed nothing yet */
    if (b->kind != K_PARTK)
        return euclid_full[b - euclid_slot];
    if (!partk_live(pv_track(), k))
        return 0;                       /* not in play: the turn did nothing */
    part_value(k, partk_dens, fmt, v);
    *n = k + 1;
    return part_full[boolean][partk_dens ? 0 : 2];
}

static const char *part_name(const struct pv_slot *b, int *fmt, int *v, int *n)
{
    int i = b - part_slot;
    if (i >= 7)
        return 0;
    if (b->param == EPP_DENS || b->param == EPP_CLU)
        part_value(part, b->param == EPP_DENS, fmt, v);
    *n = part + 1;
    return part_full[euc_get(pv_track(), EP_MODE) == PARTS_BOOLEAN][i];
}

const struct pv_section sec_euclid = {
    .name = "EUCLID", .slot = euclid_slot, .rows = 1,   /* E-H: the pattern's place */
    .get = get, .add = add, .applies = applies, .label = euclid_label,
    .draw = euclid_draw, .key = euclid_key, .turn = euclid_turn, .push = euclid_push,
    .close = euclid_close, .tick = euclid_tick, .full = euclid_name, .per_step = 1, .page = 0,
};

static void part_title(void *bmp)
{
    part_clamp();
    TEXTBOX(bmp, FONT5, PV_TITLE_X, 57, 1, 0, "XXXXXXXXXX", "%s %d/%d",
            euc_get(pv_track(), EP_MODE) == PARTS_BOOLEAN ? "LAYER" : "SPLIT", part + 1, nparts());
}

static void part_draw(void *bmp)
{
    draw_pattern(bmp, part);
}

static int part_turn(int n)
{
    (void)n;
    part_clamp();
    return 0;
}

static void part_again(void)
{
    part = (part + 1) % nparts();       /* SYN1 again: the next active part */
}

const struct pv_section sec_part = {
    .name = "SPLIT", .slot = part_slot, .rows = 2,
    .get = get, .add = add, .applies = applies,
    .title = part_title, .draw = part_draw, .turn = part_turn, .again = part_again, .full = part_name,
    .per_step = 1, .page = 1,
};
