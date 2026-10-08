/* SPDX-License-Identifier: GPL-2.0-or-later */
/* pvpunch: 16 performance effects on the trig keys (src/punch.c) on
 * pvbase's fire filters (src/pv.h; docs/findings/punch.md).
 *
 * Interrupt level (pvbase's step fires, every track): the handlers of
 *   ev_fire_step, ev_fire_word, ev_fire_cond, ev_fire_notes, ev_fire_vel and
 *   ev_fire_locks. They read the transport and call punch.c, nothing else;
 *   while stopped they reset the engine and change nothing.
 * UI task (the one writer of punch_want and punch_conf):
 *   Mod Menu "PUNCH FX" (hold a track key) turns FX mode on.
 *   punch_key (ev_key, before the SEQUENCER page), in FX mode:
 *     trig n held           effect n while held, on the tracks in play
 *     FUNC + trig n         latch / release effect n
 *     FUNC + T1-T4          a track in or out of the mask (saved per pattern)
 *     T1-T4 held            those tracks in play while held, the mask's
 *                           inverted: in play = mask ^ held (a one-off pick)
 *     MIDI                  T1-T4 address the MIDI tracks / the synth tracks
 *     TRIG ... LFO          peek: the stock page shows, its knobs work; the
 *                           trig keys, T1-T4 and MIDI stay FX mode's
 *     NO                    back a step: a peek closes; else panic, every
 *                           effect released; NO with nothing on leaves FX
 *                           mode
 *     YES                   quantize: step -> beat -> bar (big on screen
 *                           for ~1 s, then under the tracks)
 *     MIDI, T1-T4 (and their releases) are FX mode's: the firmware's MIDI
 *     mode and active track stay as they were. PTN or BANK held: the trig
 *     keys are stock's, so patterns can be picked.
 *   punch_hold (ev_hold): a track key held alone (core-dn1
 *     counts a hold only when no other key went down since it did: a hold
 *     that pressed an effect stays a one-off pick) leaves FX mode, latches
 *     playing on, and lets core open the Mod Menu.
 *   punch_tick (ev_tick): a pattern change releases the latches and loads
 *     the pattern's mask (project data 'PVPU'); a change of what the screen
 *     shows asks for a redraw.
 *   punch_draw (ev_draw, after the SEQUENCER page): FX mode's screen: the 8
 *     tracks in two 2x2 groups (in play: filled; the group T1-T4 address:
 *     outlined twice) over the quantize; PUNCH FX over a legend of the trig
 *     keys' effects (running: inverted); with no track in play or held, a
 *     hint (inverted while an effect is wanted). Peeking, or out of FX mode
 *     with latches playing: a small FX tag in the stock header.
 *   punch_leds (ev_key_leds, before the stock views: the first setter wins),
 *     in FX mode: the trig keys: held effects blink with the active track's
 *     steps (solid while stopped), latched ones are solid red, the others
 *     grey while a track is in play, dark while none. T1-T4: the group they
 *     address, synth blue, MIDI purple; half while the track is in play, full
 *     while an effect is on (held or latched) and it is in play, off out of
 *     play. MIDI: white while T1-T4 address the MIDI tracks (as stock's). */
#include "dn1_144.h"
#include "pv.h"
#include "punch.h"
#include "pvassert.h"

#define KEY_MIDI 2                      /* digiemu devices/digitone.toml: 2 = MIDI */
#define KEY_PTN 4                       /* PTN, BANK: held, the trig keys stay stock's */
#define KEY_BANK 5
#define KEY_TRIG16 (DN_KEY_TRIG1 + 15)
#define KEY_T4 (DN_KEY_T1 + 3)
#define KEY_REPEAT 8                    /* flags: a key repeat */
#define LED_GREY 21
#define PATTERNS 128
#define GROUP 4                         /* tracks T1-T4 address: synth 0-3, MIDI 4-7 */

/* parameter slots (the synth's PARAMS table; docs/findings/punch.md) */
#define SLOT_DELAY_SEND 74
#define SLOT_FEEDBACK 23

typedef void (*ledset_fn)(void *, int, int, int);
typedef int (*ledid_fn)(int);

#define IN_DDR(p) ((unsigned)(p) >= 0x40000000u && (unsigned)(p) < 0x48000000u)

unsigned char punch_mode;               /* FX mode on */
unsigned char punch_peek;               /* in FX mode, a stock page shows (a page key) */
unsigned char punch_midi;               /* T1-T4 address the MIDI tracks */
unsigned char punch_selecting;          /* PTN / BANK held (bits 0 / 1) */
unsigned char punch_mask;               /* the pattern's tracks, bit t */
unsigned char punch_held_tracks;        /* tracks whose key is held (one-off) */
unsigned short punch_held, punch_latched;   /* punch_want = held | latched */
unsigned punch_frames, punch_panics;    /* evidence */
static int ready;                       /* settings and masks set (UI task) */
static int last_pattern1;               /* the pattern the mask is of + 1; 0 none */
static unsigned last_pattern_ptr;
static unsigned char key_track1[GROUP]; /* T1-T4: the track its hold put in play + 1 */
static unsigned shown;                  /* what the screen shows, as one word (redraw on a change) */
static int quant_shown;                 /* ticks left showing the quantize big (YES) */

static unsigned char pattern_masks[PATTERNS];   /* empty (0) by default */

static int playing(void)
{
    return *(volatile unsigned *)DN_TRANSPORT_STATE == 1;
}

static void init(void)
{
    int p;
    punch_init();
    punch_conf.dub_slot = SLOT_DELAY_SEND;
    punch_conf.dev_slot = SLOT_FEEDBACK;    /* FM shock */
    for (p = 0; p < PATTERNS; p++)
        pattern_masks[p] = 0;
    ready = 1;
}

/* the engine's inputs from the keys */
static void apply(void)
{
    punch_want = (unsigned short)(punch_held | punch_latched);
    punch_conf.tracks = (unsigned char)(punch_mask ^ punch_held_tracks);
}

/* ---- the fire filters (interrupt level) --------------------------------- */

int punch_ev_step(int t, int step, int len)
{
    if (!ready)
        return step;
    if (!playing()) {                   /* the step prepared at STOP: as stock */
        punch_stop();
        return step;
    }
    return punch_step(t, step, len);
}

unsigned punch_ev_word(int t, int step, int first, unsigned word)
{
    (void)step;
    if (!ready || !playing())
        return word;
    return punch_word(t, word, first);
}

int punch_ev_cond(int t, int step, int pass)
{
    (void)step;
    return ready ? punch_cond(t, pass) : pass;
}

const signed char *punch_ev_notes(int t, int step, const signed char *notes, const unsigned char *trk)
{
    const signed char *n;
    (void)step;
    if (!ready)
        return notes;
    n = punch_notes(t, notes, trk[DN_TR_KB_ROOT]);
    return n ? n : notes;
}

int punch_ev_vel(int t, int step, int v)
{
    (void)step;
    return ready ? punch_velocity(t, v) : v;
}

int punch_ev_locks(int t, int step, struct pv_lock *out, int room)
{
    int n = 0, v;
    (void)step;
    if (!ready)
        return 0;
    if (n < room && (v = punch_lock(t, punch_conf.dub_slot, -1)) != -1) {
        out[n].slot = punch_conf.dub_slot;
        out[n++].value = (short)v;
    }
    if (n < room && (v = punch_lock(t, punch_conf.dev_slot, -1)) != -1) {
        out[n].slot = punch_conf.dev_slot;
        out[n++].value = (short)v;
    }
    return n;
}

/* ---- the keys (UI task) ------------------------------------------------- */

static void pd_pack(void);

static void mask_toggle(int t)
{
    punch_mask ^= (unsigned char)(1u << t);
    if (last_pattern1 >= 1 && last_pattern1 <= PATTERNS)
        pattern_masks[last_pattern1 - 1] = punch_mask;
    pd_pack();
}

/* leave FX mode: the latches and the mask stay (they play on), what the
 * keys held is let go, since their releases will go to the firmware */
static void leave(void)
{
    int k;
    punch_mode = 0;
    punch_peek = 0;
    punch_held = 0;
    punch_held_tracks = 0;
    for (k = 0; k < GROUP; k++)
        key_track1[k] = 0;
    apply();
}

/* NO: a peek closes; else release every effect held or latched; with
 * nothing on, leave FX mode */
static void back(void)
{
    if (punch_peek)
        punch_peek = 0;
    else if (punch_latched || punch_held) {
        punch_latched = punch_held = 0;
        punch_panics++;
        apply();
    } else
        leave();
}

/* T1-T4 (k): FUNC + press toggles the track in the mask; a press without
 * FUNC puts it in play (inverted) until its release */
static void track_key(int k, int press, int func)
{
    int t = k + (punch_midi ? GROUP : 0);
    if (press && func)
        mask_toggle(t);
    else if (press) {
        key_track1[k] = (unsigned char)(t + 1);
        punch_held_tracks |= (unsigned char)(1u << t);
    } else if (key_track1[k]) {         /* the track this key's press put in play */
        punch_held_tracks &= (unsigned char)~(1u << (key_track1[k] - 1));
        key_track1[k] = 0;
    }
    apply();
}

static int ours(int id)
{
    return (id >= DN_KEY_TRIG1 && id <= KEY_T4) || id == KEY_MIDI || id == DN_KEY_NO || id == DN_KEY_YES;
}

int punch_key(void *brain, void *ev)
{
    int id = *(int *)((char *)ev + DN_KEY_ID_OFF);
    unsigned flags = *(unsigned *)((char *)ev + DN_KEY_FLAGS_OFF);
    int press = flags & 1, func = (flags & 2) != 0, k;
    (void)brain;
    if (!ready)
        init();
    if (id == KEY_PTN || id == KEY_BANK) {
        if (!(flags & KEY_REPEAT))
            punch_selecting = (unsigned char)(press ? punch_selecting | (1u << (id - KEY_PTN))
                                                    : punch_selecting & ~(1u << (id - KEY_PTN)));
        return 0;
    }
    if (!punch_mode || (punch_selecting && id >= DN_KEY_TRIG1 && id <= KEY_TRIG16))
        return 0;
    if (flags & KEY_REPEAT)             /* repeats of the keys we take */
        return ours(id);
    if (id >= DN_KEY_TRIG1 && id <= KEY_TRIG16) {
        k = id - DN_KEY_TRIG1;
        if (press && func)
            punch_latched ^= (unsigned short)(1u << k);
        else if (press)
            punch_held |= (unsigned short)(1u << k);
        else
            punch_held &= (unsigned short)~(1u << k);
        apply();
        return 1;
    }
    if (id >= DN_KEY_TRIG && id <= DN_KEY_LFO) {    /* the firmware opens its page */
        if (press)
            punch_peek = 1;
        return 0;
    }
    if (id >= DN_KEY_T1 && id <= KEY_T4) {
        track_key(id - DN_KEY_T1, press, func);
        return 1;
    }
    if (id == KEY_MIDI) {
        if (press)
            punch_midi ^= 1;
        return 1;
    }
    if (id == DN_KEY_NO) {
        if (press)
            back();
        return 1;
    }
    if (id == DN_KEY_YES) {
        if (press) {
            punch_conf.quant = (unsigned char)((punch_conf.quant + 1) % 3);
            quant_shown = PV_SW_TICKS;
        }
        return 1;
    }
    return 0;
}

/* core-dn1 asks only for a track key held alone: in FX mode no effect was
 * pressed during the hold, so it was not a one-off pick. Leave FX mode and
 * let core open the Mod Menu; PUNCH FX there comes back to the same
 * latches. (The SEQUENCER page, whose pv_hold takes holds, is never under
 * FX mode: both open from the Mod Menu, which neither lets open.) */
int punch_hold(void *brain, void *ev, int track)
{
    (void)brain; (void)ev; (void)track;
    if (punch_mode)
        leave();
    return 0;
}

static int s32_at(const unsigned char *p)   /* unaligned, big-endian */
{
    return (int)((unsigned)p[0] << 24 | (unsigned)p[1] << 16 | (unsigned)p[2] << 8 | p[3]);
}

/* a pattern change: latches released, the pattern's mask */
static void pattern_tick(void)
{
    const unsigned char *pat;
    unsigned ptr = *(volatile unsigned *)DN_PATDATA_PP;
    int n;
    if (!IN_DDR(ptr))
        return;
    pat = (const unsigned char *)ptr;
    n = s32_at(pat + DN_PATDATA_CURPAT_OFF);
    if (n < 0 || n >= PATTERNS || (n + 1 == last_pattern1 && ptr == last_pattern_ptr))
        return;
    if (n + 1 != last_pattern1) {       /* latches are live only */
        if (last_pattern1)
            punch_latched = 0;
        punch_mask = pattern_masks[n];
        apply();
    }
    last_pattern1 = n + 1;
    last_pattern_ptr = ptr;
}

void punch_tick(void *ctrl)
{
    unsigned now;
    if (!ready)
        init();
    pattern_tick();
    if (quant_shown)
        quant_shown--;
    now = punch_mode ? 1u | (unsigned)punch_midi << 1 | (unsigned)(quant_shown != 0) << 2
                       | (unsigned)punch_conf.quant << 3 | (unsigned)(!punch_mask && !punch_held_tracks) << 5
                       | (unsigned)punch_peek << 6
                       | (unsigned)punch_conf.tracks << 8 | (unsigned)punch_want << 16
                     : (unsigned)(punch_conf.tracks && punch_want) << 1;     /* the tag */
    if (now != shown) {                 /* FX mode's screen changed, or it closed */
        shown = now;
        *((unsigned char *)ctrl + 0x20) = 1;
    }
}

/* ---- FX mode's screen (UI task, ev_draw) -------------------------------- */
/* 128 x 64, y up. Left: the synth tracks over the MIDI tracks, each a 2x2 of
 * cells drawn as the SEQUENCER page's track box (14 x 9, rounded; seqpage.c)
 * in a rounded box; the group T1-T4 address outlined once more; under them
 * the quantize. A track in play is filled, its name inverted. Right: the
 * title and a legend of the 16 effects as the trig keys group them (a row
 * per 4 keys), the ones running inverted, the ones wanted with no track in
 * play outlined; under it, while no track can be in play, how to put one
 * there. YES shows the new quantize big for a while over the legend. */
#define CELL_W 14
#define CELL_H 9
#define GROUP_W 37                      /* the outer outline's size */
#define GROUP_H 27
#define SYNTH_Y 37                      /* the groups' bottom rows */
#define MIDI_Y 8
#define RIGHT_X 41                      /* the right part: title, legend, hint */
#define TITLE_Y 57
#define KEY_W 20                        /* a legend cell, 4 per row, 4 rows */
#define KEY_X 42
#define KEY_DX 21
#define KEY_Y 45                        /* the first row's bottom; rows go down */
#define KEY_DY 10
#define HINT_Y 2
#define BIG 4                           /* the quantize's flash: 3 x 5 glyphs, 4 x */
#define BIG_COLS 3
#define BIG_ROWS 5
#define WORD_MAX 4                      /* the quantize's names' letters */
#define FLASH_X0 RIGHT_X
#define FLASH_Y0 14
#define FLASH_Y1 55
#define TAG_X 92                        /* the FX tag, 11 x 8 */
#define TAG_Y 55

static const char *const effect_keys[PUNCH_COUNT] = {
    "REPT", "FRAG", "REV", "HALF", "GATE", "THIN", "THCK", "COND",
    "OCT+", "OCT-", "CAML", "SCAL", "HARM", "VRMP", "DUB", "FM"
};
static const char *const quant_names[PUNCH_Q_BAR + 1] = { "STEP", "BEAT", "BAR" };

/* 3 x 5 glyphs for the flash, a row per 3 bits (top first, bit 2 left) */
static const char big_letters[] = "STEPBAR";
static const unsigned short big_glyphs[sizeof big_letters - 1] = {
    0x388e,     /* S 011 100 010 001 110 */
    0x7492,     /* T 111 010 010 010 010 */
    0x79a7,     /* E 111 100 110 100 111 */
    0x6ba4,     /* P 110 101 110 100 100 */
    0x6bae,     /* B 110 101 110 101 110 */
    0x2bed,     /* A 010 101 111 101 101 */
    0x6bad,     /* R 110 101 110 101 101 */
};

/* a rounded box's outline: x0..x1, y0..y1, its corners left out */
static void outline(void *bmp, int x0, int y0, int x1, int y1)
{
    FILLRECT(bmp, x0 + 1, y0, x1 - 1, y0, 1);
    FILLRECT(bmp, x0 + 1, y1, x1 - 1, y1, 1);
    FILLRECT(bmp, x0, y0 + 1, x0, y1 - 1, 1);
    FILLRECT(bmp, x1, y0 + 1, x1, y1 - 1, 1);
}

/* a rounded box inverted: what was drawn in it turns black on white */
static void invert(void *bmp, int x0, int y0, int x1, int y1)
{
    FILLRECT(bmp, x0 + 1, y0, x1 - 1, y1, -1);
    FILLRECT(bmp, x0, y0 + 1, x0, y1 - 1, -1);
    FILLRECT(bmp, x1, y0 + 1, x1, y1 - 1, -1);
}

static void cell(void *bmp, int x, int y, char kind, int n, int on)
{
    outline(bmp, x, y, x + CELL_W - 1, y + CELL_H - 1);
    TEXTF(bmp, FONT5, x + 3, y + 2, -1, "%c%d", kind, n);
    if (on)                             /* filled, the name inverted: the rounded shape */
        invert(bmp, x, y, x + CELL_W - 1, y + CELL_H - 1);
}

/* tracks first..first+3 at (x, y), their 2x2 in a box; addressed: outlined twice */
static void group(void *bmp, int y, int first, char kind, int addressed)
{
    int k;
    unsigned in_play = punch_conf.tracks;
    if (addressed)
        outline(bmp, 0, y, GROUP_W - 1, y + GROUP_H - 1);
    outline(bmp, 2, y + 2, GROUP_W - 3, y + GROUP_H - 3);
    for (k = 0; k < GROUP; k++)         /* T1 T2 above, T3 T4 below */
        cell(bmp, 4 + (k & 1) * (CELL_W + 1), y + 4 + (k < 2) * (CELL_H + 1), kind, k + 1,
             (in_play >> (first + k)) & 1);
}

/* the 16 effects, a row per group of 4 trig keys: running inverted, wanted
 * with no track in play outlined */
static void legend(void *bmp, unsigned run, unsigned wish)
{
    int e, x, y;
    for (e = 0; e < PUNCH_COUNT; e++) {
        x = KEY_X + (e & 3) * KEY_DX;
        y = KEY_Y - (e >> 2) * KEY_DY;
        TEXTF(bmp, FONT5, x + 3, y + 2, -1, "%s", effect_keys[e]);
        if ((run >> e) & 1)
            invert(bmp, x, y, x + KEY_W - 1, y + CELL_H - 1);
        else if ((wish >> e) & 1)
            outline(bmp, x, y, x + KEY_W - 1, y + CELL_H - 1);
    }
}

/* one glyph of big_glyphs, BIG times its size, top left at (x, y) */
static void big_glyph(void *bmp, int x, int y, unsigned bits)
{
    int row, col, start;
    for (row = 0; row < BIG_ROWS; row++) {
        start = -1;
        for (col = 0; col <= BIG_COLS; col++) { /* runs of set bits, one rect each */
            int on = col < BIG_COLS && ((bits >> (BIG_COLS * BIG_ROWS - 1 - BIG_COLS * row - col)) & 1);
            if (on && start < 0)
                start = col;
            else if (!on && start >= 0) {
                FILLRECT(bmp, x + BIG * start, y - BIG * (row + 1) + 1, x + BIG * col - 1,
                         y - BIG * row, 0);
                start = -1;
            }
        }
    }
}

/* YES: the new quantize, big, on white over the legend */
static void quant_flash(void *bmp)
{
    const char *w = quant_names[punch_conf.quant];
    int n = 0, i, g, x;
    while (n < WORD_MAX && w[n])
        n++;
    TEXTF(bmp, FONT5, FLASH_X0 + 3, FLASH_Y1 - 7, -1, "QUANTIZE");
    invert(bmp, FLASH_X0, FLASH_Y0, 127, FLASH_Y1);
    x = (FLASH_X0 + 128 - ((BIG_COLS + 1) * BIG * n - BIG)) / 2;   /* centred */
    for (i = 0; i < n; i++, x += (BIG_COLS + 1) * BIG) {
        for (g = 0; g < (int)sizeof big_letters - 1 && big_letters[g] != w[i]; g++)
            ;
        if (g < (int)sizeof big_letters - 1)
            big_glyph(bmp, x, FLASH_Y0 + 3 + 5 * BIG, big_glyphs[g]);
    }
}

/* FX mode under a stock page, or latches playing out of it: a black FX tag
 * in the stock header's blank stretch between its pitch and its tempo (the
 * Mod Menu's and the SEQUENCER page's title rows there are blank too) */
static void tag(void *bmp)
{
    FILLRECT(bmp, TAG_X, TAG_Y, TAG_X + 10, TAG_Y + 7, 0);
    TEXTF(bmp, FONT5, TAG_X + 2, TAG_Y + 1, -1, "FX");
}

void punch_draw(void *bmp, void *ctrl)
{
    unsigned run;
    (void)ctrl;
    if (!punch_mode || punch_peek) {
        if (punch_peek || (punch_conf.tracks && punch_want))
            tag(bmp);
        return;
    }
    FILLRECT(bmp, 0, 0, 127, 63, 0);    /* the whole frame is ours */
    group(bmp, SYNTH_Y, 0, 'T', !punch_midi);
    group(bmp, MIDI_Y, GROUP, 'M', punch_midi);
    PV_ASSERT(punch_conf.quant <= PUNCH_Q_BAR);    /* YES, the one writer, wraps it */
    TEXTF(bmp, FONT5, 2, HINT_Y, -1, "Q:%s", quant_names[punch_conf.quant]);
    TEXTF(bmp, FONT5, RIGHT_X + 1, TITLE_Y, -1, "PUNCH FX");
    run = punch_conf.tracks ? punch_want : 0;
    if (quant_shown)
        quant_flash(bmp);
    else
        legend(bmp, run, punch_want & ~run);
    if (!punch_mask && !punch_held_tracks) {    /* nothing can run: say how */
        TEXTF(bmp, FONT5, RIGHT_X + 3, HINT_Y, -1, "HOLD OR LATCH TRACK");
        if (punch_want)                 /* an effect wanted: the hint stands out */
            invert(bmp, RIGHT_X + 1, HINT_Y - 2, 127, HINT_Y + 6);
    }
}

/* ---- the key LEDs (UI task, pvbase's LED frame) ------------------------- */
static void led(void *mgr, int id, int colour)
{
    ((ledset_fn)DN_LED_SET)(mgr, id, colour == DN_LED_OFF ? DN_LED_MODE_OFF : DN_LED_MODE_ON, colour);
}

/* T1-T4 and MIDI: the tracks T1-T4 address, in play (half) or hit (full) */
static void track_leds(void *mgr)
{
    int k, t, in;
    for (k = 0; k < GROUP; k++) {
        t = k + (punch_midi ? GROUP : 0);
        in = (punch_conf.tracks >> t) & 1;
        led(mgr, DN_LED_TRACKKEY + k, !in ? DN_LED_OFF
            : punch_midi ? (punch_want ? DN_LED_PURPLE : DN_LED_PURPLE_HALF)
            : (punch_want ? DN_LED_BLUE : DN_LED_BLUE_HALF));
    }
    led(mgr, DN_LED_MIDIKEY, punch_midi ? DN_LED_WHITE : DN_LED_OFF);
}

void punch_leds(void *mgr)
{
    int k, mode, colour, dark;
    unsigned bit;
    punch_frames++;
    if (!punch_mode || !IN_DDR(mgr))
        return;
    dark = playing() && (pv_clocks[pv_track()].last & 1);  /* a blink as the steps go */
    for (k = 0; k < 16; k++) {
        bit = 1u << k;
        if (punch_held & bit) {
            mode = dark ? DN_LED_MODE_OFF : DN_LED_MODE_ON;
            colour = DN_LED_RED;
        } else if (punch_latched & bit) {
            mode = DN_LED_MODE_ON;
            colour = DN_LED_RED;
        } else if (punch_conf.tracks) {
            mode = DN_LED_MODE_ON;
            colour = LED_GREY;
        } else {
            mode = DN_LED_MODE_OFF;
            colour = DN_LED_OFF;
        }
        ((ledset_fn)DN_LED_SET)(mgr, ((ledid_fn)DN_LED_OF_KEY)(k), mode, colour);
    }
    track_leds(mgr);
}

/* ---- the Mod Menu entry (core_menu): FX mode ---------------------------- */
static void menu_open(void *brain, void *ev, int track)
{
    (void)brain; (void)ev; (void)track;
    if (!ready)
        init();
    punch_mode = 1;
    punch_peek = 0;
}

/* its icon in the Mod Menu's grid (core-dn1 2.3+), 16 rows, bit 15 the left:
 * a lightning bolt */
static const unsigned short punch_icon[16] = {
    0x007c, 0x00f8, 0x01f0, 0x03e0, 0x07c0, 0x0f80, 0x1ff8, 0x3ff0,
    0x01e0, 0x03c0, 0x0780, 0x0f00, 0x1e00, 0x3c00, 0x3800, 0x2000
};

const struct core_menu_item punch_menu = { "PUNCH FX", menu_open, CORE_MENU_ICON, punch_icon };

/* ---- project data: the mask per pattern (core_projdata) -----------------
 * Block 'PVPU', 96 bytes: +0 version 1, +1 count n, then n entries of 2
 * bytes {pattern, mask} for the patterns whose mask is not empty (47 fit).
 * Packed whenever a mask changes; a save copies it as it is. */
#define PD_SIZE 96
#define PD_ENTRY 2
#define PD_MAX ((PD_SIZE - 2) / PD_ENTRY)
unsigned punch_pd_data[PD_SIZE / 4];    /* core copies this to/from the project */
unsigned punch_pd_loads, punch_pd_found;    /* evidence */

static void pd_pack(void)
{
    unsigned char *b = (unsigned char *)punch_pd_data;
    int p, n = 0;
    for (p = 0; p < PATTERNS && n < PD_MAX; p++) {
        if (!pattern_masks[p])
            continue;
        b[2 + PD_ENTRY * n] = (unsigned char)p;
        b[3 + PD_ENTRY * n] = pattern_masks[p];
        n++;
    }
    b[0] = 1;
    b[1] = (unsigned char)n;
    for (p = 2 + PD_ENTRY * n; p < PD_SIZE; p++)
        b[p] = 0;
}

/* core: after a project's data is in RAM, or a new project (found 0) */
static void pd_loaded(int found)
{
    const unsigned char *b = (const unsigned char *)punch_pd_data;
    int i, n;
    init();                             /* every mask empty */
    punch_pd_loads++;
    punch_pd_found = (unsigned)found;
    if (found && b[0] == 1) {
        n = b[1] > PD_MAX ? PD_MAX : b[1];
        for (i = 0; i < n; i++)
            if (b[2 + PD_ENTRY * i] < PATTERNS)
                pattern_masks[b[2 + PD_ENTRY * i]] = b[3 + PD_ENTRY * i];
    }
    last_pattern1 = 0;                  /* punch_tick loads the current pattern's mask */
    punch_latched = punch_held = 0;
    punch_mask = 0;
    apply();
    pd_pack();
}

const struct core_projdata punch_pd = { 0x50565055u /* 'PVPU' */, PD_SIZE, punch_pd_data, pd_loaded };
