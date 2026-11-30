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

#define DTCN0_AT 0xfc07000cu            /* MCF5441x DTCN0: free-running, read only */
#define TUR_PD_SIZE 52                  /* 4-byte variable length + 48 bytes (15 entries) */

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
                         tur_get, pd_set, pd_skip, &pd_full, 0 };

static void init(void)
{
    tur_init(PV_CLOCKS);
    tur_set_entropy(entropy);
    pdb_defaults(&pd);
    inited = 1;
}

/* core: after a project's data is in RAM (a load, the boot's working copy,
 * SysEx) or a new project (found 0, our block zeroed): the defaults, then
 * a block of ours on top. */
void tur_pd_loaded(int found)
{
    tur_pd_loads++;
    init();
    if (found && pdb_apply(&pd))
        tur_pd_found++;
    pd_gen1 = 0;
}

const struct core_projdata tur_pd = { 0x50565455u /* 'PVTU' */, TUR_PD_SIZE | CORE_PROJDATA_VARIABLE,
                                      tur_pd_data, tur_pd_loaded };

/* ---- the tick ----------------------------------------------------------- */
int tur_master;                         /* the master length the engine was given (tools/srcheck.py) */

void tur_ev_tick(void *ctrl)
{
    struct sq_track info;
    int lens[PV_SYNTH], t, stopped;
    (void)ctrl;
    if (!inited)
        init();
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
    int mode, n, i;
    if ((unsigned)t >= PV_SYNTH || !inited)
        return;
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
