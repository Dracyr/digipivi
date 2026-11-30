/* SPDX-License-Identifier: GPL-2.0-or-later */
/* pvturing: the shift register and its melody (src/tur.c) on pvbase
 * (src/pv.h).
 *   ev_tick (order 30, before a rhythm reads the register): the track's
 *     NOTE and keyboard, the lengths from pvbase -> tur_tick; re-arm while
 *     stopped; a stop -> tur_stop.
 *   ev_gen_notes: the register's note for the trigs PTCH picks (ABS, WALK:
 *     a rhythm's generated trigs, every trig on a track with none; ABS+,
 *     WALK+: every trig; its locks kept, a chord made one note).
 *   pv_register: the register for a rhythm's SR parts and freeze.
 *   The seed of a track's first use: DMA timer 0's free-running counter,
 *     which the firmware itself reads as a timestamp (docs/findings/seqpage08.md).
 *   Project data: block 'PVTU' (src/pdblock.h; tur.h's TP_* numbering). */
#include "target/dn1_144.h"
#include "base/pv.h"
#include "turing/turing.h"
#include "base/pdblock.h"

#define IN_DDR(p) ((unsigned)(p) >= 0x40000000u && (unsigned)(p) < 0x48000000u)
#define DTCN0_AT 0xfc07000cu            /* MCF5441x DTCN0: free-running, read only */
#define TUR_PD_SIZE 76                  /* 4-byte variable length + 72 bytes (global + pat_pitch) */
#define PAT_PITCH_GET(v, t) (((v) >> (3 * (t))) & 7)

static int current_pattern(void)
{
    const unsigned char *pat = fw_pattern;
    int n;
    if (!IN_DDR(pat))
        return -1;
    n = (int)((unsigned)pat[DN_PATDATA_CURPAT_OFF] << 24 |
              (unsigned)pat[DN_PATDATA_CURPAT_OFF + 1] << 16 |
              (unsigned)pat[DN_PATDATA_CURPAT_OFF + 2] << 8 |
              (unsigned)pat[DN_PATDATA_CURPAT_OFF + 3]);
    return (unsigned)n < PDB_PATTERNS ? n : -1;
}

static unsigned entropy(void)
{
    unsigned v = *(volatile unsigned *)DTCN0_AT;
    return v ^ (v >> 15);               /* the low bits move fastest: mix in the high ones */
}

static int inited, was_stopped;
unsigned tur_played;                    /* notes given (tests) */

/* ---- project data ------------------------------------------------------- */
unsigned tur_pd_data[TUR_PD_SIZE / 4];  /* core copies this to/from the project */
static unsigned pd_tmp[TUR_PD_SIZE / 4];
static short pd_def[PDB_TRACKS * TP_COUNT];
static unsigned short pat_pitch[PDB_PATTERNS]; /* 3 bits/track: TP_PITCH per pattern */
static int cur_pat1;                    /* current pattern + 1; 0 before first sync */
static unsigned short last_pitch;       /* packed TP_PITCH at last sync */
static unsigned pd_gen1;                /* tur_gen + 1 when the block was packed; 0 never */
static unsigned pd_full;                /* entries left out at the last packing (evidence) */
unsigned tur_pd_loads, tur_pd_found;    /* evidence */

static int pd_skip(int f)
{
    (void)f;
    return 0;
}

static void pd_set(int t, int f, int v)
{
    tur_set(t, f, v);
}

/* Version 3: PTCH holds P.MODE; no QUANTIZER. Older blocks are not read. */
static const struct pdb pd = { tur_pd_data, pd_tmp, pd_def, TUR_PD_SIZE, TP_COUNT, 3,
                         tur_get, pd_set, pd_skip, &pd_full, 0, pat_pitch, TP_PITCH };

static unsigned short pack_pitch(void)
{
    unsigned short m = 0;
    int t;
    for (t = 0; t < PV_SYNTH; t++)
        m |= (unsigned short)((tur_tracks[t].reg.pitch & 7) << (3 * t));
    return m;
}

static void apply_pat_pitch(unsigned short packed)
{
    int t;
    for (t = 0; t < PV_SYNTH; t++)
        tur_set(t, TP_PITCH, PAT_PITCH_GET(packed, t));
    last_pitch = packed;
}

static void init(void)
{
    int p;
    tur_init(PV_CLOCKS);
    tur_set_entropy(entropy);
    pdb_defaults(&pd);
    for (p = 0; p < PDB_PATTERNS; p++)
        pat_pitch[p] = 0;
    cur_pat1 = 0;
    last_pitch = 0;
    inited = 1;
}

/* core: after a project's data is in RAM (a load, the boot's working copy,
 * SysEx) or a new project (found 0, our block zeroed): the defaults, then
 * a block of ours on top. */
void tur_pd_loaded(int found)
{
    int r = 0, p;
    tur_pd_loads++;
    init();
    if (found) {
        r = pdb_apply(&pd);
        if (r)
            tur_pd_found++;
    }
    p = current_pattern();
    if (p < 0)
        p = 0;
    cur_pat1 = p + 1;
    if (r == 2)
        apply_pat_pitch(pat_pitch[p]);
    else {
        last_pitch = pack_pitch();      /* legacy block (or fresh): apply TP_PITCH to current pattern */
        pat_pitch[p] = last_pitch;
    }
    pd_gen1 = 0;
}

const struct core_projdata tur_pd = { 0x50565455u /* 'PVTU' */, TUR_PD_SIZE | CORE_PROJDATA_VARIABLE,
                                      tur_pd_data, tur_pd_loaded };

/* ---- the tick ----------------------------------------------------------- */
int tur_master;                         /* the master length the engine was given (tools/srcheck.py) */

static void pattern_sync(void)
{
    int p = current_pattern();
    unsigned short packed;
    if (p < 0)
        p = 0;
    if (cur_pat1 && p + 1 != cur_pat1) {
        cur_pat1 = p + 1;
        apply_pat_pitch(pat_pitch[p]);
        pv_redraw();
        return;
    }
    if (!cur_pat1)
        cur_pat1 = p + 1;
    packed = pack_pitch();
    if (packed != last_pitch || pat_pitch[p] != packed) {
        pat_pitch[p] = packed;
        last_pitch = packed;
        pd_gen1 = 0;
    }
}

void tur_ev_tick(void *ctrl)
{
    struct sq_track info;
    int lens[PV_SYNTH], t, stopped;
    (void)ctrl;
    if (!inited)
        init();
    pattern_sync();
    if (tur_gen + 1 != pd_gen1) {       /* a save holds the settings as they are */
        pd_gen1 = tur_gen + 1;
        pdb_store(&pd);
    }
    for (t = 0; t < PV_SYNTH; t++) {    /* only a change rebuilds */
        if (sq_track_info(t, &info, sizeof info))
            return;                     /* no pattern yet */
        lens[t] = info.len;
        tur_master = info.master;
        tur_set_note(t, info.note);
        tur_set_kbd(t, info.scale, info.root);
    }
    stopped = pv_stopped();
    if (stopped && !was_stopped)
        tur_stop();
    was_stopped = stopped;
    sq_rearm(tur_tick(lens, tur_master));
}

/* ---- the step fire (interrupt level) ------------------------------------ */
/* a rhythm plays track t (pveuclid installed and on) */
static int rhythm_on(int t)
{
    const struct pv_rhythm *r = pv_rhythm[0];
    return r && r->on(t);
}

void tur_ev_notes(int t, int step, int generated, signed char notes[8])
{
    int mode, n, i, p;
    if ((unsigned)t >= PV_SYNTH || !inited)
        return;
    p = current_pattern();
    if (p >= 0 && cur_pat1 && p + 1 != cur_pat1 && PAT_PITCH_GET(pat_pitch[p], t) == TUR_PITCH_OFF)
        return;                         /* PTCH off on the new pattern (before UI tick catches up) */
    mode = tur_tracks[t].reg.pitch;
    if (mode == TUR_PITCH_OFF || (!tur_pitch_all(mode) && !generated && rhythm_on(t)))
        return;                         /* a stored trig among a rhythm's keeps its own notes */
    n = tur_note(t, sq_clock[t].parity, step);
    if (n < 0)
        return;
    notes[0] = (signed char)n;
    for (i = 1; i < 8; i++)
        notes[i] = 0;                   /* as a stock single-note trig */
    tur_played++;
}

/* ---- the register, for a rhythm ----------------------------------------- */
static int pending(int t)
{
    return tur_tracks[t].reg.dirty;
}

static int pitch_of(int t)
{
    return tur_get(t, TP_PITCH);
}

static void baked(int t)
{
    tur_set(t, TP_PITCH, TUR_PITCH_OFF);
}

const struct pv_register tur_register = { { tur_buf, tur_len, tur_builds, tur_use, pending }, tur_note, pitch_of,
                                          baked };
