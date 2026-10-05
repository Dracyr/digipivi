/* SPDX-License-Identifier: GPL-2.0-or-later */
/* live-euclid: the glue between src/live.c and the Digitone mk1 firmware.
 *   ev_tick: each track's length, NOTE (its default note, track_t +
 *            0x3c0: the quantizer's base and root, live_set_note) and
 *            keyboard SCALE/ROOT (+0x3ce/+0x3cb, live_set_kbd), read as
 *            data from the active pattern buffer (no object methods: ev_tick
 *            runs during boot, before the project objects are built, and a
 *            virtual call then jumped to 0) -> live_tick; a track whose masks
 *            changed while stopped is re-armed, so the step the sequencer
 *            prepares at STOP uses the new pattern.
 *   le_entropy: the seed source of a track's first ON (live_set_entropy):
 *            DMA timer 0's free-running counter, which the firmware itself
 *            reads as a timestamp (docs/findings/seqpage08.md).
 *   The sequencer page (seqpage.c) edits the engine; it opens from the SOUND
 *   menu's SEQUENCER row (sound.s + item.s; core 2.0a builds) or the Mod Menu
 *   (lepd.c; core 2.2 builds, LE_CORE22), or TRIG pressed twice (trigkey.c).
 *   Core 2.2 builds also save the settings with the project (lepd.c).
 *   ev_tick also hands each synth track's stored note trigs (step word bit
 *   0) to the engine (live_set_stored): parts with source TRK play them.
 *   (0.6-0.8's kit offsets and p-locks, plock.c, are gone in 0.9; the
 *   engine's offsets and locks stay unused.)
 *   le_notes_for: interrupt level, the notes a forced fire plays.
 *   le_led_trig: UI task, the trig-key LEDs of a gated track (grid view):
 *            what fires in the loop playing (the generated pattern combined
 *            with the stored trigs, LP_TRIG), stored note trigs that stay
 *            silent dimmed (docs/findings/live-leds.md, trig-combine.md).
 * Addresses: src/dn1_144.h (code below 0x40050000 is the same in 1.43); RAM
 * globals and the step-fire code differ per OS and come from mod.json. */
#include "dn1_144.h"
#include "live.h"
#include <stddef.h>

typedef unsigned (*proj_fn)(void *);    /* pointer results come back in d0 */
typedef void (*rearm_fn)(int);
typedef int (*stepflag_fn)(void *, int);
typedef unsigned (*getter_fn)(void);   /* the firmware returns pointers in d0 */
typedef int (*ledid_fn)(int);
typedef void (*ledset_fn)(void *, int, int, int);

/* DMA timer 0's counter (MCF5441x DTCN0, 32 bits, read only): free-running;
 * stock 1.44 reads it at 11 places (MIDI clock and other timestamps) */
#define DTCN0_AT 0xfc07000cu

static unsigned le_entropy(void)
{
    unsigned v = *(volatile unsigned *)DTCN0_AT;
    return v ^ (v >> 15);               /* the low bits move fastest: mix in the high ones */
}

#define IN_DDR(p) ((unsigned)(p) >= 0x40000000u && (unsigned)(p) < 0x48000000u)

static int le_lens[LIVE_TRACKS];
static int le_ready;
static int le_seen_pattern;             /* the pattern buffer has been valid once */
static signed char le_buf[LIVE_TRACKS][8];
unsigned le_forced;                     /* forced fires, for tests */

#ifdef LE_CORE22
void le_pd_defaults(void);              /* lepd.c: project data (core 2.2) */
void le_pd_tick(void);
void le_init(void);                     /* also lepd.c's, on a project load */
#else
static
#endif
void le_init(void)
{
    int t;
    live_init();
    live_set_entropy(le_entropy);
#ifdef LE_CORE22
    le_pd_defaults();
#endif
    for (t = 0; t < LIVE_TRACKS; t++)
        le_lens[t] = 16;
#if LE_TEST == 1
    /* the emulator test: track 1 plays E(5,16), as the prototype did:
     * boolean mode (0.8's default is locked), part 1 heard, density 80/256 =
     * 5 of 16, clustering Euclid; a fixed seed (none is used) */
    live_set(0, LP_MODE, PARTS_BOOLEAN);
    live_set(0, LP_SR_SEED, 1);
    live_set(0, LP_LEN, 16);
    live_set(0, LP_DENS, 80);
    live_set(0, LP_ON, 1);
#elif LE_TEST == 2
    /* the shift-register test: track 1 hears part 2, whose source is a 16-bit
     * register at random probability, over the whole track; the pattern
     * changes every loop (tools/live_ref.py predicts each loop from the seed) */
    live_set(0, LP_MODE, PARTS_BOOLEAN);
    live_set(0, LP_LISTEN, 1);
    live_set_part(0, 1, LPP_SRC, 1);
    live_set(0, LP_SR_LEN, 16);
    live_set(0, LP_SR_SEED, 12345);
    live_set(0, LP_SR_PROB, 128);
    live_set(0, LP_ON, 1);
#elif LE_TEST == 3
    /* the pitch test: as 2, and generated trigs play the register's contour
     * melody (pv.wtf defaults: pentatonic, range 24, intervals, 6 bits; 0.8:
     * root and base from the track's NOTE, so tools/srcheck.py reads it) */
    live_set(0, LP_MODE, PARTS_BOOLEAN);
    live_set(0, LP_LISTEN, 1);
    live_set_part(0, 1, LPP_SRC, 1);
    live_set(0, LP_SR_LEN, 16);
    live_set(0, LP_SR_SEED, 12345);
    live_set(0, LP_SR_PROB, 128);
    live_set(0, LP_PITCH, 1);
    live_set(0, LP_P_SCALE, PITCH_PENTATONIC);  /* 0.7's default (0.8: KBD) */
    live_set(0, LP_ON, 1);
#endif
    le_ready = 1;
}

static int u16_at(const unsigned char *p)  /* unaligned, big-endian */
{
    return (p[0] << 8) | p[1];
}

void le_tick(void *ctrl)
{
    const unsigned char *pat, *ps;
    unsigned changed;
    int t, per_track, master;
    (void)ctrl;
    if (!le_ready)
        le_init();
#ifdef LE_CORE22
    le_pd_tick();                       /* the project data follows the engine */
#endif
    pat = *(const unsigned char **)PATDATA_PP_AT;
    if (!IN_DDR(pat))
        return;
    ps = pat + DN_PATDATA_SETTINGS_OFF;
    per_track = ps[DN_PS_SCALE_MODE] == 1;
    master = u16_at(ps + DN_PS_LENGTH);
    for (t = 0; t < LIVE_TRACKS; t++) {
        int len = per_track ? u16_at(pat + DN_TRACK_STRIDE * t + DN_TR_LENGTH) : master;
        if (len < 1 || len > 64)
            return;                     /* not a pattern yet: try again next tick */
        le_lens[t] = len;
    }
    for (t = 0; t < 4; t++) {           /* NOTE and the keyboard: only a change rebuilds */
        const unsigned char *tr = pat + DN_TRACK_STRIDE * t;
        live_set_note(t, tr[DN_TR_DEF_NOTE1]);
        live_set_kbd(t, (signed char)tr[DN_TR_KB_SCALE], tr[DN_TR_KB_ROOT]);
    }
    for (t = 0; t < 4; t++) {           /* the stored note trigs: a TRK source */
        const unsigned char *w = pat + DN_TRACK_STRIDE * t;
        gen_mask m = 0;
        int s;
        for (s = 0; s < le_lens[t]; s++, w += 2)
            if (w[1] & DN_STEP_TRIG)    /* big-endian u16: bit 0 in the low byte */
                m |= (gen_mask)1 << s;
        live_set_stored(t, m);
    }
    changed = live_tick(le_lens);
    if (!le_seen_pattern) {             /* the first build: no firmware calls yet */
        le_seen_pattern = 1;
        return;
    }
    if (changed && *(volatile unsigned *)TRANSPORT_AT != 1)
        for (t = 0; t < 4; t++)          /* the gate is in the synth-track fire */
            if (changed & (1u << t))
                ((rearm_fn)REARM_AT)(t);
}

/* For the emulator tools (livecheck, freezecheck): struct live_track as this
 * compiler lays it out (gcc versions differ: 16 pads it to 0x280). */
const unsigned short le_layout[4] = {
    sizeof(struct live_track), offsetof(struct live_track, cfg), sizeof(struct parts_part),
    offsetof(struct live_track, stored)
};

/* UI task (the page's FUNC + EUCL off, then YES): freeze track t's loop as
 * the page and LEDs show it (live_snapshot) into its trigs, as the DN2's
 * FUNC + Euclidean off: a note trig on every step that fires, none on the
 * others (clearTrig, its locks too; lock trigs stay), through the
 * firmware's setTrig/clearTrig (they notify the grid and LEDs). With PTCH
 * TRIG a new trig gets the note it played, with REPL every trig does (no
 * chord, as it played); a stored trig kept with TRIG keeps its own. Then EUCL
 * off. The Track object comes from [V] fields only (Project + 0x1184 +
 * 0x38c * the current pattern, + 0x70 + 0x58 * t) and must own track t's
 * data in the working pattern. -> 0, or -1 (nothing written). */
typedef void (*trig_fn)(void *track, int step, int on);
unsigned le_frozen;                     /* evidence: freezes done */
gen_mask le_frozen_mask;                /* evidence: the last freeze's loop */

int le_freeze(int t)
{
    unsigned char *pat = *(unsigned char **)PATDATA_PP_AT, *proj = *(unsigned char **)PROJECT_PP_AT, *trk, *tobj;
    signed char notes[GEN_MAX_STEPS];
    gen_mask m;
    int cur, len, s, repl;
    if ((unsigned)t >= 4 || !IN_DDR(pat) || !IN_DDR(proj))
        return -1;
    cur = (int)((unsigned)u16_at(pat + DN_PATDATA_CURPAT_OFF) << 16 | (unsigned)u16_at(pat + DN_PATDATA_CURPAT_OFF + 2));
    if ((unsigned)cur >= 128)
        return -1;
    tobj = proj + DN_PROJ_PATTERN0_OFF + DN_PATTERN_OBJ_SIZE * cur + DN_PAT_TRACK0_OFF + DN_TRACK_OBJ_SIZE * t;
    trk = pat + DN_TRACK_STRIDE * t;
    if (*(unsigned char **)(tobj + DN_OBJ_DATA_OFF) != trk || *(int *)(tobj + DN_TRACK_OBJ_INDEX_OFF) != t)
        return -1;
    len = live_snapshot(t, &m, notes);
    if (len != le_lens[t])
        return -1;                      /* built for another length: the next tick fixes it */
    repl = live_get(t, LP_PITCH) == LIVE_PITCH_REPL;
    for (s = 0; s < len; s++) {
        int has = trk[DN_TR_STEPS + 2 * s + 1] & DN_STEP_TRIG, want = (int)(m >> s & 1), i;
        unsigned char *nb = trk + DN_TR_NOTE_LOCK + 8 * s;
        if (want && !has)
            ((trig_fn)DN_SET_TRIG)(tobj, s, 1);     /* a new trig: the step's defaults */
        else if (!want && has)
            ((trig_fn)DN_CLEAR_TRIG)(tobj, s, 0);
        if (want && notes[s] >= 0 && (!has || repl)) {
            nb[0] = (unsigned char)notes[s];
            for (i = 1; i < 8; i++)
                nb[i] = 0;
        }
    }
    le_frozen_mask = m;
    le_frozen++;
    live_set(t, LP_ON, 0);
    return 0;
}

/* Interrupt level. A gated track firing a note trig on a step with no stored
 * note trig plays the engine's note for the step (PTCH TRIG or REPL: the
 * shift register's melody) or else the track's default note (track_t +
 * 0x3c0). A stored note trig (it fires only when LP_TRIG's combine lets it)
 * keeps its own notes, except with PTCH REPL: then it plays the register's
 * note alone (no chord); its locks stay. Returns our 8-note list, or 0. */
void *le_notes_for(int t, int step, unsigned word, const unsigned char *trk)
{
    int i;
    if ((unsigned)t >= 4 || (unsigned)step >= 64 || !(word & 1) || !live_tracks[t].p[LP_ON])
        return 0;
    if ((((const unsigned short *)trk)[step] & 1) && live_tracks[t].p[LP_PITCH] != LIVE_PITCH_REPL)
        return 0;
    i = live_note(t, step);
    le_buf[t][0] = (signed char)(i >= 0 ? i : trk[0x3c0]);
    for (i = 1; i < 8; i++)
        le_buf[t][i] = 0;               /* as a stock single-note trig (0.6-0.9 drafts put -1
                                         * here: the event read it as note - 1, a second note
                                         * the arp played; docs/findings/seqpage09.md) */
    le_forced++;
    return le_buf[t];
}

/* UI task: the grid view's LED update (1.43 0x4004840e, 1.44 0x4004842c)
 * calls this in place of its note-trig test, stepFlag(trk, step, 1), for
 * each visible trig key (step = page * 16 + key) and draws a key red when it
 * returns 1. The update runs every UI frame and the first LED set in a frame
 * wins (the playhead is set before the keys), so a mask change shows on the
 * next frame and nothing needs a redraw.
 * Gated synth track: 1 where the step fires in the current loop (the
 * generated pattern combined with the stored note trig as the gate does,
 * LP_TRIG). 0.9: a step that fires with no stored note trig (the generator's
 * own, also over a stored lock trig) is set blue here; a stored note trig
 * that fires stays stock red; one that does not fire is set half red.
 * Other tracks: the stock answer. */
int le_led_trig(void *trk, int step)
{
    int stored = ((stepflag_fn)DN_TRACK_HAS_TRIG)(trk, step) & 0xff, t, on, colour;
    void *mgr;
    if (!le_seen_pattern || !IN_DDR(trk))
        return stored;
    t = *(int *)((char *)trk + DN_TRACK_OBJ_INDEX_OFF);
    if ((unsigned)t >= 4 || (unsigned)step >= 64 || !live_tracks[t].p[LP_ON])
        return stored;
    on = live_combine(t, (int)((live_display_mask(t) >> step) & 1), stored != 0);   /* a change: every step at once */
    colour = on && !stored ? DN_LED_BLUE : !on && stored ? DN_LED_RED_HALF : 0;
    if (colour) {
        mgr = (void *)((getter_fn)LEDMGR_AT)();
        if (IN_DDR(mgr))                /* first setter wins: stock's red comes after */
            ((ledset_fn)DN_LED_SET)(mgr, ((ledid_fn)DN_LED_OF_KEY)(step & 15), DN_LED_MODE_ON, colour);
    }
    return on;
}
