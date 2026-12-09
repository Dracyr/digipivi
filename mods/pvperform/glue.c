/* SPDX-License-Identifier: GPL-2.0-or-later */
/* pvperform: macros and scenes (src/perform.c) on core-dn1's audio-block
 * event (docs/findings/perform.md), and the PERFORM page.
 *
 * Audio interrupt: perform_block, ev_render_params' handler: the engine on
 *   the block's words, nothing else.
 * UI task (the one writer of the engine's settings):
 *   Mod Menu > PERFORM opens the page, the only place the
 *   mod takes keys (ev_key, after pvpunch's FX mode, before the SEQUENCER
 *   page; both are closed while it is open: docs/findings/perform.md).
 *   On the page:
 *     A-H             8 macros, 0..127: the base the scenes morph from
 *     A-H push        that macro's SETUP, as the stock MODULATION SETUP: A-D
 *                     destinations (a push or a turn opens the LIST), E-H
 *                     their depths (-128..127 parameter units at the knob's
 *                     top, as the stock controller pages), LEVEL the macro
 *     LIST            the stock controller destinations by name (PARAMS flag
 *                     0x200: SYN, FILTER, AMP, LFO1, LFO2), the global FX
 *                     (CHORUS, DELAY, REVERB, MASTER), and NONE; LEVEL or the
 *                     slot's knob scrolls, T1-T4 pick the track; the one
 *                     highlighted plays at once; YES keeps it, NO puts the
 *                     old one back
 *     trig n          scene n to B (JUMP), or armed (DROP): it lands where a
 *                     queued pattern change would (step_tick)
 *     trig n held     the macros as scene n sets them ("--" not set): A-H
 *                     turned set scene n's value (from the knob's), pushed
 *                     clear it; let go, the trig does nothing more
 *     trig n + NO     clear scene n
 *     LEVEL           the fader, the base to B (in SETUP: the macro);
 *                     FUNC + LEVEL the DROP fade (steps): from the scene it
 *                     leaves (on A while it fades) to the new one
 *     YES             JUMP / DROP;  LEVEL push: scope GLOBAL / PATTERN
 *     NO              back (list > setup > page); then the fader to 0 (and
 *                     DROP disarmed); then leaves the page
 *   PLAY, STOP, RECORD, FUNC, T1-T4, PTN, BANK (and the trig keys while one
 *   is held: a pattern), the arrows and FUNC + YES / NO (temp save, reload)
 *   stay stock's with the page open; a track-key hold is the page's (no Mod
 *   Menu over it); a page key or any other key leaves it and goes to the
 *   firmware. The scenes and macros
 *   sound on after it closes.
 *   GLOBAL: B and the fader stay over pattern changes. PATTERN: each
 *   pattern recalls its own.
 *   perform_leds (ev_key_leds, after pvpunch's: FX mode's keys first): on
 *   the page the trig keys show the scenes: B red, the DROP armed red
 *   blinking with the active track's steps, a scene that sets a macro grey,
 *   the scene held yellow.
 * Project data 'PVPF': the scenes, the macros' destinations, B, the fader,
 *   the fade, mode and scope, per-pattern assignments; the knobs are live,
 *   not saved (the kit saves the sound). */
#include "target/dn1_144.h"
#include "base/pv.h"
#include "base/overlay.h"
#include "perform/perform.h"
#include "base/assert.h"

#define KEY_PTN 4                       /* PTN, BANK: held, the trig keys pick a pattern */
#define KEY_BANK 5
#define KEY_RECORD 10
#define KEY_PLAY 11
#define KEY_STOP 12
#define KEY_UP 15                       /* the arrows: UP, DOWN, LEFT, RIGHT */
#define KEY_RIGHT 18
#define KEY_TRIG16 (DN_KEY_TRIG1 + 15)
#define KEY_T4 (DN_KEY_T1 + 3)
#define KEY_PUSH_A 46                   /* encoder pushes A-H 46..53, LEVEL 54 */
#define KEY_PUSH_H 53
#define KEY_PUSH_LEVEL 54
#define KEY_REPEAT 8                    /* flags: a key repeat */
#define ENC_LEVEL 9                     /* ev_enc: A-H 1..8, LEVEL 9 */
#define COUNTS 4                        /* encoder counts a detent (digiemu; the device: [O]) */
#define LED_GREY 21
#define PATTERNS 128
#define FADE_MAX 64                     /* DROP's fade, steps */

#define PARAMS_N 182                    /* fw_params: 182 records of 60 bytes */
#define PR_SIZE 60
#define PR_GROUP 0                      /* s32 */
#define PR_SLOT 4                       /* s32 */
#define PR_MIN 8                        /* s32 */
#define PR_MAX 12                       /* s32 */
#define PR_FLAGS 36                     /* s32; DN_MODFLAG_CTRL: a controller destination */
#define PR_LONG 40                      /* const char *: "Frequency" */
#define PR_GNAME 44                     /* "Filter" */
#define PR_SHORT 48                     /* "FREQ" */
#define LIST_MAX 112                    /* NONE, 66 synth entries, the FX's */
#define LIST_ROWS 5

typedef void (*ledset_fn)(void *, int, int, int);
typedef int (*ledid_fn)(int);

#define IN_DDR(p) ((unsigned)(p) >= 0x40000000u && (unsigned)(p) < 0x48000000u)

enum { MODE_JUMP, MODE_DROP };
enum { SCOPE_GLOBAL, SCOPE_PATTERN };
enum { VIEW_MACRO, VIEW_SETUP, VIEW_LIST };

unsigned char perform_on;               /* the page is open (it takes the keys) */
unsigned char perform_view, perform_setup, perform_slot;   /* VIEW_*, the macro set up, its destination */
unsigned char perform_mode, perform_scope, perform_fade;   /* fade: steps */
unsigned char perform_armed1;           /* DROP: the scene that fires on the next bar + 1 */
unsigned perform_fires;                 /* evidence */
static int ready, selecting, swallow_no_release;
static int func_held;                   /* FUNC is down */
static unsigned char last_popup, toast_arm;
static unsigned short stock_trigs;      /* trig keys whose press went to stock PTN/BANK */
static int dirty;                       /* the page changed: a redraw while it is shown */
static int wipe;                        /* the page closed: one redraw */
static int held1, held_used;            /* the trig key held + 1; a gesture used it */
static int last_pattern1, last_step1;   /* + 1; 0 none (the step: the master count) */
static unsigned last_pattern_ptr;
static int glide_from, glide_steps, glide_left;     /* DROP's fade, in steps */
static signed char acc[ENC_LEVEL + 1];  /* encoder counts toward a detent (|acc| < COUNTS) */
static unsigned char pattern_b[PATTERNS][2];            /* scope PATTERN: B + 1, fader >> 4 */

/* PARAMS records are kept by id (0..PARAMS_N - 1, a byte), not by address.
 * The LIST: entry 0 NONE, then record ids; from list_fx on, the global FX */
static unsigned char list_id[LIST_MAX];
static int list_n, list_fx, list_pos, list_top, list_track;
static unsigned char slot_id1[2][PERFORM_SLOTS];        /* slot -> its record id + 1: [0] a voice's, [1] the FX's */
static unsigned short_dup[(PERFORM_SLOTS + 31) / 32];   /* bit s: its short name is in another group too */
static unsigned char list_old_track, list_old_slot1;
static signed char list_old_depth;

static void pd_pack(void);
static void pd_header(void);

static int s32_at(const unsigned char *p)   /* unaligned, big-endian */
{
    return (int)((unsigned)p[0] << 24 | (unsigned)p[1] << 16 | (unsigned)p[2] << 8 | p[3]);
}

static const char *text_at(const unsigned char *rec, int off)
{
    unsigned p = rec ? (unsigned)s32_at(rec + off) : 0;
    return IN_DDR(p) ? (const char *)p : "?";
}

static const unsigned char *record(int id)
{
    return fw_params + PR_SIZE * id;
}

static int list_slot(int e)
{
    return s32_at(record(list_id[e]) + PR_SLOT);
}

/* slot s's record, [0] a voice's, [1] the FX's, or 0 */
static const unsigned char *slot_rec(int fx, int s)
{
    return (unsigned)s < PERFORM_SLOTS && slot_id1[fx][s] ? record(slot_id1[fx][s] - 1) : 0;
}

static int dup(int s)
{
    return (unsigned)s < PERFORM_SLOTS && short_dup[s >> 5] >> (s & 31) & 1;
}

static int synth_group(int g) { return g <= 3 || g == 13 || g == 14; }  /* SYN, FILTER, AMP, LFO1, LFO2 */
static int fx_group(int g) { return g >= 4 && g <= 7; }                  /* REVERB, DELAY, CHORUS, MASTER */

static int str_eq(const char *a, const char *b)
{
    int i;
    for (i = 0; i < 16 && a[i] && a[i] == b[i]; i++)
        ;
    return i == 16 || a[i] == b[i];
}

/* the list, in the stock pages' order of groups */
static void list_add(int group, int controller_only)
{
    int id, s;
    for (id = 0; id < PARAMS_N && list_n < LIST_MAX; id++) {
        const unsigned char *r = record(id);
        s = s32_at(r + PR_SLOT);
        if (s32_at(r + PR_GROUP) == group && (unsigned)s < PERFORM_SLOTS
            && (!controller_only || (s32_at(r + PR_FLAGS) & DN_MODFLAG_CTRL)))
            list_id[list_n++] = (unsigned char)id;
    }
}

/* the parameters' names, once (PARAMS is in flash) */
static void names(void)
{
    static const unsigned char order[] = { 0, 2, 1, 13, 14, 6, 5, 4, 7 };  /* SYN FILTER AMP LFO1 LFO2, CHORUS DELAY REVERB MASTER */
    int id, g, s, k, i, j;
    for (id = 0; id < PARAMS_N; id++) {
        const unsigned char *r = record(id);
        g = s32_at(r + PR_GROUP);
        s = s32_at(r + PR_SLOT);
        if ((unsigned)s >= PERFORM_SLOTS || !(synth_group(g) || fx_group(g)))
            continue;
        if (!slot_id1[fx_group(g)][s])
            slot_id1[fx_group(g)][s] = (unsigned char)(id + 1);
    }
    list_n = 1;                         /* 0: NONE */
    for (k = 0; k < 5; k++)
        list_add(order[k], 1);
    list_fx = list_n;
    for (; k < 9; k++)
        list_add(order[k], 0);
    for (i = 1; i < list_fx; i++)
        for (j = 1; j < list_fx; j++)
            if (i != j && str_eq(text_at(record(list_id[i]), PR_SHORT), text_at(record(list_id[j]), PR_SHORT))
                && (unsigned)(s = list_slot(i)) < PERFORM_SLOTS)
                short_dup[s >> 5] |= 1u << (s & 31);
}

/* the engine's ranges, from PARAMS */
static void ranges(void)
{
    int f, s;
    for (f = 0; f < 2; f++)
        for (s = 0; s < PERFORM_SLOTS; s++)
            if (slot_rec(f, s)) {
                perform_low[f][s] = (short)s32_at(slot_rec(f, s) + PR_MIN);
                perform_high[f][s] = (short)s32_at(slot_rec(f, s) + PR_MAX);
            }
}

/* the settings as a new project's; the ranges are set once, before the
 * first compile, as the interrupt reads them where it plans */
static void reset(void)
{
    int p;
    perform_clear();
    for (p = 0; p < PATTERNS; p++)
        pattern_b[p][0] = pattern_b[p][1] = 0;
    perform_mode = MODE_JUMP;
    perform_scope = SCOPE_GLOBAL;
    perform_fade = 0;
    perform_armed1 = 0;
    glide_left = 0;
}

static void init(void)
{
    names();
    perform_init();
    ranges();
    reset();
    perform_compile();
    ready = 1;
}

/* ---- the audio interrupt -------------------------------------------------- */
/* the voices the next mixes can hear, of those that play a track with ops (busy, bit r): a
 * note starts in this block or the last (the envelope has not seen it yet), or the amp
 * envelope is not settled near 0 (released or never started). A silent voice keeps the
 * firmware's words: its envelope scales whatever they make to nothing, and a note that starts
 * it again is in DN_BLOCK_STARTED a block before the mix hears it. */
static unsigned sounding(const short *words, const int *voice_track, unsigned busy)
{
    const int *env = (const int *)DN_AMP_ENV;
    unsigned mask = *(const unsigned *)((const char *)words - 2 * DN_BLOCK_VOICE0 + DN_BLOCK_STARTED) |
                    fw_gate_on;
    unsigned bit, t;
    for (bit = 1; bit < 1u << PV_VOICES; bit <<= 1, env += DN_AMP_ENV_SIZE / 4) {
        t = (unsigned)*voice_track++;
        if (t < PERFORM_TRACKS && busy >> t & 1 &&
            ((env[0] | DN_AMP_RELEASE) != DN_AMP_RELEASE || env[2] <= -DN_AMP_SILENT))   /* not idle, not released */
            mask |= bit;
    }
    return mask;
}

void perform_block(short *words)
{
    const int *voice_track = (const int *)fw_voice_track;
    unsigned busy;
    if (ready && (busy = perform_plan()) != 0)
        perform_write(words, voice_track, sounding(words, voice_track, busy));
}

/* ---- the scenes ------------------------------------------------------------ */

/* A and B: B is the header's (A, a fade's, is not saved) */
static void assign(int a1, int b1)
{
    perform_assign(a1 - 1, b1 - 1);
    perform_compile();
    pd_header();
}

/* the fade's end (or a hand on the fader): A, the scene it left, goes */
static void fade_end(void)
{
    glide_left = 0;
    if (perform_a1)
        assign(0, perform_b1);
}

/* DROP's scene on the bar, or a JUMP: B the scene; with a fade, from the
 * scene it leaves (on A meanwhile) */
static void fire(int n)
{
    assign(perform_fade ? perform_b1 : 0, n + 1);
    if (perform_fade) {
        perform_fader = 0;
        glide_from = 0;
        glide_steps = glide_left = perform_fade;
    } else
        perform_fader = PERFORM_FULL;
    perform_fires++;
    dirty = 1;
    pd_header();
}

/* ---- the LIST -------------------------------------------------------------- */

/* the entry of (track, slot), 0 NONE */
static int list_index(int track, int slot)
{
    int e = track == PERFORM_FX ? list_fx : 1, end = track == PERFORM_FX ? list_n : list_fx;
    for (; e < end; e++)
        if (list_slot(e) == slot)
            return e;
    return 0;
}

/* the entry highlighted plays (a preview); a new destination starts at depth 32 */
static void list_apply(void)
{
    const struct perform_dest *d = &perform_dests[perform_setup][perform_slot];
    int depth = d->slot1 && d->depth ? d->depth : 32;
    if (list_pos <= 0)
        perform_dest_set(perform_setup, perform_slot, 0, -1, 0);
    else
        perform_dest_set(perform_setup, perform_slot, list_pos >= list_fx ? PERFORM_FX : list_track,
                         list_slot(list_pos), depth);
    perform_compile();
}

static void list_open(int d)
{
    const struct perform_dest *e = &perform_dests[perform_setup][d];
    perform_slot = (unsigned char)d;
    list_old_track = e->track;
    list_old_slot1 = e->slot1;
    list_old_depth = e->depth;
    list_track = !e->slot1 || e->track == PERFORM_FX ? pv_track() : e->track;
    list_pos = e->slot1 ? list_index(e->track, e->slot1 - 1) : 0;
    list_top = list_pos > 2 ? list_pos - 2 : 0;
    perform_view = VIEW_LIST;
}

static void list_close(int keep)
{
    struct perform_dest *e = &perform_dests[perform_setup][perform_slot];
    if (!keep) {                        /* as it was */
        e->track = list_old_track;
        e->depth = list_old_depth;
        e->slot1 = list_old_slot1;
        perform_compile();
    }
    perform_view = VIEW_SETUP;
    pd_pack();
}

static void list_scroll(int d)
{
    list_pos += d;
    list_pos = list_pos < 0 ? 0 : list_pos >= list_n ? list_n - 1 : list_pos;
    if (list_pos < list_top)
        list_top = list_pos;
    if (list_pos > list_top + LIST_ROWS - 1)
        list_top = list_pos - (LIST_ROWS - 1);
    list_apply();
}

/* ---- the keys (UI task) ---------------------------------------------------- */

static void leave(void)
{
    if (perform_view == VIEW_LIST)
        list_close(0);
    perform_on = 0;
    held1 = 0;
    stock_trigs = 0;
    wipe = 1;                           /* the stock screen back */
}

/* the keys the firmware keeps with the page open (the page stays) */
static int stock_stays(int id, unsigned flags)
{
    return id == KEY_PLAY || id == KEY_STOP || id == KEY_RECORD || id == PV_KEY_FUNC
           || (id >= DN_KEY_T1 && id <= KEY_T4) || id == KEY_PTN || id == KEY_BANK
           || (id >= KEY_UP && id <= KEY_RIGHT)
           || ((flags & 2) && (id == PV_KEY_YES || id == PV_KEY_NO))
           || (selecting && id >= DN_KEY_TRIG1 && id <= KEY_TRIG16);
}

static void trig_key(int n, int press, int func)
{
    if (press && !func) {
        held1 = n + 1;
        held_used = 0;
    } else if (!press && held1 == n + 1) {
        held1 = 0;
        if (held_used)
            pd_pack();                  /* scene n edited */
        else if (!func && perform_mode == MODE_DROP)
            perform_armed1 = (unsigned char)(n + 1);
        else if (!func) {               /* JUMP: B the scene, the fader where it is */
            glide_left = 0;
            assign(0, n + 1);
        }
    }
}

/* trig n held: macro m's value in scene n (value -1: cleared); it plays at
 * once when the scene is on a side */
static void scene_edit(int m, int value)
{
    perform_scene_value(held1 - 1, m, value);
    perform_compile();
    held_used = 1;
}

static void yes_key(void)
{
    if (held1)
        held_used = 1;                  /* nothing with a trig held */
    else if (perform_view == VIEW_LIST)
        list_close(1);
    else {
        perform_mode = (unsigned char)!perform_mode;
        pd_pack();
    }
}

static void no_key(void)
{
    if (held1) {                        /* trig n + NO: clear scene n */
        perform_scene_clear(held1 - 1);
        perform_compile();
        held_used = 1;
    } else if (perform_view == VIEW_LIST)
        list_close(0);
    else if (perform_view != VIEW_MACRO)
        perform_view = VIEW_MACRO;
    else if (perform_fader > 0 || perform_armed1) {
        fade_end();
        perform_fader = 0;
        perform_armed1 = 0;
        pd_pack();
    } else {
        leave();
        swallow_no_release = 1;
    }
}

static void push_key(int n)
{
    if (n == KEY_PUSH_LEVEL - KEY_PUSH_A) {
        if (held1)
            held_used = 1;              /* nothing with a trig held */
        else {
            perform_scope = (unsigned char)!perform_scope;
            pd_pack();
        }
    } else if (perform_view == VIEW_MACRO && held1)
        scene_edit(n, -1);              /* trig n held: the macro cleared from scene n */
    else if (perform_view == VIEW_MACRO) {
        perform_setup = (unsigned char)n;
        perform_view = VIEW_SETUP;
    } else if (perform_view == VIEW_SETUP && n < PERFORM_DESTS)
        list_open(n);
    else if (perform_view == VIEW_LIST)
        list_close(1);
}

int perform_key(void *brain, void *ev)
{
    int id = *(int *)((char *)ev + DN_KEY_ID_OFF);
    unsigned flags = *(unsigned *)((char *)ev + DN_KEY_FLAGS_OFF);
    int press = flags & 1, repeat = (flags & KEY_REPEAT) != 0;
    (void)brain;
    if (!ready)
        init();
    if (id == PV_KEY_FUNC && !repeat)
        func_held = press;              /* on the page or not: a release is never missed */
    if ((id == KEY_PTN || id == KEY_BANK) && !repeat)
        selecting = press ? selecting | (1 << (id - KEY_PTN)) : selecting & ~(1 << (id - KEY_PTN));
    if (!perform_on) {
        if (swallow_no_release && id == PV_KEY_NO && !press) {
            swallow_no_release = 0;     /* the closing NO's release */
            return 1;
        }
        return 0;                       /* off the page: everything is stock's */
    }
    if (perform_view == VIEW_LIST && id >= DN_KEY_T1 && id <= KEY_T4) {
        if (press && !repeat) {         /* the LIST's track */
            list_track = id - DN_KEY_T1;
            list_apply();
            dirty = 1;
        }
        return 1;
    }
    if (id >= DN_KEY_TRIG1 && id <= KEY_TRIG16) {
        unsigned short bit = (unsigned short)(1u << (id - DN_KEY_TRIG1));
        if (selecting || pv_popup_up()) {
            if (!repeat)
                stock_trigs = press ? (unsigned short)(stock_trigs | bit)
                                    : (unsigned short)(stock_trigs & ~bit);
            return 0;                   /* PTN/BANK held or popup up: trig goes to stock */
        }
        if (!press && (stock_trigs & bit)) {
            stock_trigs = (unsigned short)(stock_trigs & ~bit);
            return 0;                   /* committing release of a PTN/BANK trig pick */
        }
        stock_trigs = (unsigned short)(stock_trigs & ~bit);
    }
    if (stock_stays(id, flags)) {
        if ((flags & 2) && press && !repeat && (id == PV_KEY_YES || id == PV_KEY_NO))
            toast_arm = 1;
        return 0;
    }
    if (id == PV_KEY_NO && pv_popup_up())
        return 0;                       /* let stock cancel the PTN/BANK popup */
    if (!((id >= DN_KEY_TRIG1 && id <= KEY_TRIG16) || id == PV_KEY_YES || id == PV_KEY_NO
          || (id >= KEY_PUSH_A && id <= KEY_PUSH_LEVEL))) {
        if (press && !repeat)           /* not ours: stock's, the page closed (a page key, a menu) */
            leave();
        return 0;
    }
    dirty = 1;
    if (repeat)
        return 1;
    if (id >= DN_KEY_TRIG1 && id <= KEY_TRIG16)
        trig_key(id - DN_KEY_TRIG1, press, (flags & 2) != 0);
    else if (!press)
        ;                               /* YES, NO, a push let go */
    else if (id == PV_KEY_YES)
        yes_key();
    else if (id == PV_KEY_NO)
        no_key();
    else
        push_key(id - KEY_PUSH_A);
    return 1;
}

/* a detent's worth of counts on encoder n, signed: the steps it makes */
static int detents(int n, int d)
{
    int k;
    acc[n] += d;
    k = acc[n] / COUNTS;
    acc[n] -= k * COUNTS;
    return k;
}

static void level_turn(int d)
{
    int f, k;
    if (func_held) {                 /* the DROP fade, a step a detent */
        if ((k = detents(ENC_LEVEL, d)) != 0) {
            f = perform_fade + k;
            perform_fade = (unsigned char)(f < 0 ? 0 : f > FADE_MAX ? FADE_MAX : f);
        }
    } else {                            /* the fader: 1/256 a count */
        f = perform_fader + d * (PERFORM_FULL / 256);
        perform_fader = f < 0 ? 0 : f > PERFORM_FULL ? PERFORM_FULL : f;
        fade_end();                     /* a hand on the fader wins */
    }
    pd_header();
}

int perform_enc(void *brain, void *ev)
{
    int n = *(int *)((char *)ev + DN_KEY_ID_OFF);
    int d = *(int *)((char *)ev + DN_KEY_FLAGS_OFF);
    int f, k;
    (void)brain;
    if (!perform_on || n < 1 || n > ENC_LEVEL)
        return 0;
    dirty = 1;
    if (perform_view == VIEW_LIST && (n == ENC_LEVEL || n == perform_slot + 1)) {
        if ((k = detents(n, d)) != 0)
            list_scroll(func_held ? k * LIST_ROWS : k);
    } else if (n == ENC_LEVEL && perform_view != VIEW_SETUP)
        level_turn(d);
    else if (perform_view == VIEW_MACRO && held1) {   /* trig n held: scene n's value, from the knob's */
        const unsigned char *v = perform_scene[held1 - 1];
        f = (perform_scene_set[held1 - 1] >> (n - 1) & 1 ? v[n - 1] : perform_knob[n - 1]) + d;
        scene_edit(n - 1, f < 0 ? 0 : f);
    } else if (perform_view == VIEW_MACRO || n == ENC_LEVEL) {  /* a macro (in its SETUP, LEVEL): a count a
                                                               * step, as the stock knobs feel */
        if (n == ENC_LEVEL)
            n = perform_setup + 1;
        f = perform_knob[n - 1] + d;
        perform_knob[n - 1] = (unsigned char)(f < 0 ? 0 : f > PERFORM_KNOB_MAX ? PERFORM_KNOB_MAX : f);
    } else if (perform_view == VIEW_SETUP && n > PERFORM_DESTS) {
        const struct perform_dest *e = &perform_dests[perform_setup][n - 1 - PERFORM_DESTS];
        if ((k = detents(n, d)) != 0 && e->slot1) {
            perform_dest_set(perform_setup, n - 1 - PERFORM_DESTS, e->track, e->slot1 - 1, e->depth + k);
            perform_compile();
            pd_pack();
        }
    } else if (perform_view == VIEW_SETUP)
        list_open(n - 1);               /* turning a destination opens its list */
    return 1;
}

/* ---- the tick (UI task) ----------------------------------------------------- */

/* a pattern change: scope PATTERN recalls the pattern's B and fader (a
 * fade ends). DROP stays armed: queued with a pattern change, it lands on
 * the same step, over the new pattern's B (step_tick runs after) */
static void pattern_change(int n)
{
    if (perform_scope == SCOPE_PATTERN) {
        if (last_pattern1) {
            pattern_b[last_pattern1 - 1][0] = perform_b1;
            pattern_b[last_pattern1 - 1][1] = (unsigned char)(perform_fader >> 4);
        }
        glide_left = 0;
        perform_assign(-1, pattern_b[n][0] - 1);
        perform_fader = pattern_b[n][1] << 4;
        perform_compile();
    }
    dirty = 1;
    pd_pack();
}

static void pattern_tick(void)
{
    unsigned ptr = *(volatile unsigned *)DN_PATDATA_PP;
    int n;
    if (!IN_DDR(ptr))
        return;
    n = s32_at((const unsigned char *)ptr + DN_PATDATA_CURPAT_OFF);
    if (n < 0 || n >= PATTERNS || (n + 1 == last_pattern1 && ptr == last_pattern_ptr))
        return;
    if (last_pattern1 && n + 1 != last_pattern1)
        pattern_change(n);
    last_pattern1 = n + 1;
    last_pattern_ptr = ptr;
}

static int u16_at(const unsigned char *p)
{
    return p[0] << 8 | p[1];
}

/* DROP fires where a queued pattern change lands (OS 1.44, perform.md):
 * where the master count wraps (the pattern's length, per-track mode's
 * master length) and, in per-track mode, every CHG master steps. With INF
 * and CHG OFF nothing lands: every 16 master steps. */
static int switch_step(int count)
{
    unsigned ptr = *(volatile unsigned *)DN_PATDATA_PP;
    const unsigned char *ps;
    int change;
    if (!count)
        return 1;
    if (!IN_DDR(ptr))
        return 0;
    ps = (const unsigned char *)ptr + DN_PATDATA_SETTINGS_OFF;
    if (ps[DN_PS_SCALE_MODE] != 1)
        return 0;                       /* the count wraps at the length */
    change = u16_at(ps + DN_PS_CHANGE);
    if (change > 1)
        return count % change == 0;
    return u16_at(ps + DN_PS_LENGTH) <= 1 && (count & 15) == 0;
}

/* DROP fires on a switch step; its fade moves a master step at a time.
 * The firmware moves the master count (and switches the pattern with it)
 * just before that step's fires, so the tick sees each step once. */
static void step_tick(void)
{
    int count = *(volatile unsigned short *)DN_MASTER_COUNT;
    if (!pv_playing()) {
        last_step1 = 0;                 /* PLAY starts the count at 0: a new step */
        return;
    }
    if (count + 1 == last_step1)
        return;
    last_step1 = count + 1;
    if (perform_armed1 && switch_step(count)) {
        fire(perform_armed1 - 1);
        perform_armed1 = 0;
    } else if (glide_left > 0) {
        glide_left--;
        perform_fader = glide_from + (PERFORM_FULL - glide_from) * (glide_steps - glide_left) / glide_steps;
        if (!glide_left)
            fade_end();                 /* at B: the scene it left goes from A */
        pd_header();
        dirty = 1;
    }
}

void perform_tick(void *ctrl)
{
    if (!ready)
        init();
    pv_popup = (unsigned char)(perform_on && pv_popup_up());    /* read only on the page */
    pattern_tick();
    step_tick();
    if (perform_on) {
        if (pv_popup != last_popup) {
            last_popup = pv_popup;
            dirty = 1;
        }
        if (toast_arm && !pv_toast_up()) {
            toast_arm = 0;
            dirty = 1;
        }
    }
    if ((dirty && perform_on) || wipe) {
        *((unsigned char *)ctrl + 0x20) = 1;    /* a redraw */
        dirty = wipe = 0;
    }
}

/* a track key held: the page takes it (no Mod Menu over it) */
int perform_hold(void *brain, void *ev, int track)
{
    (void)brain; (void)ev; (void)track;
    return perform_on;
}

/* ---- the screen (UI task, ev_draw; y grows upward, 63 the top row) --------- */

/* the top row's "A3", "B--" */
static void scene_name(void *bmp, int x, char side, int scene1)
{
    if (scene1)
        TEXTF(bmp, FONT5, x, 57, -1, "%c%d", side, scene1);
    else
        TEXTF(bmp, FONT5, x, 57, -1, "%c--", side);
}

/* the top: the base (or a fade's A), the fader, B */
static void strip(void *bmp)
{
    FILLRECT(bmp, 0, 54, 127, 63, 1);
    FILLRECT(bmp, 1, 55, 126, 62, 0);
    if (perform_a1)
        scene_name(bmp, 2, 'A', perform_a1);
    else
        TEXTF(bmp, FONT5, 2, 57, -1, "BASE");
    scene_name(bmp, 104, 'B', perform_b1);
    FILLRECT(bmp, 20, 57, 100, 60, 1);
    FILLRECT(bmp, 21, 58, 99, 59, 0);
    FILLRECT(bmp, 21, 58, 21 + 78 * perform_fader / PERFORM_FULL, 59, 1);
}

static const char *slot_short(int fx, int s)
{
    return text_at(slot_rec(fx, s), PR_SHORT);
}

static char lower(char c)
{
    return c >= 'A' && c <= 'Z' ? (char)(c + 32) : c;
}

/* "1:FREQ"; "1:f.ATK" where the short name is in two groups; "D:FDBK" an FX */
static void param_name(void *bmp, int x, int y, int track, int slot)
{
    const char *g;
    if (track == PERFORM_FX) {
        g = text_at(slot_rec(1, slot), PR_GNAME);
        TEXTF(bmp, FONT5, x, y, -1, "%c:%s", g[0], slot_short(1, slot));
    } else if (dup(slot)) {
        g = text_at(slot_rec(0, slot), PR_GNAME);
        TEXTF(bmp, FONT5, x, y, -1, "%d:%c.%s", track + 1, lower(g[0] == 'L' ? g[3] : g[0]), slot_short(0, slot));
    } else
        TEXTF(bmp, FONT5, x, y, -1, "%d:%s", track + 1, slot_short(0, slot));
}

static void dest_name(void *bmp, int x, int y, int m, int d)
{
    const struct perform_dest *e = &perform_dests[m][d];
    if (!e->slot1)
        TEXTF(bmp, FONT5, x, y, -1, "--");
    else
        param_name(bmp, x, y, e->track, e->slot1 - 1);
}

static void frame_row(void *bmp, int y)
{
    FILLRECT(bmp, 0, y - 2, 127, y + 6, 1);
    FILLRECT(bmp, 1, y - 1, 126, y + 5, 0);
}

static void draw_list(void *bmp)
{
    int i, e, y;
    TEXTF(bmp, FONT5, 2, 46, -1, "M%d DEST %d   TRACK %d", perform_setup + 1, perform_slot + 1, list_track + 1);
    for (i = 0; i < LIST_ROWS && list_top + i < list_n; i++) {
        e = list_top + i;
        y = 37 - 8 * i;
        if (e == list_pos)
            frame_row(bmp, y);
        if (e == 0)
            TEXTF(bmp, FONT5, 4, y, -1, "NONE");
        else
            TEXTF(bmp, FONT5, 4, y, -1, "%s%s: %s", e >= list_fx ? "FX " : "", text_at(record(list_id[e]), PR_GNAME),
                  text_at(record(list_id[e]), PR_LONG));
    }
}

static int dests(int m)
{
    int d, n = 0;
    for (d = 0; d < PERFORM_DESTS; d++)
        n += perform_dests[m][d].slot1 != 0;
    return n;
}

/* the macros: the knobs, or (a trig held) the values of its scene, "--"
 * where it sets none */
static void draw_macros(void *bmp)
{
    int i, x, y, v, set;
    for (i = 0; i < PERFORM_MACROS; i++) {
        x = 2 + 32 * (i & 3);
        y = i < 4 ? 33 : 11;
        set = !held1 || perform_scene_set[held1 - 1] >> i & 1;
        v = held1 ? perform_scene[held1 - 1][i] : perform_knob[i];
        if (set)
            TEXTF(bmp, FONT5, x, y + 6, -1, "M%d %d", i + 1, v);
        else
            TEXTF(bmp, FONT5, x, y + 6, -1, "M%d --", i + 1);
        FILLRECT(bmp, x, y + 2, x + 28, y + 4, 1);
        FILLRECT(bmp, x + 1, y + 3, x + 27, y + 3, 0);
        if (set)
            FILLRECT(bmp, x + 1, y + 3, x + 1 + 26 * v / PERFORM_KNOB_MAX, y + 3, 1);
        if (dests(i) > 1)
            TEXTF(bmp, FONT5, x, y - 6, -1, "%d DEST", dests(i));
        else
            dest_name(bmp, x, y - 6, i, 0);
    }
}

/* a group's name over a destination: SYN, FLTR, ... (PARAMS' group id) */
static const char *group_short(int fx, int slot)
{
    static const char *const names[15] = { "SYN", "AMP", "FLTR", "", "REV", "DEL", "CHO", "MST",
                                           "", "", "", "", "", "LFO1", "LFO2" };
    const unsigned char *r = slot_rec(fx, slot);
    unsigned g = r ? (unsigned)s32_at(r + PR_GROUP) : 15;
    return g < 15 && *names[g] ? names[g] : text_at(r, PR_GNAME);
}

/* The stock MODULATION SETUP's sprites, which the firmware builds at boot:
 * vectors of 28-byte sprites (a std::vector's first word: its start) */
#define SPRITE(vec, i) ((const void *)(*(const char *const *)(vec) + 28 * (i)))

/* a dial, centred on (x, y): stock's frames 12..84, -135 to +135 degrees,
 * from a value 0..0x7f00 (docs/findings/perform.md, "The setup page") */
static void dial(void *bmp, int x, int y, int v)
{
    v = v < 0 ? 0 : v > 0x7f00 ? 0x7f00 : v;
    fw_blit(bmp, SPRITE(DIALS_AT, (72 * v + 0x3f80) / 0x7f00 + 12), x, y, 1);
}

/* the macro's SETUP, laid out as the stock MODULATION SETUP: the macro's
 * level (LEVEL turns it) on the left, then destinations 1-4 in columns
 * (A-D pick one, E-H its depth): the track and group, the parameter, a
 * dial, the depth */
static void draw_setup(void *bmp)
{
    int i, x, y, v = perform_knob[perform_setup];
    TEXTBOX(bmp, FONT5, 64, 57, 1, 0, "XXXXXXXXXXXXXXXXX", "MACRO %d SETUP", perform_setup + 1);
    fw_blit(bmp, SPRITE(METERS_AT, 15 * v / PERFORM_KNOB_MAX), 1, 7, 0);    /* stock's level meter */
    TEXTBOX(bmp, FONT5, 8, 0, 1, 0, "XXX", "%d", v);
    for (i = 0; i < PERFORM_DESTS; i++) {
        const struct perform_dest *e = &perform_dests[perform_setup][i];
        x = 31 + 28 * i;                /* stock's columns */
        for (y = 1; y < 50; y += 2)     /* a dotted rule */
            FILLRECT(bmp, x - 14, y, x - 14, y, 1);
        if (!e->slot1)
            TEXTBOX(bmp, FONT5, x, 34, 1, 0, "XXXXX", "---");
        else if (e->track == PERFORM_FX) {
            TEXTBOX(bmp, FONT5, x, 34, 1, 0, "XXXXX", "FX %s", group_short(1, e->slot1 - 1));
            TEXTBOX(bmp, FONT5, x, 26, 1, 0, "XXXXX", "%s", slot_short(1, e->slot1 - 1));
        } else {
            TEXTBOX(bmp, FONT5, x, 34, 1, 0, "XXXXX", "%d %s", e->track + 1, group_short(0, e->slot1 - 1));
            TEXTBOX(bmp, FONT5, x, 26, 1, 0, "XXXXX", "%s", slot_short(0, e->slot1 - 1));
        }
        dial(bmp, x, 15, e->depth * 128 + 0x3f80);
        TEXTBOX(bmp, FONT5, x, 0, 1, 0, "XXXXX", e->depth > 0 ? "+%d" : "%d", e->depth);
    }
}

/* the mode line: JUMP/DROP, the scope, the fade, what is armed; a trig
 * held: its scene */
static void status(void *bmp)
{
    if (held1) {
        TEXTF(bmp, FONT5, 2, 46, -1, "SCENE %d", held1);
        return;
    }
    TEXTF(bmp, FONT5, 2, 46, -1, "%s %s F%d", perform_mode == MODE_DROP ? "DROP" : "JUMP",
          perform_scope == SCOPE_PATTERN ? "PTN" : "GLB", perform_fade);
    if (perform_armed1)
        TEXTF(bmp, FONT5, 56, 46, -1, ">%d", perform_armed1);
}

void perform_draw(void *bmp, void *ctrl)
{
    int pop, tst;
    (void)ctrl;
    if (!perform_on)
        return;
    pop = pv_popup_save(bmp);
    tst = toast_arm ? pv_toast_save(bmp) : 0;
    FILLRECT(bmp, 0, 0, 127, 63, 0);    /* the page is ours */
    if (perform_view != VIEW_SETUP)     /* the setup is the stock MODULATION SETUP's, whole */
        strip(bmp);
    if (perform_view == VIEW_LIST)
        draw_list(bmp);
    else if (perform_view == VIEW_SETUP)
        draw_setup(bmp);
    else {
        status(bmp);
        draw_macros(bmp);
    }
    if (tst)
        pv_toast_restore(bmp);
    if (pop)
        pv_popup_restore(bmp);
}

/* ---- the trig keys' LEDs (UI task, core-dn1's LED frame) ------------------ */
void perform_leds(void *mgr)
{
    int k, mode, colour, dark;
    if (!IN_DDR(mgr) || !perform_on || selecting || pv_popup)
        return;
    dark = pv_playing() && (sq_clock[pv_track()].last & 1);  /* a blink as the steps go */
    for (k = 0; k < 16; k++) {
        mode = DN_LED_MODE_ON;
        if (k + 1 == held1)
            colour = DN_LED_YELLOW;     /* the scene edited */
        else if (k + 1 == perform_armed1)
            mode = dark ? DN_LED_MODE_OFF : DN_LED_MODE_ON, colour = DN_LED_RED;
        else if (k + 1 == perform_b1)
            colour = DN_LED_RED;
        else if (perform_used >> k & 1)
            colour = LED_GREY;
        else
            mode = DN_LED_MODE_OFF, colour = DN_LED_OFF;
        ((ledset_fn)DN_LED_SET)(mgr, ((ledid_fn)DN_LED_OF_KEY)(k), mode, colour);
    }
}

/* ---- the Mod Menu entry (core_menu) ---------------------------------------- */
static void menu_open(void *brain, void *ev, int track)
{
    (void)brain; (void)ev; (void)track;
    if (!ready)
        init();
    if (PV_HAVE(seqpage_is_open) && seqpage_is_open())
        seqpage_close();                /* dulcarnon's SEQUENCER page */
    perform_on = 1;
    perform_view = VIEW_MACRO;
    held1 = 0;
    dirty = 1;
}

/* its icon in the Mod Menu's grid (core-dn1 2.3+), 16 rows, bit 15 the left:
 * three faders over a crossfader */
static const unsigned short perform_icon[16] = {
    0x2108, 0x2108, 0x27c8, 0x27c8, 0x2108, 0xf908, 0xf908, 0x213e,
    0x213e, 0x2108, 0x2108, 0x0000, 0xffff, 0x8381, 0x8381, 0xffff
};

const struct core_menu_item perform_menu = { "PERFORM", menu_open, CORE_MENU_ICON, perform_icon };

/* ---- project data 'PVPF' (core_projdata, CORE_PROJDATA_VARIABLE) ------------
 * Up to 212 bytes (4-byte variable length word + 208 bytes payload, core-dn1
 * 4.2+: an empty project saves 56 bytes, freeing room in the 472-byte ELKP
 * gap), a bit stream, most significant bit first:
 * version 2 (8 bits); B + 1 (5), the fader >> 4 (8), the fade (7), mode (1),
 * scope (1); patterns p (8); the 32 destinations, macro by macro, each its
 * slot + 1 (7) and, routed, its track (3) and depth (8); the 16 scenes, each
 * the macros it sets (8) and their values (7 each); then p patterns {pattern
 * (7), B + 1 (5), fader >> 4 (8)} (scope PATTERN), as many as the room left
 * holds. All the rest fits whatever is set: 205 bytes at most (212 with the
 * 4-byte length word). Packed whenever something saved changes; a save copies
 * only perform_pd_data[0] bytes. Legacy fixed-size v2 blocks (without the
 * 4-byte length prefix) load too; v1 loads as a new project's. */
#define PD_HDR 4                        /* 4-byte CORE_PROJDATA_VARIABLE length word */
#define PD_SIZE (PD_HDR + 208)
#define PD_BITS (8 * PD_SIZE)
#define PD_VERSION 2
#define PD_AT_HEADER (8 * PD_HDR + 8)   /* the bits pd_header rewrites */
#define PD_AT_PATTERNS (8 * PD_HDR + 30)
#define PD_AT_DESTS (8 * PD_HDR + 38)
#define PD_PATTERN_BITS 20
unsigned perform_pd_data[PD_SIZE / 4]; /* core copies this to/from the project */
unsigned perform_pd_loads, perform_pd_found;   /* evidence */

/* n bits (n <= 16) of v at bit *at, moved on: a byte's worth at a time */
static void put(unsigned v, int n, int *at)
{
    unsigned char *b = (unsigned char *)perform_pd_data;
    int k, shift;
    unsigned mask;
    while (n > 0) {                     /* at most 3 bytes */
        k = 8 - (*at & 7);
        k = k < n ? k : n;
        shift = 8 - (*at & 7) - k;
        mask = ((1u << k) - 1) << shift;
        b[*at >> 3] = (unsigned char)((b[*at >> 3] & ~mask) | ((v >> (n - k)) << shift & mask));
        *at += k;
        n -= k;
    }
}

static unsigned get(int n, int *at, int limit)
{
    const unsigned char *b = (const unsigned char *)perform_pd_data;
    unsigned v = 0;
    int k;
    while (n > 0 && *at < limit) {      /* at most 3 bytes */
        k = 8 - (*at & 7);
        k = k < n ? k : n;
        v = v << k | (b[*at >> 3] >> (8 - (*at & 7) - k) & ((1u << k) - 1));
        *at += k;
        n -= k;
    }
    return v;
}

/* the header's settings: what a fader turn changes */
static void pd_header(void)
{
    int at = PD_AT_HEADER;
    put(perform_b1, 5, &at);
    put((unsigned)perform_fader >> 4, 8, &at);
    put(perform_fade, 7, &at);
    put(perform_mode, 1, &at);
    put(perform_scope, 1, &at);
}

static void pd_pack(void)
{
    unsigned char *b = (unsigned char *)perform_pd_data;
    int at = PD_AT_DESTS, end, m, d, n, p, i;
    for (i = 0; i < PD_SIZE / 4; i++)
        perform_pd_data[i] = 0;
    b[PD_HDR] = PD_VERSION;
    for (m = 0; m < PERFORM_MACROS; m++)
        for (d = 0; d < PERFORM_DESTS; d++) {
            const struct perform_dest *e = &perform_dests[m][d];
            put(e->slot1, 7, &at);
            if (e->slot1) {
                put(e->track, 3, &at);
                put((unsigned char)e->depth, 8, &at);
            }
        }
    for (n = 0; n < PERFORM_SCENES; n++) {
        put(perform_scene_set[n], 8, &at);
        for (m = 0; m < PERFORM_MACROS; m++)
            if (perform_scene_set[n] >> m & 1)
                put(perform_scene[n][m], 7, &at);
    }
    PV_ASSERT(at <= PD_BITS);
    for (p = n = 0; p < PATTERNS && at + PD_PATTERN_BITS <= PD_BITS; p++)
        if (pattern_b[p][0] || pattern_b[p][1]) {
            put((unsigned)p, 7, &at);
            put(pattern_b[p][0], 5, &at);
            put(pattern_b[p][1], 8, &at);
            n++;
        }
    end = at;
    at = PD_AT_PATTERNS;
    put((unsigned)n, 8, &at);
    pd_header();
    perform_pd_data[0] = (unsigned)(((end + 7) >> 3) + 3) & ~3u;
    PV_ASSERT(perform_pd_data[0] >= PD_HDR + 4u && perform_pd_data[0] <= PD_SIZE);
}

/* core: after a project's data is in RAM, or a new project (found 0) */
static void pd_loaded(int found)
{
    const unsigned char *b = (const unsigned char *)perform_pd_data;
    int off = -1, at, limit, m, d, n, p, i, slot1, track, b1, fader, patterns;
    if (!ready)
        init();
    else
        reset();
    perform_pd_loads++;
    perform_pd_found = (unsigned)found;
    if (found) {
        if (perform_pd_data[0] >= PD_HDR + 4u && perform_pd_data[0] <= PD_SIZE && b[PD_HDR] == PD_VERSION)
            off = PD_HDR;
        else if (b[0] == PD_VERSION)
            off = 0;                    /* legacy fixed-size 208-byte block */
    }
    if (off >= 0) {
        at = 8 * off + 8;
        limit = off ? PD_BITS : 8 * (PD_SIZE - PD_HDR);
        b1 = (int)get(5, &at, limit);
        fader = (int)get(8, &at, limit) << 4;
        n = (int)get(7, &at, limit);
        perform_fade = (unsigned char)(n > FADE_MAX ? FADE_MAX : n);
        perform_mode = (unsigned char)get(1, &at, limit);
        perform_scope = (unsigned char)get(1, &at, limit);
        patterns = (int)get(8, &at, limit);
        for (m = 0; m < PERFORM_MACROS; m++)
            for (d = 0; d < PERFORM_DESTS; d++)
                if ((slot1 = (int)get(7, &at, limit)) != 0) {
                    track = (int)get(3, &at, limit);
                    perform_dest_set(m, d, track, slot1 - 1, (signed char)get(8, &at, limit));
                }
        for (n = 0; n < PERFORM_SCENES; n++) {
            i = (int)get(8, &at, limit);
            for (m = 0; m < PERFORM_MACROS; m++)
                if (i >> m & 1)
                    perform_scene_value(n, m, (int)get(7, &at, limit));
        }
        for (i = 0; i < patterns && at + PD_PATTERN_BITS <= limit; i++) {
            p = (int)get(7, &at, limit);
            n = (int)get(5, &at, limit);
            pattern_b[p][0] = (unsigned char)(n <= PERFORM_SCENES ? n : 0);
            pattern_b[p][1] = (unsigned char)get(8, &at, limit);
        }
        perform_assign(-1, b1 <= PERFORM_SCENES ? b1 - 1 : -1);
        perform_fader = fader;
    }
    perform_compile();
    last_pattern1 = 0;                  /* perform_tick takes the current pattern as it is */
    pd_pack();
}

const struct core_projdata perform_pd = { 0x50565046u /* 'PVPF' */, PD_SIZE | CORE_PROJDATA_VARIABLE,
                                          perform_pd_data, pd_loaded };
