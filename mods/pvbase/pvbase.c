/* SPDX-License-Identifier: GPL-2.0-or-later */
/* pvbase: what the sequencer mods built on it share (src/pv.h,
 * docs/plans/split.md).
 *   pv_track_info, pv_stored: each track's length, NOTE, keyboard SCALE/ROOT
 *     and stored note trigs, read when asked as data from the active pattern
 *     buffer (no object methods: ev_tick runs during boot, before the project
 *     objects are built, and a virtual call then jumped to 0).
 *   ev_tick (order 10, before the engines): the clocks' lengths.
 *   Interrupt level (pvbase.s, both step fires; lookups only):
 *     pv_step: the step clock of every track (the real step), then
 *       ev_fire_step's handlers: the step the fire reads.
 *     pv_gate: ev_gen_trig's handlers (synth tracks), then ev_fire_trig's.
 *     pv_cond, pv_prob: ev_fire_cond's.
 *     pv_notes: from the stored notes, or a generated trig's NOTE, in a
 *       buffer of ours: ev_gen_notes' handlers (synth tracks), then
 *       ev_fire_notes'.
 *     pv_vel, pv_locks: ev_fire_vel's, ev_fire_locks' (synth tracks).
 *   Audio interrupt (pvbase.s pv_site_block, ~1500 a second): pv_block,
 *     ev_render_params' handlers on the block's parameter words.
 *   pv_leds (the key-LED frame): the page's keys, then ev_key_leds'.
 *   pv_rearm: while stopped, the sequencer prepares the first step again for
 *     tracks an engine changed: once per tick, after the engines' (order 50),
 *     not before the second tick with a pattern.
 *   ev_hold (core-dn1 2.2+); the page frame is seqpage.c: each mod's Mod Menu
 *   entry opens it on its section.
 * Addresses: src/dn1_144.h; RAM globals and the step fire from mod.json. */
#include "dn1_144.h"
#include "pv.h"

typedef void (*rearm_fn)(int);

#define IN_DDR(p) ((unsigned)(p) >= 0x40000000u && (unsigned)(p) < 0x48000000u)

struct live_clock pv_clocks[PV_TRACKS];
static int ready_ticks;                 /* ticks with a pattern so far */
static int inited;
static signed char notes_buf[PV_TRACKS][8];

static int u16_at(const unsigned char *p)  /* unaligned, big-endian */
{
    return (p[0] << 8) | p[1];
}

int pv_playing(void)
{
    return *(volatile unsigned *)TRANSPORT_AT == 1;
}

int pv_stopped(void)
{
    return *(volatile unsigned *)TRANSPORT_AT == 0;    /* 2: paused, the playheads kept */
}

/* track t's length in pattern buffer pat, and the pattern's master length
 * (pv_track_info's), or -1: not a pattern yet */
static int track_len(const unsigned char *pat, int t, int *master)
{
    const unsigned char *ps = pat + DN_PATDATA_SETTINGS_OFF;
    int per_track = ps[DN_PS_SCALE_MODE] == 1, all = u16_at(ps + DN_PS_LENGTH);
    int len = per_track ? u16_at(pat + DN_TRACK_STRIDE * t + DN_TR_LENGTH) : all;
    *master = !per_track ? all : all == 1 ? 0 : all;    /* per-track: 1 is INF */
    return len >= 1 && len <= GEN_MAX_STEPS ? len : -1;
}

int pv_track_info(int t, struct pv_track_info *out, unsigned size)
{
    const unsigned char *pat = *(const unsigned char *const *)PATDATA_PP_AT, *tr;
    const unsigned char *from;
    unsigned char *to = (unsigned char *)out;
    struct pv_track_info info;
    unsigned i;
    if ((unsigned)t >= PV_TRACKS || !out || !IN_DDR(pat))
        return -1;
    if ((info.len = track_len(pat, t, &info.master)) < 0)
        return -1;
    tr = pat + DN_TRACK_STRIDE * t;
    info.note = tr[DN_TR_DEF_NOTE1];
    info.root = tr[DN_TR_KB_ROOT];
    info.scale = (signed char)tr[DN_TR_KB_SCALE];
    info.pad = 0;
    if (size >= sizeof info) {          /* field by field: a struct copy is a call to memcpy */
        out->len = info.len;
        out->master = info.master;
        out->note = info.note;
        out->root = info.root;
        out->scale = info.scale;
        out->pad = 0;
        return 0;
    }
    from = (const unsigned char *)&info;
    for (i = 0; i < size; i++)          /* a mod built against a shorter struct */
        to[i] = from[i];
    return 0;
}

gen_mask pv_stored(int t)
{
    const unsigned char *pat = *(const unsigned char *const *)PATDATA_PP_AT, *w;
    gen_mask m = 0;
    int len, master, s;
    if ((unsigned)t >= PV_TRACKS || !IN_DDR(pat) || (len = track_len(pat, t, &master)) < 0)
        return 0;
    w = pat + DN_TRACK_STRIDE * t;
    for (s = 0; s < len; s++, w += 2)
        if (w[1] & DN_STEP_TRIG)        /* big-endian u16: bit 0 in the low byte */
            m |= (gen_mask)1 << s;
    return m;
}

void pv_tick(void *ctrl)
{
    struct pv_track_info info;
    int lens[PV_TRACKS], t;
    (void)ctrl;
    if (!inited) {
        for (t = 0; t < PV_TRACKS; t++)
            clock_reset(&pv_clocks[t]);
        inited = 1;
    }
    for (t = 0; t < PV_TRACKS; t++) {
        if (pv_track_info(t, &info, sizeof info))
            return;                     /* not a pattern yet: try again next tick */
        lens[t] = info.len;
    }
    for (t = 0; t < PV_TRACKS; t++)
        pv_clocks[t].len = lens[t];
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

/* ---- the step fires (interrupt level, pvbase.s) ------------------------ */

#define LOCKS_MAX 79                    /* the firmware's lock list: entries */
#define LIST_COUNT 0x08                 /* u32 count; {u16 slot, s16 value} at +0x14, 8 bytes apart */
#define LIST_PAIRS 0x14
#define LIST_STRIDE 8

/* the track's length as the sequencer plays it now, 1..64 */
static int fire_len(int t, const unsigned char *pat)
{
    int master, len = track_len(pat, t, &master);
    return len > 0 ? len : GEN_MAX_STEPS;
}

/* The fire's step load: the clock sees the real step, the effects pick the
 * step read. -> the step to read. */
int pv_step(int t, int real, const unsigned char *pat)
{
    const pv_fire_step_fn *h;
    int len, read = real, r;
    if ((unsigned)t >= PV_TRACKS || (unsigned)real >= GEN_MAX_STEPS)
        return real;
    clock_step(&pv_clocks[t], real);
    if (!ev_fire_step[0] || !IN_DDR(pat))
        return real;
    len = fire_len(t, pat);
    for (h = ev_fire_step; *h; h++)
        if ((unsigned)(r = (*h)(t, read, len)) < (unsigned)len)
            read = r;
    return read;
}

/* Both reads of the step word: the generators (synth tracks), then the
 * effects. -> the word, bits 0-1 as they leave them. */
unsigned pv_gate(int t, int step, int first, unsigned word)
{
    const pv_gen_trig_fn *g;
    const pv_fire_trig_fn *f;
    unsigned trig = word & (PV_TRIG | PV_LOCK);
    if ((unsigned)t >= PV_TRACKS || (unsigned)step >= GEN_MAX_STEPS)
        return word;
    if (t < PV_SYNTH)
        for (g = ev_gen_trig; *g; g++) {
            (*g)(t, step, first, &trig);
            trig &= PV_TRIG | PV_LOCK;
        }
    for (f = ev_fire_trig; *f; f++) {
        (*f)(t, step, first, &trig);
        trig &= PV_TRIG | PV_LOCK;
    }
    return (word & ~(PV_TRIG | PV_LOCK)) | trig;
}

static int cond_of(int t, int step, int pass)
{
    const pv_fire_cond_fn *h;
    int was;
    if ((unsigned)t >= PV_TRACKS)
        return pass;
    for (h = ev_fire_cond; *h; h++) {
        was = pass;
        (*h)(t, step, &pass);
        if (pass < -1 || pass > 1)
            pass = was;
    }
    return pass;
}

/* After a trig condition's call: fails, its answer (0 passes). -> the answer. */
int pv_cond(int t, int step, int fails)
{
    int pass = cond_of(t, step, fails == 0);
    if (pass == -1 || pass == (fails == 0))
        return fails;
    return pass ? 0 : 1;
}

/* A probability before it is asked. -> the probability to ask with:
 * 100 always passes, 0 never (1.44 0x400fdce0). */
int pv_prob(int t, int step, int prob)
{
    int pass = cond_of(t, step, -1);
    return pass == 1 ? 100 : pass == 0 ? 0 : prob;
}

/* The notes a fired note trig plays, or 0: the step's own. */
const signed char *pv_notes(int t, int step, unsigned word, const unsigned char *trk)
{
    const pv_gen_notes_fn *g;
    const pv_fire_notes_fn *f;
    const signed char *own;
    signed char *n;
    int generated, i;
    if ((unsigned)t >= PV_TRACKS || (unsigned)step >= GEN_MAX_STEPS || !(word & DN_STEP_TRIG))
        return 0;
    generated = !(((const unsigned short *)trk)[step] & DN_STEP_TRIG); /* fires with no stored note trig */
    if (!generated && !ev_fire_notes[0] && (t >= PV_SYNTH || !ev_gen_notes[0]))
        return 0;                       /* nothing to change: the step's own */
    own = (const signed char *)trk + DN_TR_NOTE_LOCK + 8 * step;
    n = notes_buf[t];                   /* no handler writes the pattern */
    for (i = 0; i < 8; i++)
        n[i] = generated ? (i ? 0 : (signed char)trk[DN_TR_DEF_NOTE1]) : own[i];   /* as a stock single-note trig */
    if (t < PV_SYNTH)
        for (g = ev_gen_notes; *g; g++)
            (*g)(t, step, generated, n);
    for (f = ev_fire_notes; *f; f++)
        (*f)(t, step, n);
    if (generated)
        return n;
    for (i = 0; i < 8 && n[i] == own[i]; i++)
        ;
    return i == 8 ? 0 : n;
}

int pv_vel(int t, int step, int v)
{
    const pv_fire_vel_fn *h;
    if ((unsigned)t >= PV_TRACKS || !ev_fire_vel[0])
        return v;
    for (h = ev_fire_vel; *h; h++) {
        (*h)(t, step, &v);
        v = v < 0 ? 0 : v > 127 ? 127 : v;
    }
    return v;
}

/* A lock into the event's list (1.44: the synth fire's, read in its lock
 * resolve 0x400944cc): the slot's entry if it has one, else a new one. */
static void lock_set(unsigned char *list, const struct pv_lock *k)
{
    unsigned *count = (unsigned *)(list + LIST_COUNT);
    unsigned i, n = *count < LOCKS_MAX ? *count : LOCKS_MAX;
    unsigned char *e;
    for (i = 0; i < n; i++) {
        e = list + LIST_PAIRS + LIST_STRIDE * i;
        if (*(unsigned short *)e == k->slot) {
            *(short *)(e + 2) = k->value;
            return;
        }
    }
    if (n >= LOCKS_MAX)
        return;
    e = list + LIST_PAIRS + LIST_STRIDE * n;
    *(unsigned short *)e = k->slot;
    *(short *)(e + 2) = k->value;
    *count = n + 1;
}

/* The synth fire's lock list (0: none) after its own locks. */
void pv_locks(int t, int step, unsigned char *list)
{
    struct pv_lock got[PV_LOCKS];
    const pv_fire_locks_fn *h;
    int n = 0, i;
    if ((unsigned)t >= PV_SYNTH || !ev_fire_locks[0] || !IN_DDR(list))
        return;
    for (h = ev_fire_locks; *h && n < PV_LOCKS; h++) {
        int k = (*h)(t, step, got + n, PV_LOCKS - n);
        if (k > 0 && k <= PV_LOCKS - n)
            n += k;
    }
    for (i = 0; i < n; i++)
        if (got[i].slot < PV_SLOTS)     /* a sound slot, 0..78 */
            lock_set(list, &got[i]);
}

/* ---- the audio block (the audio interrupt, pvbase.s pv_site_block) ------ */
/* blk80: the block's words (DN_BLOCK_VOICE0 shorts in, voice 0's slot 0) */
void pv_block(short *blk80)
{
    const pv_render_params_fn *h;
    for (h = ev_render_params; *h; h++)
        (*h)(blk80 + DN_BLOCK_VOICE0);
}

/* ---- the key-LED frame (UI task, pvbase.s pv_site_leds) ----------------- */
void seqp_leds(void *mgr);

void pv_leds(void *mgr)
{
    const pv_leds_fn *h;
    seqp_leds(mgr);
    for (h = ev_key_leds; *h; h++)
        (*h)(mgr);
}

/* ---- ev_hold ------------------------------------------------------------ */
/* ev_hold: a track key held while our page is open stays ours (the page
 * takes every key; the Mod Menu would otherwise open over it). */
int pv_hold(void *brain, void *ev, int track)
{
    (void)brain; (void)ev; (void)track;
    return seqpage_is_open();
}
