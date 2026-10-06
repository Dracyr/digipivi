/* SPDX-License-Identifier: GPL-2.0-or-later */
/* seqpage: the SEQUENCER page, a full-screen page in "overlay mode". The page
 * knows nothing about how it is opened: adapters (sound.s, trigkey.c)
 * only call seqpage_open(). While open:
 *   ev_draw clears the composed frame and draws the whole page;
 *   ev_key takes only the page's keys: TRIG..LFO pick the section (FLTR
 *     again: the next active PART), NO closes (and its release is taken
 *     too), the encoder pushes A-H: held, their turns go 4x as fast; on
 *     SHIFT REG, PROB's (C) held writes 0 at the register's head (KILL). PLAY/STOP/RECORD, FUNC (a modifier), PAGE (the sequencer's
 *     trig page: the trig LEDs show it) and T1-T4 go to the firmware with
 *     the page open (a track key selects the track: the page
 *     follows it, seqp_tick redraws on a change of the active track). Any
 *     other key, and any key with FUNC held, closes the page and goes to the
 *     firmware: KEYBOARD, GLOBAL, the menus work at the first press;
 *   ev_enc takes every encoder: the slot's engine value += steps * mult
 *   (DENS: steps Euclid pulses, live_dens_step).
 *   FUNC held while EUCL is turned off asks FREEZE? (as the DN2's FUNC +
 *   Euclidean off): YES writes the loop into the track's trigs and turns
 *   EUCL off (le.c le_freeze); NO, any other key or a turn cancels.
 * The stock view underneath (the SOUND menu) stays where it was.
 * Nothing is drawn and no redraw is forced before the first key event.
 * Addresses per OS come from mod.json cflags (FILLRECT_AT, TEXTF_AT,
 * TEXTBOX_AT, FONT5_AT). Slot names follow src/live.h (LP_*). */

#include "seqpage.h"
#include "live.h"
#include "dn1_144.h"

#ifndef ACTIVE_TRACK_AT
#error ACTIVE_TRACK_AT (s32 active track 0..7) comes from mod.json
#endif
/* the engine is part of the same mod (live.c) */
#define ENGINE 1

#define KEY_FUNC_ 1
#define KEY_PLAY_ 11
#define KEY_STOP_ 12
#define KEY_REC_  10
#define KEY_YES_  13
#define KEY_NO_   14
#define KEY_PAGE_ 19
#define KEY_TRIG_ 20
#define KEY_LFO_  25
#define KEY_T1_   42
#define KEY_T4_   45
#define KEY_ENC_A_ 46                   /* encoder pushes A..H = 46..53 */
#define KEY_ENC_H_ 53
#define ENC_FAST  4                     /* steps per detent with the encoder pushed */
#define SLOT_PROB 2                     /* SHIFT REG C */
#define SLOT_CLUS 2                     /* EUCLID C */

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
 *   EUCLID (TRIG):    EUCL DENS CLUS MODE, E-H part 1-4's DENS (FUNC: CLUS;
 *                     a tap, a push with no turn, resets it to 0; a tap
 *                     on CLUS: 128, Euclid),
 *                     no text: the pattern below shows them (0.9: EUCL, the
 *                     track's ON, a switch as stock's, its name ON/OFF for a
 *                     second after a turn; DENS shows the loop's hits, e.g.
 *                     5/16; MODE is the split: SPLT1-4 parts one after
 *                     another, BOOL1-4 chained by their logic, hearing the
 *                     last; the pattern: SPLT the loop with the parts'
 *                     bounds, BOOL a row per part. No track ROT: a part's
 *                     own, SPLT1 for one over the whole loop)
 *   SHIFT REG (SYN1): P.MODE LEN PROB DLTA / RHO WIN ANCH SEED
 *   QUANTIZER (SYN2): PTCH SCAL MODE RNGE / FIFT KEY KBD - (PTCH: OFF, TRIG
 *                     generated trigs, REPL every trig: enum live_pitch)
 *                     (SCAL: our 8 scales or KBD, the default: the track's
 *                     keyboard scale; KEY, KBD: read only, the key the
 *                     melody is in and the keyboard's scale)
 *   PART n (FLTR):    DENS LEN CLUS ROT / INV LOGIC SRC - (part n's own
 *                     values, DENS as the part's pulses over its length;
 *                     SRC EUC, SR or TRK: the track's own trigs; FLTR again
 *                     steps through the active parts)
 * A value that does not apply in the track's MODE shows "-" and ignores
 * its knob: a part's LEN (locked only), LOGIC (boolean, parts 2-4), SRC
 * (boolean only), DENS and CLUS (a Euclid source only). CLUS draws a
 * slider: start-cluster left, Euclid at the middle tick, end-cluster right
 * (a part: the clustering it plays, the main's plus its offset). Part offsets show signed. RNGE is in octaves
 * (1-5 = 12-60 semitones). The octave is the track's NOTE (TRIG page), the
 * root the keyboard's ROOT (SCAL KBD with a keyboard scale) or the NOTE's;
 * FIFT a circle-of-fifths transpose on top; LEN (LP_LEN) is gone: the
 * track's length is used. Interval bits stay at 6.
 * SHIFT REG and VIEW draw the register's bits (newest left) at the step
 * playing; VIEW also the loop's generated trigs, the playhead and the note.
 * MUTATE: a placeholder (the page's own 0..127). */
enum { S_LOCAL, S_MAIN, S_PART, S_RANGE, S_NONE, S_INFO, S_SPLIT, S_PARTK };
enum { F_NUM, F_SIGNED, F_TEXT, F_NOTE, F_KBD, F_SWITCH, F_HITS, F_PULSES, F_CLUS };
enum { A_ANY, A_LOCKED, A_BOOLEAN, A_BOOL24, A_EUC };
struct slot {
    const char *name;
    unsigned char kind, param, mult, fmt, when, ntext;
    const char *const *text;
};
/* S_SPLIT: 0-3 = 1-4 locked parts (the first n enabled), 4-7 = boolean,
 * hearing part 1-4 */
static const char *const t_split[] = { "SPLT1", "SPLT2", "SPLT3", "SPLT4", "BOOL1", "BOOL2", "BOOL3", "BOOL4" };
static const char *const t_ptch[] = { "OFF", "TRIG", "REPL" };          /* enum live_pitch */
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
static const char *const t_src[] = { "EUC", "SR", "TRK" };          /* PARTS_SRC_* */
#define TXT(t) F_TEXT, A_ANY, sizeof(t) / sizeof(t[0]), t
#define NONE_ { "-", S_NONE, 0, 0, F_NUM, A_ANY, 0, 0 }
static const struct slot bound[4][8] = {
    {{"EUCL", S_MAIN, LP_ON, 1, F_SWITCH, A_ANY, 0, 0},
     {"DENS", S_MAIN, LP_DENS, 8, F_HITS, A_ANY, 0, 0},
     {"CLUS", S_MAIN, LP_CLU, 8, F_CLUS, A_ANY, 0, 0},
     {"MODE", S_SPLIT, 0, 1, TXT(t_split)},
     /* E-H: part 1-4's DENS, with FUNC its CLUS (no text: the pattern shows it) */
     {"", S_PARTK, 0, 8, F_NUM, A_ANY, 0, 0},
     {"", S_PARTK, 1, 8, F_NUM, A_ANY, 0, 0},
     {"", S_PARTK, 2, 8, F_NUM, A_ANY, 0, 0},
     {"", S_PARTK, 3, 8, F_NUM, A_ANY, 0, 0}},
    {{"P.MODE", S_MAIN, LP_P_MODE, 1, TXT(t_pmode)},
     {"LEN", S_MAIN, LP_SR_LEN, 1, F_NUM, A_ANY, 0, 0},
     {"PROB", S_MAIN, LP_SR_PROB, 8, F_NUM, A_ANY, 0, 0},
     {"DLTA", S_MAIN, LP_P_DELTA, 1, F_NUM, A_ANY, 0, 0},
     {"RHO", S_MAIN, LP_P_RHO, 1, F_NUM, A_ANY, 0, 0},
     {"WIN", S_MAIN, LP_P_WINDOW, 1, TXT(t_win)},
     {"ANCH", S_MAIN, LP_P_ANCHOR, 1, F_NUM, A_ANY, 0, 0},
     {"SEED", S_MAIN, LP_SR_SEED, 1, F_NUM, A_ANY, 0, 0}},
    {{"PTCH", S_MAIN, LP_PITCH, 1, TXT(t_ptch)},
     {"SCAL", S_MAIN, LP_P_SCALE, 1, TXT(t_scale)},
     {"MODE", S_MAIN, LP_P_MODAL, 1, F_NUM, A_ANY, 0, 0},
     {"RNGE", S_RANGE, LP_P_RANGE, 1, F_NUM, A_ANY, 0, 0},
     {"FIFT", S_MAIN, LP_P_FIFTHS, 1, F_SIGNED, A_ANY, 0, 0},
     {"KEY", S_INFO, 0, 0, F_NOTE, A_ANY, 0, 0},      /* the key played: base + root + FIFT */
     {"KBD", S_INFO, 1, 0, F_KBD, A_ANY, 0, 0},       /* the keyboard's scale */
     NONE_},
    {{"DENS", S_PART, LPP_DENS, 8, F_PULSES, A_EUC, 0, 0},
     {"LEN", S_PART, LPP_LEN, 64, F_SIGNED, A_LOCKED, 0, 0},
     {"CLUS", S_PART, LPP_CLU, 8, F_CLUS, A_EUC, 0, 0},
     {"ROT", S_PART, LPP_ROT, 1, F_SIGNED, A_ANY, 0, 0},
     {"INV", S_PART, LPP_INV, 1, F_NUM, A_ANY, 0, 0},
     {"LOGIC", S_PART, LPP_LOGIC, 1, F_TEXT, A_BOOL24, 7, t_logic},
     {"SRC", S_PART, LPP_SRC, 1, F_TEXT, A_BOOLEAN, 3, t_src},
     NONE_},
};
#define S_EUCLID 0
#define S_SHIFT 1                       /* the SHIFT REG section */
#define S_PARTS 3                       /* the PART section */
#define S_VIEW 5
static const char *const slot_name[2][8] = {
    {"-", "-", "-", "-", "-", "-", "-", "-"},
    {"TRK", "-", "-", "-", "-", "-", "-", "-"},
};

static int open_, section, part, value[6][8], acc[8];   /* part: the PART sub-page, 0..3 */
static int swallow_no_release, keys_seen, dirty;
static int sw_shown;                    /* ticks left showing a switch's ON/OFF as its name */
static unsigned char enc_held[8];       /* encoder pushes held */
static unsigned char enc_turned[8];     /* turned since its push (a push without a turn: a tap) */
static unsigned char enc_func[8];       /* FUNC was held at its push */
static int kill_track = -1;             /* the track PROB's push writes 0s on, -1 none */
static int func_held;                   /* FUNC is down (its key goes to the firmware) */
static int freeze_t = -1;               /* FREEZE? asked for this track, -1 none */
static int swallow_yes_release;
static int freeze_err;                  /* ticks left showing a failed freeze */
int le_freeze(int t);                   /* le.c */
#define SW_SHOW_TICKS 30                /* ~1 s of UI ticks */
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

static void kill_off(void)
{
    if (kill_track >= 0)
        live_set_write(kill_track, 0);
    kill_track = -1;
}

void seqpage_close(void)
{
    int i;
    open_ = 0;
    dirty = 1;
    for (i = 0; i < 8; i++)
        enc_held[i] = 0;
    kill_off();                         /* no write switch left on behind a closed page */
    freeze_t = -1;
}

int seqpage_is_open(void)
{
    return open_;
}

static int nparts(void);
static int track(void);

/* EUCLID E-H tapped: part k's DENS offset (clu: CLUS) back to 0, if the
 * knob would move it (slot_add's S_PARTK rule) */
static void part_reset(int k, int clu)
{
    int t = track();
    if (k < nparts() && (live_get(t, LP_MODE) != PARTS_BOOLEAN || live_get_part(t, k, LPP_SRC) == PARTS_SRC_EUC))
        live_set_part(t, k, clu ? LPP_CLU : LPP_DENS, 0);
}

int seqp_key(void *brain, void *ev)
{
    int id = *(int *)((char *)ev + 12);
    unsigned flags = *(unsigned *)((char *)ev + 16);
    int press = (flags & 1) && !(flags & 8);
    (void)brain;
    keys_seen = 1;
    if (id == KEY_FUNC_ && !(flags & 8))
        func_held = flags & 1;          /* open or not: a release is never missed */
    if (!open_) {
        if (swallow_no_release && id == KEY_NO_ && !(flags & 1)) {
            swallow_no_release = 0;     /* the closing NO's release */
            return 1;
        }
        return 0;
    }
    seqp_n_key++;
    if (id == KEY_YES_ && (freeze_t >= 0 || swallow_yes_release)) {   /* ours, FUNC or not */
        if (press && freeze_t >= 0) {
            if (le_freeze(freeze_t))
                freeze_err = SW_SHOW_TICKS;
            else
                sw_shown = SW_SHOW_TICKS;   /* the switch's name shows OFF */
            freeze_t = -1;
            swallow_yes_release = 1;
        } else if (!(flags & 1)) {
            swallow_yes_release = 0;
        }
        dirty = 1;
        return 1;
    }
    if (freeze_t >= 0 && press && id != KEY_FUNC_) {
        freeze_t = -1;                  /* NO or any other key: no freeze */
        dirty = 1;
        if (id == KEY_NO_)
            return 1;
    }
    if (id == KEY_PLAY_ || id == KEY_STOP_ || id == KEY_REC_ || id == KEY_FUNC_ || id == KEY_PAGE_)
        return 0;
    if (id >= KEY_T1_ && id <= KEY_T4_) {
        dirty = 1;
        return 0;                       /* stock selects the track */
    }
    if (id >= KEY_ENC_A_ && id <= KEY_ENC_H_) {   /* ours: no stock pop-up, no page change */
        if (!(flags & 8)) {                     /* not a key repeat */
            int n = id - KEY_ENC_A_;
            enc_held[n] = (unsigned char)(flags & 1);
            if (flags & 1) {
                enc_turned[n] = 0;
                enc_func[n] = (unsigned char)(func_held || (flags & 2));
            } else if (!enc_turned[n] && section == S_EUCLID && n >= 4) {
                part_reset(n - 4, enc_func[n]);     /* E-H tapped: DENS (FUNC: CLUS) back to 0 */
            } else if (!enc_turned[n] && section == S_EUCLID && n == SLOT_CLUS) {
                live_set(track(), LP_CLU, GEN_ONE / 2);     /* CLUS tapped: Euclid */
            }
            if (section == S_SHIFT && n == SLOT_PROB && (flags & 1) && kill_track < 0) {
                kill_track = track();
                live_set_write(kill_track, 1);
            } else if (n == SLOT_PROB && !(flags & 1)) {
                kill_off();
            }
            dirty = 1;
        }
        return 1;
    }
    if ((flags & 2) || !(id == KEY_NO_ || (id >= KEY_TRIG_ && id <= KEY_LFO_))) {
        if (press)                      /* not ours: stock's, at the first press */
            seqpage_close();
        return 0;
    }
    if (press) {
        if (id == KEY_NO_) {
            seqpage_close();
            swallow_no_release = 1;
        } else {
            if (id - KEY_TRIG_ == S_PARTS && section == S_PARTS)
                part = (part + 1) % nparts();   /* FLTR again: the next active part */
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

/* MODE as a split (S_SPLIT): 0-3 locked with the first 1-4 parts enabled
 * (an older save's enables: their count), 4-7 boolean hearing part 1-4 */
static int split_get(int t)
{
    int i, n = 0;
    if (live_get(t, LP_MODE) == PARTS_BOOLEAN)
        return 4 + live_get(t, LP_LISTEN);
    for (i = 0; i < PARTS_N; i++)
        n += live_get_part(t, i, LPP_EN);
    return n ? n - 1 : 0;
}

static void split_set(int t, int v)
{
    int i;
    live_set(t, LP_MODE, v >= 4 ? PARTS_BOOLEAN : PARTS_LOCKED);
    live_set(t, LP_LISTEN, v >= 4 ? v - 4 : 0);
    for (i = 0; i < PARTS_N; i++)
        live_set_part(t, i, LPP_EN, v >= 4 || i <= v);
}

/* the parts in play: FLTR steps through these */
static int nparts(void)
{
    int v = split_get(track());
    return v >= 4 ? v - 3 : v + 1;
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
    if (b->kind == S_SPLIT)
        return split_get(track());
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
    case A_EUC:     return !boolean || live_get_part(track(), part, LPP_SRC) == PARTS_SRC_EUC;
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
    if (b->kind == S_PARTK) {           /* a part in play, its Euclid source (BOOL: SRC EUC) */
        int t = track(), k = b->param, prm = func_held ? LPP_CLU : LPP_DENS;
        if (k < nparts() && (live_get(t, LP_MODE) != PARTS_BOOLEAN || live_get_part(t, k, LPP_SRC) == PARTS_SRC_EUC))
            if (prm == LPP_DENS)
                live_dens_step(t, k, steps);
            else
                live_set_part(t, k, prm, live_get_part(t, k, prm) + steps * b->mult);
        return;
    }
    if (!applies(b) || b->kind == S_INFO)
        return;
    if (b->fmt == F_SWITCH && func_held && steps < 0 && raw_get(b)) {
        freeze_t = track();             /* FUNC + off: ask first */
        return;
    }
    if (b->fmt == F_SWITCH)
        sw_shown = SW_SHOW_TICKS;       /* the name shows the new state for a while */
    if (b->kind == S_RANGE) {
        v = slot_get(i) + steps;
        live_set(track(), b->param, 12 * (v < 1 ? 1 : v > 5 ? 5 : v));
        return;
    }
    if (b->kind == S_SPLIT) {
        v = raw_get(b) + steps;
        split_set(track(), v < 0 ? 0 : v > 7 ? 7 : v);
        return;
    }
    if (b->fmt == F_HITS || b->fmt == F_PULSES) {     /* DENS: a pulse per step */
        live_dens_step(track(), b->kind == S_PART ? part : -1, steps);
        return;
    }
    v = raw_get(b) + steps * b->mult;
    if (b->kind == S_PART)
        live_set_part(track(), part, b->param, v);      /* clamps */
    else
        live_set(track(), b->param, v);
}

/* The key-LED frame (le.s le_view_leds), before the stock views: while the
 * page is open, its section's key lit and the other five section keys off,
 * so the stock page underneath cannot light them (the first setter wins). */
typedef void (*ledset_fn)(void *, int, int, int);

void seqp_leds(void *mgr)
{
    int i;
    if (!open_ || (unsigned)mgr < 0x40000000u || (unsigned)mgr >= 0x48000000u)
        return;
    for (i = 0; i < 6; i++)
        ((ledset_fn)DN_LED_SET)(mgr, DN_LED_PAGEKEY + i, i == section ? DN_LED_MODE_ON : DN_LED_MODE_OFF,
                                i == section ? DN_LED_RED : DN_LED_OFF);   /* stock: red */
}

int seqp_enc(void *brain, void *ev)
{
    int n = *(int *)((char *)ev + 12);
    int d = *(int *)((char *)ev + 16);
    (void)brain;
    if (!open_)
        return 0;
    seqp_n_enc++; seqp_last_enc = n; seqp_last_delta = d;
    if (part >= nparts())
        part = 0;
    if (freeze_t >= 0) {                /* a turn: no freeze, and the turn does nothing */
        freeze_t = -1;
        acc[n >= 1 && n <= 8 ? n - 1 : 0] = 0;
        dirty = 1;
        return 1;
    }
    if (n >= 1 && n <= 8) {
        /* digiemu sends 4 counts per detent: one step per 4 counts */
        acc[n - 1] += d;
        d = acc[n - 1] / 4;
        acc[n - 1] -= 4 * d;
        if (d) {
            slot_add(n - 1, enc_held[n - 1] ? d * ENC_FAST : d);   /* pushed: faster */
            enc_turned[n - 1] = 1;
        }
    }
    dirty = 1;
    return 1;
}

static int playing(void)
{
    return *(volatile unsigned *)TRANSPORT_AT == 1;
}

void seqp_tick(void *ctrl)
{
    static int shown = -1;              /* the track the page last showed */
    static unsigned shown_step;         /* SHIFT REG / VIEW: the step and loop drawn */
    if (open_ && track() != shown) {
        shown = track();
        dirty = 1;
    }
    if (sw_shown && !--sw_shown)
        dirty = 1;                      /* back to the switch's own name */
    if (freeze_err && !--freeze_err)
        dirty = 1;
    if (freeze_t >= 0 && (!open_ || track() != freeze_t || section != S_EUCLID)) {
        freeze_t = -1;                  /* the page, track or section moved on */
        dirty = 1;
    }
    if (open_ && (section == S_EUCLID || section == S_SHIFT || section == S_PARTS || section == S_VIEW)) {
        const struct live_track *tr = &live_tracks[track()];
        unsigned at = playing() ? tr->ck.last ^ tr->ck.parity << 8 : ~0u;
        if (at != shown_step) {         /* the register moved: redraw (only while open) */
            shown_step = at;
            dirty = 1;
        }
    }
    if (dirty && keys_seen) {
        *((unsigned char *)ctrl + 0x20) = 1;
        dirty = 0;
    }
}

/* The register's bits at the step playing, newest (bit 0) left, in a strip
 * at y0..y0+5 (y grows up the screen): a full cell for 1, its floor for 0.
 * -> the step, or -1. */
static int draw_sr(void *bmp, int t, int y0)
{
    struct gen_sr sr;
    int step = live_view(t, playing(), &sr), n = sr.length, w, x0, i;
    n = n < 1 ? 1 : n > 32 ? 32 : n;
    w = 124 / n;
    w = w > 8 ? 8 : w;
    x0 = 64 - w * n / 2;
    for (i = 0; i < n; i++) {
        int x = x0 + w * i;
        FILLRECT(bmp, x, y0, x + w - 2, (sr.bits >> i & 1) ? y0 + 5 : y0, 1);
    }
    return step;
}

/* VIEW, top down: the step and its note, the register's LEN and PROB, its
 * bits, the loop's generated trigs and the playhead under them */
static void draw_view(void *bmp)
{
    int t = track(), len = live_tracks[t].len, step, w, i;
    gen_mask m = live_display_mask(t);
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
        TEXTF(bmp, FONT5, 3, 44, -1, "%s  SEED %d", live_get(t, LP_ON) ? "STOPPED" : "OFF",
              live_get(t, LP_SR_SEED));
    else if (live_get(t, LP_PITCH)) {
        int note = live_note(t, step);
        TEXTF(bmp, FONT5, 3, 44, -1, "STEP %d/%d  %s%d", step + 1, len, t_pc[note % 12], note / 12);
    } else
        TEXTF(bmp, FONT5, 3, 44, -1, "STEP %d/%d  PTCH OFF", step + 1, len);
    TEXTF(bmp, FONT5, 3, 35, -1, "LEN %d  PROB %d", live_get(t, LP_SR_LEN), live_get(t, LP_SR_PROB));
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
 * it plays (live_display_mask) and the playhead at the bottom. SPLT: the
 * parts' bounds as ticks through the row; BOOL: a row per part, 1 at the
 * top, the last the one heard. On a PART page only its part (sel; -1 none:
 * all) draws its baseline. */
static void draw_pattern(void *bmp, int sel)
{
    gen_mask rows[PARTS_N];
    const gen_mask *r;
    struct gen_sr sr;
    int t = track(), len = live_tracks[t].len, step = live_view(t, playing(), &sr), w = 1, x0 = 0, n;
    len = len < 1 ? 1 : len > 64 ? 64 : len;
    n = live_part_rows(t, rows);
    if (n) {
        int p = n == 1 ? 11 : n == 2 ? 5 : n == 3 ? 4 : 3, top = 13, k = 0;
        for (r = rows; r < rows + n; r++, top -= p, k++)
            w = cells(bmp, *r, len, top - (p - 2), top, &x0, 0, sel < 0 || k == sel ? len : 0);
    } else {
        int lens[PARTS_N], pulses[PARTS_N], k, at = 0, loop = 0, s0 = 0, s1 = sel < 0 ? len : 0;
        live_part_counts(t, lens, pulses);
        for (k = 0; k < PARTS_N; k++) {
            if (k == sel)
                s0 = at, s1 = at + lens[k];
            at += lens[k];
        }
        loop = at;
        w = cells(bmp, live_display_mask(t), len, 3, 12, &x0, s0, s1);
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

/* CLUS: a slider 25 x 9 from y up, centred on x: the bars at its ends
 * (start-cluster left, end-cluster right) taller than the middle's
 * (Euclid), a line between, and the knob at v (0..256). */
static void draw_clus(void *bmp, int x, int y, int v)
{
    int k = x - 9 + (v < 0 ? 0 : v > 256 ? 256 : v) * 18 / 256;
    FILLRECT(bmp, x - 12, y, x - 12, y + 8, 1);
    FILLRECT(bmp, x + 12, y, x + 12, y + 8, 1);
    FILLRECT(bmp, x, y + 2, x, y + 6, 1);
    FILLRECT(bmp, x - 12, y + 4, x + 12, y + 4, 1);
    FILLRECT(bmp, k - 1, y + 1, k + 1, y + 7, 1);
}

/* An on/off switch as the stock pages draw one (FLT.T, PORT; read from a
 * stock screen): a rounded pill 17 x 9, x0 = x - 8, from y up (y grows up);
 * a round knob left (off) or right (on), and on, a bar filling the pill
 * left of the knob. */
static void draw_switch(void *bmp, int x, int y, int on)
{
    int x0 = x - 8, k = on ? x0 + 10 : x0 + 2;
    FILLRECT(bmp, x0 + 2, y, x0 + 14, y, 1);           /* the pill: bottom, top */
    FILLRECT(bmp, x0 + 2, y + 8, x0 + 14, y + 8, 1);
    FILLRECT(bmp, x0 + 1, y + 1, x0 + 1, y + 1, 1);    /* its rounded corners */
    FILLRECT(bmp, x0 + 15, y + 1, x0 + 15, y + 1, 1);
    FILLRECT(bmp, x0 + 1, y + 7, x0 + 1, y + 7, 1);
    FILLRECT(bmp, x0 + 15, y + 7, x0 + 15, y + 7, 1);
    FILLRECT(bmp, x0, y + 2, x0, y + 6, 1);            /* its sides */
    FILLRECT(bmp, x0 + 16, y + 2, x0 + 16, y + 6, 1);
    FILLRECT(bmp, k + 1, y + 2, k + 3, y + 6, 1);      /* the knob, round */
    FILLRECT(bmp, k, y + 3, k + 4, y + 5, 1);
    if (on) {                                          /* the bar, rounded alike */
        FILLRECT(bmp, x0 + 3, y + 2, x0 + 9, y + 6, 1);
        FILLRECT(bmp, x0 + 2, y + 3, x0 + 8, y + 5, 1);
    }
}

void seqp_draw(void *bmp, void *ctrl)
{
    int i, x, yl;
    (void)ctrl;
    if (!open_)
        return;
    if (part >= nparts())               /* the split shrank */
        part = 0;
    FILLRECT(bmp, 0, 0, 127, 63, 0);                   /* the whole frame is ours */
    FILLRECT(bmp, 0, 54, 127, 63, 1);                  /* title bar */
    FILLRECT(bmp, 1, 55, 126, 62, 0);
    TEXTF(bmp, FONT5, 3, 57, -1, "T%d", track() + 1);
    if (section == S_PARTS)
        TEXTBOX(bmp, FONT5, 64, 57, 1, 0, "XXXXXXXXXX", "PART %d/%d", part + 1, nparts());
    else
        TEXTBOX(bmp, FONT5, 64, 57, 1, 0, "XXXXXXXXXX", "%s", sec_name[section]);
    TEXTF(bmp, FONT5, 110, 57, -1, "%d/6", section + 1);
    if (section == S_VIEW)
        draw_view(bmp);
    else if (section == S_SHIFT)
        draw_sr(bmp, track(), 4);
    else if (section == S_EUCLID && freeze_t >= 0) {
        TEXTBOX(bmp, FONT5, 64, 22, 1, 0, "XXXXXXXXXXXXXXXXXXXX", "FREEZE TO TRIGS?");
        TEXTBOX(bmp, FONT5, 64, 10, 1, 0, "XXXXXXXXXXXXXXXXXXXX", "YES / NO");
    } else if (section == S_EUCLID || section == S_PARTS)
        draw_pattern(bmp, section == S_PARTS ? part : -1);
    for (i = 0; i < 8 && section != S_VIEW; i++) {
        const struct slot *b = slot_of(i);
        int v = slot_get(i);
        x = 16 + 32 * (i & 3);
        yl = (i < 4) ? 44 : 24;
        if (section == S_EUCLID && i >= 4)
            break;                      /* the pattern's place */
        if (b && b->fmt == F_SWITCH && freeze_err)
            TEXTBOX(bmp, FONT5, x, yl, 1, 0, "XXXXXX", "ERROR");
        else if (b && b->fmt == F_SWITCH && sw_shown)  /* just turned: the new state */
            TEXTBOX(bmp, FONT5, x, yl, 1, 0, "XXXXXX", "%s", v ? "ON" : "OFF");
        else if (section == S_SHIFT && i == SLOT_PROB && kill_track >= 0)
            TEXTBOX(bmp, FONT5, x, yl, 1, 0, "XXXXXX", "KILL");
        else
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
        else if (b && b->fmt == F_SWITCH)
            draw_switch(bmp, x, yl - 11, v);    /* clear of the name above */
        else if (b && b->fmt == F_CLUS)     /* a part's: the clustering it plays */
            draw_clus(bmp, x, yl - 11, b->kind == S_PART ? v + live_get(track(), LP_CLU) : v);
        else if (b && b->fmt == F_HITS)     /* the hits in a loop of the track */
            TEXTBOX(bmp, FONT5, x, yl - 9, 1, 0, "XXXXX", "%d/%d", live_hits(track()),
                    live_tracks[track()].len);
        else if (b && b->fmt == F_PULSES) { /* the part's pulses over its length */
            int lens[PARTS_N], pulses[PARTS_N];
            live_part_counts(track(), lens, pulses);
            TEXTBOX(bmp, FONT5, x, yl - 9, 1, 0, "XXXXX", "%d/%d", pulses[part], lens[part]);
        } else if (b && b->fmt == F_SIGNED && v > 0)
            TEXTBOX(bmp, FONT5, x, yl - 9, 1, 0, "XXXXX", "+%d", v);
        else
            TEXTBOX(bmp, FONT5, x, yl - 9, 1, 0, "XXXXX", "%d", v);
    }
#ifdef LE_TEST
    /* evidence in test builds: opens, selects, encoder events, last encoder and delta */
    TEXTF(bmp, FONT5, 2, 4, -1, "%s o%u s%u e%u E%u d%d", ENGINE ? "live" : "demo", seqp_n_open, seqp_n_select, seqp_n_enc,
          seqp_last_enc, seqp_last_delta);
#endif
}
