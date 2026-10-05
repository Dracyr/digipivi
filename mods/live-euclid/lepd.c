/* SPDX-License-Identifier: GPL-2.0-or-later */
/* live-euclid on core-dn1 2.2 (LE_CORE22): the engine's settings saved with
 * the project (core_projdata, docs/findings/core22.md), and the Mod Menu
 * entry and hold (core_menu, ev_hold).
 *
 * Project data: one block, tag 'LEUC', LE_PD_SIZE bytes, in the 480-byte
 * gap of the project header that every mod shares (the macro mod's TBL1
 * takes 328 of the 472: 128 + 8 still fit beside it). One block per
 * project, not per pattern, as the engine's settings are today.
 * The block is sparse: only what differs from the engine's defaults, so a
 * typical project fits in 128 bytes.
 *   +0 version, +1 count n, then n entries of 3 bytes:
 *      key = synth track (0-3) << 6 | field, value s16 big-endian;
 *      field (live.h's numbering) 0..22 = live_set's LP_ON..LP_P_ANCHOR,
 *      23 + part*8 + LPP_* = the parts, 55 = LP_TRIG (0.7).
 *   Version 1 (0.6, 0.7): sparse against 0.7's defaults (MODE BOOLEAN, SEED
 *   1 + t, SCALE pentatonic). 0.7 added field 55 only, so a 0.6 save loads in 0.7 and later.
 *   Version 2 (0.8): sparse against 0.8's defaults (MODE LOCKED, SCALE KBD,
 *   SEED 0 = none yet; a track switched on has one, so it is saved). A version-1
 *   block loads in 0.8 from 0.7's defaults, so a save with no MODE entry is
 *   BOOLEAN, one with no SEED entry runs on 1 + t and one with no SCALE
 *   entry is pentatonic, as it played in 0.7.
 *   0.9 writes version 2 too (its defaults are 0.8's). Its page has no
 *   track ROT: a loaded one is added to every part's ROT and set to 0
 *   (the same pattern; parts_pattern adds the two).
 *   0.7 and 0.6 ignore a version-2 block (they load only version 1): the
 *   project then starts from their defaults.
 *   Not saved and not loaded (0.8): LP_LEN (no longer on the page: the
 *   track's length is used), LP_P_ROOT and LP_P_BASE (the track's NOTE).
 *   Entries past the block's room are left out (le_pd_full counts them).
 * le_pd_tick (UI task, ev_tick) packs the engine into le_pd_data whenever
 * a setting changed (live_gen), so a save (core serializes our RAM as it is) always holds
 * the current settings; le_pd_loaded applies a loaded block. */
#include "live.h"
#include "seqpage.h"

#ifndef LE_PD_SIZE
#define LE_PD_SIZE 128
#endif
#define PD_TRACKS 4
#define PD_FIELDS LIVE_FIELDS
#define PD_MAX ((LE_PD_SIZE - 2) / 3)
#define PD_VERSION 2

/* fields the block never carries (0.8): see above; 0.9 also TRIG (the
 * combine left the page: a track's own trigs are a part source, TRK) */
static int pd_skip(int f)
{
    return f == LP_LEN || f == LP_P_ROOT || f == LP_P_BASE || f == LIVE_FIELD_TRIG;
}

void le_init(void);                     /* le.c: defaults (and test presets) */

unsigned le_pd_data[LE_PD_SIZE / 4];    /* core copies this to/from the project */
static unsigned char pd_tmp[LE_PD_SIZE];
static short pd_def[PD_TRACKS][PD_FIELDS];
unsigned le_pd_full, le_pd_loads, le_pd_found;   /* evidence */

static int field_get(int t, int f)
{
    if (f < LIVE_FIELD_PARTS)
        return live_get(t, f);
    if (f == LIVE_FIELD_TRIG)
        return live_get(t, LP_TRIG);
    f -= LIVE_FIELD_PARTS;
    return live_get_part(t, f / LPP_COUNT, f % LPP_COUNT);
}

static void field_set(int t, int f, int v)
{
    if (f < LIVE_FIELD_PARTS)
        live_set(t, f, v);
    else if (f == LIVE_FIELD_TRIG)
        live_set(t, LP_TRIG, v);
    else {
        f -= LIVE_FIELD_PARTS;
        live_set_part(t, f / LPP_COUNT, f % LPP_COUNT, v);
    }
}

/* le_init calls this right after live_init, before any test preset. */
void le_pd_defaults(void)
{
    int t, f;
    for (t = 0; t < PD_TRACKS; t++)
        for (f = 0; f < PD_FIELDS; f++)
            pd_def[t][f] = (short)field_get(t, f);
}

static int pack(unsigned char *b)
{
    int t, f, n = 0, full = 0, i;
    for (i = 0; i < LE_PD_SIZE; i++)
        b[i] = 0;
    for (t = 0; t < PD_TRACKS; t++)
        for (f = 0; f < PD_FIELDS; f++) {
            int v = field_get(t, f);
            if (pd_skip(f) || (short)v == pd_def[t][f])
                continue;
            if (n == PD_MAX) {
                full++;
                continue;
            }
            b[2 + 3 * n] = (unsigned char)(t << 6 | f);
            b[3 + 3 * n] = (unsigned char)(v >> 8);
            b[4 + 3 * n] = (unsigned char)v;
            n++;
        }
    b[0] = PD_VERSION;
    b[1] = (unsigned char)n;
    return full;
}

static unsigned pd_gen = ~0u;           /* live_gen when le_pd_data was packed */

void le_pd_tick(void)
{
    unsigned char *d = (unsigned char *)le_pd_data;
    int i, full;
    if (live_gen == pd_gen)
        return;                         /* nothing changed: an idle tick costs nothing */
    pd_gen = live_gen;
    full = pack(pd_tmp);
    le_pd_full = (unsigned)full;
    for (i = 0; i < LE_PD_SIZE; i++)
        if (d[i] != pd_tmp[i])
            break;
    if (i == LE_PD_SIZE)
        return;
    for (i = 0; i < LE_PD_SIZE; i++)
        d[i] = pd_tmp[i];
}

/* core: after a project's data is in RAM (a load, the boot's working copy,
 * SysEx) or a new project (found 0, our block zeroed). Either way the
 * engine starts again from its defaults (le_init: test builds get their
 * presets back); a block of ours is then applied on top. */
void le_pd_loaded(int found)
{
    const unsigned char *d = (const unsigned char *)le_pd_data;
    int i, n;
    le_pd_loads++;
    if (found && d[0] >= 1 && d[0] <= PD_VERSION) {
        int t;
        le_init();                      /* ready (and the defaults known) ... */
        live_init();                    /* ... then plain defaults, no test presets */
        le_pd_found++;
        if (d[0] == 1)                  /* 0.6/0.7: sparse against 0.7's defaults */
            for (t = 0; t < PD_TRACKS; t++) {
                live_set(t, LP_MODE, PARTS_BOOLEAN);
                live_set(t, LP_SR_SEED, 1 + t);
                live_set(t, LP_P_SCALE, PITCH_PENTATONIC);
            }
        n = d[1];
        if (n > PD_MAX)
            n = PD_MAX;
        for (i = 0; i < n; i++) {
            int k = d[2 + 3 * i], t = k >> 6, f = k & 63;
            int v = (short)(d[3 + 3 * i] << 8 | d[4 + 3 * i]);
            if (t < PD_TRACKS && f < PD_FIELDS && !pd_skip(f))
                field_set(t, f, v);
        }
        for (t = 0; t < PD_TRACKS; t++) {   /* 0.9: no track ROT on the page: into the parts' */
            int r = live_get(t, LP_ROT), k;
            if (!r)
                continue;
            for (k = 0; k < PARTS_N; k++)
                live_set_part(t, k, LPP_ROT, live_get_part(t, k, LPP_ROT) + r);
            live_set(t, LP_ROT, 0);
        }
    } else {
        le_init();
    }
    le_pd_tick();                       /* the block now says what the engine holds */
}

/* ---- the Mod Menu (core_menu) ------------------------------------------- */
unsigned seqp_n_select;                 /* the page's "s" counter: item.s's in 2.0a builds */

static void menu_open(void *brain, void *ev, int track)
{
    (void)brain; (void)ev; (void)track;   /* the track key held is the active track */
    seqp_n_select++;
    seqpage_open(0);
}

struct le_menu_entry { const char *name; void (*open)(void *, void *, int); };
const struct le_menu_entry le_menu = { "EUCLID SEQUENCER", menu_open };

/* ev_hold: a track key held while our page is open stays ours (the page
 * takes every key; the Mod Menu would otherwise open over it). */
int le_hold(void *brain, void *ev, int track)
{
    (void)brain; (void)ev; (void)track;
    return seqpage_is_open();
}

/* ---- the project-data descriptor (core_projdata) ------------------------ */
struct le_pd_desc { unsigned tag, size; void *data; void (*loaded)(int); };
const struct le_pd_desc le_pd = { 0x4c455543u /* 'LEUC' */, LE_PD_SIZE, le_pd_data, le_pd_loaded };
