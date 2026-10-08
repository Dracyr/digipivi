/* SPDX-License-Identifier: GPL-2.0-or-later */
/* pvturing: the shift register and its melody (src/tur.c) on pvbase
 * (src/pv.h).
 *   ev_tick (order 30, before a rhythm reads the register): the track's
 *     NOTE and keyboard from pvbase -> tur_tick; re-arm while stopped.
 *   ev_step_note: the register's note for the trigs PTCH picks (TRIG: the
 *     generated ones, a rhythm's; REPL: every trig that fires, its locks kept,
 *     a chord made one note).
 *   pv_register: the register for a rhythm's SR parts and freeze.
 *   The seed of a track's first use: DMA timer 0's free-running counter,
 *     which the firmware itself reads as a timestamp (docs/findings/seqpage08.md).
 *   Project data: block 'PVTU' (src/pdblock.h; tur.h's TP_* numbering, never
 *     TP_P_ROOT or TP_P_BASE: the track's NOTE gives them). */
#include "dn1_144.h"
#include "pv.h"
#include "tur.h"
#include "pdblock.h"

#define DTCN0_AT 0xfc07000cu            /* MCF5441x DTCN0: free-running, read only */
#define TUR_PD_SIZE 48

static unsigned entropy(void)
{
    unsigned v = *(volatile unsigned *)DTCN0_AT;
    return v ^ (v >> 15);               /* the low bits move fastest: mix in the high ones */
}

static int inited;
static signed char notes[PV_SYNTH][8];
unsigned tur_played;                    /* notes given (tests) */

/* ---- project data ------------------------------------------------------- */
unsigned tur_pd_data[TUR_PD_SIZE / 4];  /* core copies this to/from the project */
static unsigned char pd_tmp[TUR_PD_SIZE];
static short pd_def[PDB_TRACKS * TP_COUNT];
static unsigned pd_gen1;                /* tur_gen + 1 when the block was packed; 0 never */
static unsigned pd_full;                /* entries left out at the last packing (evidence) */
unsigned tur_pd_loads, tur_pd_found;    /* evidence */

static int pd_skip(int f)
{
    return f == TP_P_ROOT || f == TP_P_BASE;
}

static int pd_v1;                       /* a version 1 block is being read */

static void pd_set(int t, int f, int v)
{
    if (pd_v1 && f == TP_P_ANCHOR)
        v *= 16;                        /* 0.11 counted loops: as steps of a 16-step loop */
    tur_set(t, f, v);
}

/* Version 1 (0.11): ANCH 0 (never) by default, in loops. */
static void pd_prior(int on)
{
    int t;
    pd_v1 = on;
    for (t = 0; on && t < PDB_TRACKS; t++)
        tur_set(t, TP_P_ANCHOR, 0);
}

static const struct pdb pd = { (unsigned char *)tur_pd_data, pd_tmp, pd_def, TUR_PD_SIZE, TP_COUNT, 2,
                         tur_get, pd_set, pd_skip, &pd_full, pd_prior };

static void init(void)
{
    tur_init(pv_clocks);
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

struct pv_pd_desc { unsigned tag, size; void *data; void (*loaded)(int); };
const struct pv_pd_desc tur_pd = { 0x50565455u /* 'PVTU' */, TUR_PD_SIZE, tur_pd_data, tur_pd_loaded };

/* ---- the tick ----------------------------------------------------------- */
void tur_ev_tick(void *ctrl)
{
    int t;
    (void)ctrl;
    if (!inited)
        init();
    if (tur_gen + 1 != pd_gen1) {       /* a save holds the settings as they are */
        pd_gen1 = tur_gen + 1;
        pdb_store(&pd);
    }
    if (!pv_ready)
        return;
    for (t = 0; t < PV_SYNTH; t++) {    /* only a change rebuilds */
        tur_set_note(t, pv_note[t]);
        tur_set_kbd(t, pv_kscale[t], pv_kroot[t]);
    }
    pv_rearm(tur_tick(pv_lens));
}

/* ---- the step fire (interrupt level) ------------------------------------ */
const signed char *tur_ev_note(int t, int step, unsigned word, int generated, const unsigned char *trk)
{
    int mode, n, i;
    (void)word; (void)trk;
    if ((unsigned)t >= PV_SYNTH || !inited)
        return 0;
    mode = tur_tracks[t].reg.pitch;
    if (mode == TUR_PITCH_OFF || (mode == TUR_PITCH_TRIG && !generated))
        return 0;                       /* TRIG: a stored trig keeps its own notes */
    n = tur_note(t, pv_clocks[t].parity, step);
    if (n < 0)
        return 0;
    notes[t][0] = (signed char)n;
    for (i = 1; i < 8; i++)
        notes[t][i] = 0;                /* as a stock single-note trig */
    tur_played++;
    return notes[t];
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

const struct pv_register tur_register = { { tur_buf, tur_len, tur_builds, tur_use, pending }, tur_note, pitch_of };
