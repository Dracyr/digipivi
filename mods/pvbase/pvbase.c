/* SPDX-License-Identifier: GPL-2.0-or-later */
/* pvbase: what the sequencer mods built on it share (src/pv.h,
 * docs/plans/split.md).
 *   ev_tick (order 10, before the engines): each track's length, NOTE,
 *     keyboard SCALE/ROOT and stored note trigs, read as data from the active
 *     pattern buffer (no object methods: ev_tick runs during boot, before the
 *     project objects are built, and a virtual call then jumped to 0).
 *   pv_gate (interrupt level, pvbase.s): the step clock of every synth track,
 *     then ev_step_gate's handlers.
 *   pv_notes (interrupt level): ev_step_note's handlers, else a generated
 *     trig's notes: the track's NOTE.
 *   pv_rearm: while stopped, the sequencer prepares the first step again for
 *     tracks an engine changed: once per tick, after the engines' (order 50),
 *     not before the second tick with a pattern.
 *   The Mod Menu entry and ev_hold (core_menu, core 2.2); the page frame is
 *   seqpage.c, TRIG twice opens it (trigkey.c).
 * Addresses: src/dn1_144.h; RAM globals and the step fire from mod.json. */
#include "dn1_144.h"
#include "pv.h"

typedef void (*rearm_fn)(int);

#define IN_DDR(p) ((unsigned)(p) >= 0x40000000u && (unsigned)(p) < 0x48000000u)

struct live_clock pv_clocks[PV_TRACKS];
int pv_lens[PV_TRACKS];
unsigned char pv_note[PV_SYNTH];
signed char pv_kscale[PV_SYNTH];
unsigned char pv_kroot[PV_SYNTH];
gen_mask pv_stored[PV_SYNTH];
int pv_ready;
static int ready_ticks;                 /* ticks with a pattern so far */
static int inited;
static signed char notes_buf[PV_SYNTH][8];
unsigned pv_generated;                  /* generated trigs given the NOTE (tests) */

static int u16_at(const unsigned char *p)  /* unaligned, big-endian */
{
    return (p[0] << 8) | p[1];
}

int pv_playing(void)
{
    return *(volatile unsigned *)TRANSPORT_AT == 1;
}

void pv_tick(void *ctrl)
{
    const unsigned char *pat, *ps;
    int t, per_track, master;
    (void)ctrl;
    if (!inited) {
        for (t = 0; t < PV_TRACKS; t++) {
            clock_reset(&pv_clocks[t]);
            pv_lens[t] = pv_clocks[t].len = 16;
        }
        inited = 1;
    }
    pv_ready = 0;
    pat = *(const unsigned char **)PATDATA_PP_AT;
    if (!IN_DDR(pat))
        return;
    ps = pat + DN_PATDATA_SETTINGS_OFF;
    per_track = ps[DN_PS_SCALE_MODE] == 1;
    master = u16_at(ps + DN_PS_LENGTH);
    for (t = 0; t < PV_TRACKS; t++) {
        int len = per_track ? u16_at(pat + DN_TRACK_STRIDE * t + DN_TR_LENGTH) : master;
        if (len < 1 || len > 64)
            return;                     /* not a pattern yet: try again next tick */
        pv_lens[t] = pv_clocks[t].len = len;
    }
    for (t = 0; t < PV_SYNTH; t++) {
        const unsigned char *tr = pat + DN_TRACK_STRIDE * t, *w = tr;
        gen_mask m = 0;
        int s;
        pv_note[t] = tr[DN_TR_DEF_NOTE1];
        pv_kscale[t] = (signed char)tr[DN_TR_KB_SCALE];
        pv_kroot[t] = tr[DN_TR_KB_ROOT];
        for (s = 0; s < pv_lens[t]; s++, w += 2)
            if (w[1] & DN_STEP_TRIG)    /* big-endian u16: bit 0 in the low byte */
                m |= (gen_mask)1 << s;
        pv_stored[t] = m;
    }
    pv_ready = 1;
    if (ready_ticks < 2)
        ready_ticks++;
}

static unsigned rearm_due;               /* tracks the engines changed this tick */

void pv_rearm(unsigned tracks)
{
    rearm_due |= tracks;
}

/* ev_tick (order 50, after the engines'): what they changed, re-armed once
 * (a second re-arm in a tick would prepare the first step twice). */
void pv_tick_end(void *ctrl)
{
    unsigned tracks = rearm_due;
    int t;
    (void)ctrl;
    rearm_due = 0;
    if (ready_ticks < 2 || !tracks || pv_playing())
        return;                         /* the first build: no firmware calls yet */
    for (t = 0; t < PV_SYNTH; t++)      /* the gate is in the synth-track fire */
        if (tracks & (1u << t))
            ((rearm_fn)REARM_AT)(t);
}

/* Interrupt level (pvbase.s): the clock on the trig test's read, then the
 * handlers. */
int pv_gate(int t, int step, int first, unsigned word)
{
    const pv_gate_fn *h;
    int d;
    if ((unsigned)t >= PV_SYNTH || (unsigned)step >= GEN_MAX_STEPS)
        return -1;
    if (first)
        clock_step(&pv_clocks[t], step);
    for (h = ev_step_gate; *h; h++)
        if ((d = (*h)(t, step, first, word)) != -1)
            return d;
    return -1;
}

/* Interrupt level (pvbase.s): the notes a fired step plays, or 0 (its own). */
const signed char *pv_notes(int t, int step, unsigned word, const unsigned char *trk)
{
    const pv_note_fn *h;
    const signed char *n;
    int generated, i;
    if ((unsigned)t >= PV_SYNTH || (unsigned)step >= GEN_MAX_STEPS || !(word & 1))
        return 0;
    generated = !(((const unsigned short *)trk)[step] & 1);    /* fires with no stored note trig */
    for (h = ev_step_note; *h; h++)
        if ((n = (*h)(t, step, word, generated, trk)) != 0)
            return n;
    if (!generated)
        return 0;
    notes_buf[t][0] = (signed char)trk[DN_TR_DEF_NOTE1];   /* as a stock single-note trig */
    for (i = 1; i < 8; i++)
        notes_buf[t][i] = 0;
    pv_generated++;
    return notes_buf[t];
}

/* ---- the Mod Menu (core_menu) and ev_hold ------------------------------- */
static void menu_open(void *brain, void *ev, int track)
{
    (void)brain; (void)ev; (void)track;   /* the track key held is the active track */
    seqpage_open(0);
}

struct pv_menu_entry { const char *name; void (*open)(void *, void *, int); };
const struct pv_menu_entry pv_menu = { "EUCLID SEQUENCER", menu_open };

/* ev_hold: a track key held while our page is open stays ours (the page
 * takes every key; the Mod Menu would otherwise open over it). */
int pv_hold(void *brain, void *ev, int track)
{
    (void)brain; (void)ev; (void)track;
    return seqpage_is_open();
}
