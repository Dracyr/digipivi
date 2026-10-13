/* SPDX-License-Identifier: GPL-2.0-or-later */
/* pvperform: scenes and macros (src/perform.c) on pvbase's audio-block
 * event (src/pv.h; docs/findings/perform.md), and the PERFORM page.
 *
 * Audio interrupt: perform_block, ev_render_params' handler: the engine on
 *   the block's words, nothing else.
 * UI task (the one writer of the engine's settings):
 *   Mod Menu (hold a track key) > PERFORM opens the page, the only place the
 *   mod takes keys (ev_key, after pvpunch's FX mode, before the SEQUENCER
 *   page; both are closed while it is open: docs/findings/perform.md).
 *   On the page:
 *     A-H             8 macros, 0..127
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
 *     FUNC + trig n   scene n to A
 *     trig n + YES    RECORD scene n: the sounds and the FX are remembered;
 *                     tweak on the stock pages (it plays as you go); back on
 *                     the page, trig n stores what changed as scene n's
 *                     locks and the sounds go back; NO cancels (they go back)
 *     trig n + NO     clear scene n
 *     trig n + LEVEL push   scene n's locks; LEVEL scrolls, A turns a lock's
 *                     interpolation (LIN, START, MID, END); YES or NO back
 *     LEVEL           the A/B crossfader (in SETUP: the macro); FUNC + LEVEL the DROP fade (steps)
 *     YES             JUMP / DROP;  LEVEL push: scope GLOBAL / PATTERN
 *     NO              back (list > setup > page); then the fader to 0 (and
 *                     DROP disarmed); then leaves the page
 *   PLAY, STOP, RECORD, FUNC, T1-T4, PTN, BANK (and the trig keys while one
 *   is held: a pattern), the arrows and FUNC + YES / NO (temp save, reload)
 *   stay stock's with the page open; a track-key hold is the page's (no Mod
 *   Menu over it); a page key or any other key leaves it and goes to the
 *   firmware. The scenes and macros
 *   sound on after it closes.
 *   GLOBAL: A, B and the fader stay over pattern changes. PATTERN: each
 *   pattern recalls its own.
 *   perform_leds (ev_key_leds, after pvpunch's: FX mode's keys first): on
 *   the page the trig keys show the scenes: B red, A green, the DROP armed
 *   red blinking with the active track's steps, a scene with locks grey;
 *   RECORD's scene yellow blinking, off the page too, and a REC badge on
 *   the stock pages (rec_badge).
 * Project data 'PVPF': the scenes, the macros' destinations, A, B, the
 *   fader, the fade, mode and scope, per-pattern assignments; the knobs are
 *   live, not saved. */
#include "dn1_144.h"
#include "pv.h"
#include "perform.h"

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

#define PARAMS_N 182                    /* DN_PARAM_DESC_TABLE: 182 records of 60 bytes */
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
#define SCENE_ROWS 4
#define SOUND_PARAMS 0x14               /* sound_struct: s16 slots 0..78 */

typedef void (*engine_set_fn)(int value, int track, int slot);
typedef void (*ledset_fn)(void *, int, int, int);
typedef int (*ledid_fn)(int);

#define IN_DDR(p) ((unsigned)(p) >= 0x40000000u && (unsigned)(p) < 0x48000000u)

enum { MODE_JUMP, MODE_DROP };
enum { SCOPE_GLOBAL, SCOPE_PATTERN };
enum { VIEW_MACRO, VIEW_SETUP, VIEW_LIST, VIEW_SCENE };

unsigned char perform_on;               /* the page is open (it takes the keys) */
unsigned char perform_view, perform_setup, perform_slot;   /* VIEW_*, the macro set up, its destination */
unsigned char perform_mode, perform_scope, perform_fade;   /* fade: steps */
unsigned char perform_armed1;           /* DROP: the scene that fires on the next bar + 1 */
unsigned char perform_rec1;             /* RECORD: the scene recorded + 1 */
unsigned perform_fires, perform_captures, perform_refused;  /* evidence */
static int ready, selecting, swallow_no_release;
static int dirty;                       /* the page changed: a redraw while it is shown */
static int wipe;                        /* the page closed: one redraw */
static int held1, held_used;            /* the trig key held + 1; a gesture used it */
static int last_pattern1, last_step1;   /* + 1; 0 none (the step: the master count) */
static unsigned last_pattern_ptr;
static int glide_from, glide_steps, glide_left;     /* DROP's fade, in steps */
static signed char acc[ENC_LEVEL + 1];  /* encoder counts toward a detent (|acc| < COUNTS) */
static short rec_snap[PERFORM_RECORDS][PERFORM_SLOTS];  /* RECORD: the sounds and the FX as it began */
static unsigned char pattern_ab[PATTERNS][3];           /* scope PATTERN: A + 1, B + 1, fader >> 4 */

/* PARAMS records are kept by id (0..PARAMS_N - 1, a byte), not by address.
 * The LIST: entry 0 NONE, then record ids; from list_fx on, the global FX */
static unsigned char list_id[LIST_MAX];
static int list_n, list_fx, list_pos, list_top, list_track;
static unsigned char slot_id1[2][PERFORM_SLOTS];        /* slot -> its record id + 1: [0] a voice's, [1] the FX's */
static unsigned short_dup[(PERFORM_SLOTS + 31) / 32];   /* bit s: its short name is in another group too */
static unsigned char list_old_track, list_old_slot1;
static signed char list_old_depth;
static int scene_shown, scene_pos, scene_top;           /* the SCENE view */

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
    return (const unsigned char *)DN_PARAM_DESC_TABLE + PR_SIZE * id;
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
        pattern_ab[p][0] = pattern_ab[p][1] = pattern_ab[p][2] = 0;
    perform_mode = MODE_JUMP;
    perform_scope = SCOPE_GLOBAL;
    perform_fade = 0;
    perform_armed1 = perform_rec1 = 0;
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
                    *(const unsigned *)DN_VOICE_STARTED_LAST;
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
    const int *voice_track = (const int *)DN_VOICE_TRACK;
    unsigned busy;
    if (ready && (busy = perform_plan()) != 0)
        perform_write(words, voice_track, sounding(words, voice_track, busy));
}

/* ---- the kit's words (RECORD) --------------------------------------------- */

/* the 79 words of record r (0-3: the Sound's, PERFORM_FX: the kit's FX), or 0 */
static unsigned char *words_of(int r)
{
    unsigned proj, sound, kit;
    if (r == PERFORM_FX) {
        kit = *(volatile unsigned *)DN_ENGINE_KIT;
        return IN_DDR(kit) ? (unsigned char *)kit + DN_ENGINE_KIT_FX : 0;
    }
    proj = *(volatile unsigned *)DN_PROJECT_PP;
    if (!IN_DDR(proj))
        return 0;
    sound = *(unsigned *)(proj + DN_PROJ_KITACTIVE_OFF + DN_KIT_SOUND0_OFF + DN_SOUND_OBJ_SIZE * r + DN_OBJ_DATA_OFF);
    return IN_DDR(sound) ? (unsigned char *)sound + SOUND_PARAMS : 0;
}

static void rec_begin(int n)
{
    unsigned char *w;
    int r, s;
    for (r = 0; r < PERFORM_RECORDS; r++) {
        w = words_of(r);
        for (s = 0; s < PERFORM_SLOTS; s++)
            rec_snap[r][s] = w ? (short)(w[2 * s] << 8 | w[2 * s + 1]) : 0;
    }
    perform_rec1 = (unsigned char)(n + 1);
}

/* RECORD ends: store what changed (store), and the sounds go back, in the
 * kit and in the engine (the stock setter a knob turn calls) */
static void rec_end(int store)
{
    unsigned char *w;
    int r, s, v, scene = perform_rec1 - 1;
    if (!perform_rec1)
        return;
    if (store)
        perform_lock_clear_scene(scene);
    for (r = 0; r < PERFORM_RECORDS; r++) {
        if (!(w = words_of(r)))
            continue;
        for (s = 0; s < PERFORM_SLOTS; s++) {
            v = (short)(w[2 * s] << 8 | w[2 * s + 1]);
            if (v == rec_snap[r][s])
                continue;
            if (store && slot_rec(r == PERFORM_FX, s)) {
                if (perform_lock_set(scene, r, s, v))
                    perform_captures++;
                else
                    perform_refused++;
            }
            w[2 * s] = (unsigned char)(rec_snap[r][s] >> 8);
            w[2 * s + 1] = (unsigned char)rec_snap[r][s];
            ((engine_set_fn)DN_ENGINE_SET)(rec_snap[r][s], r == PERFORM_FX ? 8 : r, s);
        }
    }
    perform_rec1 = 0;
    dirty = 1;
    wipe = !perform_on;                 /* off the page: the badge goes */
    perform_compile();
    pd_pack();
}

/* ---- the scenes ------------------------------------------------------------ */

static void assign(int a1, int b1)
{
    perform_assign(a1 - 1, b1 - 1);
    perform_compile();
    pd_pack();
}

/* DROP's scene on the bar, or a JUMP: A takes B, B the scene */
static void fire(int n)
{
    assign(perform_b1, n + 1);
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
    else if (!perform_dest_set(perform_setup, perform_slot, list_pos >= list_fx ? PERFORM_FX : list_track,
                               list_slot(list_pos), depth))
        perform_refused++;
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
    if (!keep) {                        /* as it was: it fitted then, so it fits */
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
    if (press && func)
        assign(n + 1, perform_b1);
    else if (press) {
        held1 = n + 1;
        held_used = 0;
        if (perform_rec1 == n + 1) {    /* RECORD: store */
            rec_end(1);
            held_used = 1;
        }
    } else if (held1 == n + 1) {
        held1 = 0;
        if (!held_used && !func) {
            if (perform_mode == MODE_DROP)
                perform_armed1 = (unsigned char)(n + 1);
            else
                assign(perform_a1, n + 1);
        }
    }
}

static void yes_key(void)
{
    if (held1) {                        /* trig n + YES: RECORD scene n */
        rec_end(0);
        rec_begin(held1 - 1);
        held_used = 1;
    } else if (perform_view == VIEW_LIST)
        list_close(1);
    else if (perform_view == VIEW_SCENE)
        perform_view = VIEW_MACRO;
    else {
        perform_mode = (unsigned char)!perform_mode;
        pd_pack();
    }
}

static void no_key(void)
{
    if (held1) {                        /* trig n + NO: clear scene n */
        perform_lock_clear_scene(held1 - 1);
        perform_compile();
        pd_pack();
        held_used = 1;
    } else if (perform_view == VIEW_LIST)
        list_close(0);
    else if (perform_view != VIEW_MACRO)
        perform_view = VIEW_MACRO;
    else if (perform_rec1)
        rec_end(0);                     /* RECORD cancelled: the sounds go back */
    else if (perform_fader > 0 || perform_armed1) {
        perform_fader = 0;
        glide_left = 0;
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
        if (held1) {                    /* trig n + LEVEL push: scene n's locks */
            scene_shown = held1 - 1;
            scene_pos = scene_top = 0;
            held_used = 1;
            perform_view = VIEW_SCENE;
        } else {
            perform_scope = (unsigned char)!perform_scope;
            pd_pack();
        }
    } else if (perform_view == VIEW_MACRO) {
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
    if (stock_stays(id, flags))
        return 0;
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

static void scene_turn(int n, int d)
{
    int count = perform_lock_count(scene_shown), i, k = detents(n, d);
    if (!k)
        return;
    if (n == ENC_LEVEL && count) {
        scene_pos += k;
        scene_pos = scene_pos < 0 ? 0 : scene_pos >= count ? count - 1 : scene_pos;
        if (scene_pos < scene_top)
            scene_top = scene_pos;
        if (scene_pos > scene_top + SCENE_ROWS - 1)
            scene_top = scene_pos - (SCENE_ROWS - 1);
    } else if (n == 1 && (i = perform_lock_index(scene_shown, scene_pos)) >= 0) {
        perform_lock_mode(i, perform_locks[i].mode + k);
        perform_compile();
        pd_pack();
    }
}

static void level_turn(int d)
{
    int f, k;
    if (pv_func_held) {                 /* the DROP fade, a step a detent */
        if ((k = detents(ENC_LEVEL, d)) != 0) {
            f = perform_fade + k;
            perform_fade = (unsigned char)(f < 0 ? 0 : f > FADE_MAX ? FADE_MAX : f);
        }
    } else {                            /* the fader: 1/256 a count */
        f = perform_fader + d * (PERFORM_FULL / 256);
        perform_fader = f < 0 ? 0 : f > PERFORM_FULL ? PERFORM_FULL : f;
        glide_left = 0;                 /* a hand on the fader wins */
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
    if (perform_view == VIEW_SCENE)
        scene_turn(n, d);
    else if (perform_view == VIEW_LIST && (n == ENC_LEVEL || n == perform_slot + 1)) {
        if ((k = detents(n, d)) != 0)
            list_scroll(pv_func_held ? k * LIST_ROWS : k);
    } else if (n == ENC_LEVEL && perform_view != VIEW_SETUP)
        level_turn(d);
    else if (perform_view == VIEW_MACRO || n == ENC_LEVEL) {  /* a macro (in its SETUP, LEVEL): a count a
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

/* a pattern change: scope PATTERN recalls the pattern's A, B and fader;
 * RECORD cancelled (the sounds changed under it). DROP stays armed: queued
 * with a pattern change, it lands on the same step, over the new pattern's
 * A and B (step_tick runs after) */
static void pattern_change(int n)
{
    if (perform_scope == SCOPE_PATTERN) {
        if (last_pattern1) {
            pattern_ab[last_pattern1 - 1][0] = perform_a1;
            pattern_ab[last_pattern1 - 1][1] = perform_b1;
            pattern_ab[last_pattern1 - 1][2] = (unsigned char)(perform_fader >> 4);
        }
        perform_assign(pattern_ab[n][0] - 1, pattern_ab[n][1] - 1);
        perform_fader = pattern_ab[n][2] << 4;
        perform_compile();
    }
    rec_end(0);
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
        pd_header();
        dirty = 1;
    }
}

void perform_tick(void *ctrl)
{
    if (!ready)
        init();
    pattern_tick();
    step_tick();
    if ((dirty && perform_on) || wipe) {
        *((unsigned char *)ctrl + 0x20) = 1;    /* a redraw */
        dirty = wipe = 0;
    }
}

/* a track key held: the page takes it (no Mod Menu over it, as FX mode) */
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

/* the top: A, the fader, B */
static void strip(void *bmp)
{
    FILLRECT(bmp, 0, 54, 127, 63, 1);
    FILLRECT(bmp, 1, 55, 126, 62, 0);
    scene_name(bmp, 2, 'A', perform_a1);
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

static void draw_scene(void *bmp)
{
    static const char *const mode_names[4] = { "LIN", "START", "MID", "END" };
    int count = perform_lock_count(scene_shown), k, y;
    TEXTF(bmp, FONT5, 2, 46, -1, "SCENE %d  %d LOCK%s   A: MODE", scene_shown + 1, count, count == 1 ? "" : "S");
    for (k = 0; k < SCENE_ROWS && scene_top + k < count; k++) {
        const struct perform_lock *e = &perform_locks[perform_lock_index(scene_shown, scene_top + k)];
        y = 37 - 9 * k;
        if (scene_top + k == scene_pos)
            frame_row(bmp, y);
        param_name(bmp, 4, y, e->track, e->slot);
        TEXTF(bmp, FONT5, 60, y, -1, "%d", e->value >> 8);
        TEXTF(bmp, FONT5, 92, y, -1, "%s", mode_names[e->mode & 3]);
    }
    if (!count)
        TEXTF(bmp, FONT5, 4, 30, -1, "EMPTY: TRIG + YES RECORDS");
}

static int dests(int m)
{
    int d, n = 0;
    for (d = 0; d < PERFORM_DESTS; d++)
        n += perform_dests[m][d].slot1 != 0;
    return n;
}

static void draw_macros(void *bmp)
{
    int i, x, y;
    for (i = 0; i < PERFORM_MACROS; i++) {
        x = 2 + 32 * (i & 3);
        y = i < 4 ? 33 : 11;
        TEXTF(bmp, FONT5, x, y + 6, -1, "M%d %d", i + 1, perform_knob[i]);
        FILLRECT(bmp, x, y + 2, x + 28, y + 4, 1);
        FILLRECT(bmp, x + 1, y + 3, x + 27, y + 3, 0);
        FILLRECT(bmp, x + 1, y + 3, x + 1 + 26 * perform_knob[i] / PERFORM_KNOB_MAX, y + 3, 1);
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

/* the mode line: JUMP/DROP, the scope, the fade, what is armed or recorded */
static void status(void *bmp)
{
    TEXTF(bmp, FONT5, 2, 46, -1, "%s %s F%d", perform_mode == MODE_DROP ? "DROP" : "JUMP",
          perform_scope == SCOPE_PATTERN ? "PTN" : "GLB", perform_fade);
    if (perform_armed1)
        TEXTF(bmp, FONT5, 56, 46, -1, ">%d", perform_armed1);
    if (perform_rec1)
        TEXTF(bmp, FONT5, 72, 46, -1, "REC%d", perform_rec1);
}

/* RECORD off the page: a badge over the stock pages' track box ("SYN 1",
 * left of the parameters; the title row above is drawn after ev_draw and
 * would hide it): "REC" and the scene, black on white */
static void rec_badge(void *bmp)
{
    FILLRECT(bmp, 0, 26, 17, 50, 0);
    TEXTF(bmp, FONT5, 3, 41, -1, "REC");
    TEXTF(bmp, FONT5, perform_rec1 < 10 ? 7 : 5, 31, -1, "%d", perform_rec1);
    FILLRECT(bmp, 1, 27, 16, 49, -1);
}

void perform_draw(void *bmp, void *ctrl)
{
    (void)ctrl;
    if (!perform_on) {
        if (perform_rec1)
            rec_badge(bmp);
        return;
    }
    FILLRECT(bmp, 0, 0, 127, 63, 0);    /* the page is ours */
    if (perform_view != VIEW_SETUP)     /* the setup is the stock MODULATION SETUP's, whole */
        strip(bmp);
    if (perform_view == VIEW_LIST)
        draw_list(bmp);
    else if (perform_view == VIEW_SCENE)
        draw_scene(bmp);
    else if (perform_view == VIEW_SETUP)
        draw_setup(bmp);
    else {
        status(bmp);
        draw_macros(bmp);
    }
}

/* ---- the trig keys' LEDs (UI task, pvbase's LED frame) -------------------- */
void perform_leds(void *mgr)
{
    int k, mode, colour, dark;
    if (!IN_DDR(mgr) || (!perform_on && !perform_rec1))
        return;
    dark = pv_playing() && (pv_clocks[pv_track()].last & 1);  /* a blink as the steps go */
    for (k = 0; k < 16; k++) {
        mode = DN_LED_MODE_ON;
        if (k + 1 == perform_rec1)
            mode = dark ? DN_LED_MODE_OFF : DN_LED_MODE_ON, colour = DN_LED_YELLOW;
        else if (!perform_on)
            continue;                   /* off the page: only RECORD's key */
        else if (k + 1 == perform_armed1)
            mode = dark ? DN_LED_MODE_OFF : DN_LED_MODE_ON, colour = DN_LED_RED;
        else if (k + 1 == perform_b1)
            colour = DN_LED_RED;
        else if (k + 1 == perform_a1)
            colour = DN_LED_GREEN;
        else if (perform_locked >> k & 1)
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
    if (seqpage_is_open())
        seqpage_close();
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

/* ---- project data 'PVPF' (core_projdata) ------------------------------------
 * 200 bytes, the room core leaves after pveuclid's, pvturing's and pvpunch's
 * blocks (docs/findings/perform.md). +0 version 1, +1 A + 1, +2 B + 1, +3 the
 * fader >> 4, +4 the fade, +5 mode | scope << 1, +6 locks n, +7 destinations
 * d, +8 patterns p, +9..11 0; then n locks of 4 bytes {scene << 4 | mode << 2
 * | track >> 1, (track & 1) << 7 | slot, value (2)}; d destinations of 3
 * {macro << 5 | dest << 3 | track, slot, depth}; p patterns of 4 {pattern, A
 * + 1, B + 1, fader >> 4} (scope PATTERN), as many as the room left holds.
 * Packed whenever something saved changes; a save copies it as it is. */
#define PD_SIZE 200
#define PD_HEADER 12
unsigned perform_pd_data[PD_SIZE / 4]; /* core copies this to/from the project */
unsigned perform_pd_loads, perform_pd_found;   /* evidence */

static int pack_locks(unsigned char *b, int o)
{
    int i;
    for (i = 0; i < PERFORM_LOCKS; i++) {
        const struct perform_lock *k = &perform_locks[i];
        if (!k->scene1)
            continue;
        b[o++] = (unsigned char)((k->scene1 - 1) << 4 | (k->mode & 3) << 2 | k->track >> 1);
        b[o++] = (unsigned char)((k->track & 1) << 7 | k->slot);
        b[o++] = (unsigned char)(k->value >> 8);
        b[o++] = (unsigned char)k->value;
    }
    return o;
}

static int pack_dests(unsigned char *b, int o)
{
    int m, d;
    for (m = 0; m < PERFORM_MACROS; m++)
        for (d = 0; d < PERFORM_DESTS; d++) {
            const struct perform_dest *e = &perform_dests[m][d];
            if (!e->slot1)
                continue;
            b[o++] = (unsigned char)(m << 5 | d << 3 | e->track);
            b[o++] = (unsigned char)(e->slot1 - 1);
            b[o++] = (unsigned char)e->depth;
        }
    return o;
}

/* the header's settings: what a fader turn changes */
static void pd_header(void)
{
    unsigned char *b = (unsigned char *)perform_pd_data;
    b[0] = 1;
    b[1] = perform_a1;
    b[2] = perform_b1;
    b[3] = (unsigned char)(perform_fader >> 4);
    b[4] = perform_fade;
    b[5] = (unsigned char)(perform_mode | perform_scope << 1);
}

static void pd_pack(void)
{
    unsigned char *b = (unsigned char *)perform_pd_data;
    int o, p, locks, n = 0;
    o = pack_locks(b, PD_HEADER);
    locks = (o - PD_HEADER) / PERFORM_LOCK_BYTES;
    o = pack_dests(b, o);
    b[6] = (unsigned char)locks;
    b[7] = (unsigned char)((o - PD_HEADER - locks * PERFORM_LOCK_BYTES) / PERFORM_DEST_BYTES);
    for (p = 0; p < PATTERNS && o + 4 <= PD_SIZE; p++)
        if (pattern_ab[p][0] || pattern_ab[p][1]) {
            b[o++] = (unsigned char)p;
            b[o++] = pattern_ab[p][0];
            b[o++] = pattern_ab[p][1];
            b[o++] = pattern_ab[p][2];
            n++;
        }
    pd_header();
    b[8] = (unsigned char)n;
    b[9] = b[10] = b[11] = 0;
    for (; o < PD_SIZE; o++)
        b[o] = 0;
}

static int unpack_locks(const unsigned char *b, int o, int n)
{
    int i, scene, track;
    for (i = 0; i < n && o + PERFORM_LOCK_BYTES <= PD_SIZE; i++, o += PERFORM_LOCK_BYTES) {
        scene = b[o] >> 4;
        track = (b[o] & 1) << 1 | b[o + 1] >> 7;
        if (perform_lock_set(scene, track, b[o + 1] & 0x7f, (short)(b[o + 2] << 8 | b[o + 3])))
            perform_lock_mode(perform_lock_find(scene, track, b[o + 1] & 0x7f), b[o] >> 2 & 3);
    }
    return o;
}

static int unpack_dests(const unsigned char *b, int o, int n)
{
    int i;
    for (i = 0; i < n && o + PERFORM_DEST_BYTES <= PD_SIZE; i++, o += PERFORM_DEST_BYTES)
        perform_dest_set(b[o] >> 5, b[o] >> 3 & 3, b[o] & 7, b[o + 1], (signed char)b[o + 2]);
    return o;
}

/* core: after a project's data is in RAM, or a new project (found 0) */
static void pd_loaded(int found)
{
    const unsigned char *b = (const unsigned char *)perform_pd_data;
    int i, o;
    if (!ready)
        init();
    else
        reset();
    perform_pd_loads++;
    perform_pd_found = (unsigned)found;
    if (found && b[0] == 1) {
        o = unpack_locks(b, PD_HEADER, b[6]);
        o = unpack_dests(b, o, b[7]);
        for (i = 0; i < b[8] && o + 4 <= PD_SIZE; i++, o += 4)
            if (b[o] < PATTERNS && b[o + 1] <= PERFORM_SCENES && b[o + 2] <= PERFORM_SCENES) {
                pattern_ab[b[o]][0] = b[o + 1];
                pattern_ab[b[o]][1] = b[o + 2];
                pattern_ab[b[o]][2] = b[o + 3];
            }
        perform_assign(b[1] - 1, b[2] - 1);
        perform_fader = b[3] << 4;
        perform_fade = b[4] > FADE_MAX ? FADE_MAX : b[4];
        perform_mode = b[5] & 1;
        perform_scope = b[5] >> 1 & 1;
    }
    perform_compile();
    last_pattern1 = 0;                  /* perform_tick takes the current pattern as it is */
    pd_pack();
}

const struct core_projdata perform_pd = { 0x50565046u /* 'PVPF' */, PD_SIZE, perform_pd_data, pd_loaded };
