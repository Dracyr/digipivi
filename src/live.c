/* SPDX-License-Identifier: GPL-2.0-or-later */
/* live: see live.h. The facade over euc.c (the rhythm) and tur.c (the
 * register and melody), as 0.9 behaved: the clock runs only for a track
 * whose rhythm is on, and a note plays only with the rhythm on.
 * tools/test_live.py checks it against tools/live_ref.py. */
#include "live.h"

struct live_clock live_clocks[LIVE_TRACKS];
static int clock_len[LIVE_TRACKS];     /* the clocks' lengths (live_tick) */
unsigned live_gen;

static int clampi(int v, int lo, int hi)
{
    return v < lo ? lo : v > hi ? hi : v;
}

static int reg_pending(int t)
{
    return tur_tracks[t].reg.dirty;
}

/* the register the rhythm's SR parts read: tur's */
static const struct euc_reg reg_ops = { tur_buf, tur_len, tur_builds, tur_use, reg_pending };

/* as 0.9's catch_up: the register, then the rhythm */
static void catch_up(int t)
{
    tur_catch_up(t);
    euc_catch_up(t);
}

void live_set_entropy(unsigned (*fn)(void))
{
    tur_set_entropy(fn);
}

void live_init(void)
{
    int t;
    live_gen++;
    for (t = 0; t < LIVE_TRACKS; t++) {
        clock_reset(&live_clocks[t]);
        clock_len[t] = 16;
    }
    tur_init(live_clocks);
    euc_init(live_clocks);
    euc_set_reg(&reg_ops);
}

int live_get(int t, int param)
{
    if ((unsigned)param >= LP_COUNT)
        return 0;
    return param < LIVE_RHYTHM_PARAMS ? euc_get(t, param) : tur_get(t, param - LIVE_RHYTHM_PARAMS);
}

int live_set(int t, int param, int v)
{
    if ((unsigned)t >= LIVE_TRACKS || (unsigned)param >= LP_COUNT)
        return 0;
    catch_up(t);                        /* the steps played keep the old values */
    if (param < LIVE_RHYTHM_PARAMS) {
        v = euc_set(t, param, v);       /* ON 1: tur_use, a seed */
        if (param == LP_ON && !v)
            tur_tracks[t].reg.dirty = 1;
    } else {
        v = tur_set(t, param - LIVE_RHYTHM_PARAMS, v);
    }
    live_gen++;
    return v;
}

int live_get_part(int t, int part, int param)
{
    return euc_get_part(t, part, param);
}

int live_set_part(int t, int part, int param, int v)
{
    if ((unsigned)part >= PARTS_N || (unsigned)param >= EPP_COUNT)
        return 0;
    v = euc_set_part(t, part, param, v);
    live_gen++;
    return v;
}

void live_force(int t, int part, int step, int state)
{
    if ((unsigned)part >= PARTS_N || (unsigned)step >= GEN_MAX_STEPS)
        return;
    euc_force(t, part, step, state);
    live_gen++;
}

void live_set_note(int t, int note)
{
    tur_set_note(t, note);
}

void live_set_kbd(int t, int scale, int root)
{
    tur_set_kbd(t, scale, root);
}

void live_set_stored(int t, gen_mask m)
{
    euc_set_stored(t, m);
}

void live_set_write(int t, int on)
{
    tur_set_write(t, on);
}

unsigned live_tick(const int *track_len, int master)
{
    unsigned changed;
    int t;
    for (t = 0; t < LIVE_TRACKS; t++)
        clock_len[t] = clampi(track_len[t], 1, GEN_MAX_STEPS);
    changed = tur_tick(track_len, master);      /* the register before the rhythm that reads it */
    return changed | euc_tick(track_len);
}

void live_stop(void)
{
    tur_stop();
}

int live_note(int t, int step)
{
    if ((unsigned)t >= LIVE_TRACKS || (unsigned)step >= GEN_MAX_STEPS || !euc_get(t, EP_ON))
        return -1;
    return tur_note(t, live_clocks[t].parity, step);
}

gen_mask live_current_mask(int t)
{
    return euc_current_mask(t);
}

gen_mask live_display_mask(int t)
{
    if ((unsigned)t >= LIVE_TRACKS)
        return 0;
    tur_catch_up(t);
    return euc_display_mask(t);
}

int live_snapshot(int t, gen_mask *m, signed char *notes)
{
    gen_mask next;
    unsigned par;
    int s, len, pitch;
    if ((unsigned)t >= LIVE_TRACKS)
        return 0;
    tur_catch_up(t);
    len = euc_snapshot(t, m, &next);
    par = live_clocks[t].parity & 1;
    pitch = tur_get(t, TP_PITCH);
    for (s = 0; s < GEN_MAX_STEPS; s++)
        notes[s] = (signed char)(!pitch ? -1 : sreg_note(&tur_tracks[t].reg, (next >> s & 1) ? par ^ 1 : par, s));
    return len;
}

int live_part_rows(int t, gen_mask *out)
{
    if ((unsigned)t >= LIVE_TRACKS)
        return 0;
    tur_catch_up(t);
    return euc_part_rows(t, out);
}

int live_hits(int t)
{
    return euc_hits(t);
}

void live_part_counts(int t, int *lens, int *pulses)
{
    euc_part_counts(t, lens, pulses);
}

int live_dens_step(int t, int k, int steps)
{
    int v;
    if ((unsigned)t >= LIVE_TRACKS || k >= PARTS_N)
        return 0;
    tur_catch_up(t);
    v = euc_dens_step(t, k, steps);
    live_gen++;
    return v;
}

int live_len_step(int t, int k, int steps)
{
    int v;
    if ((unsigned)t >= LIVE_TRACKS || (unsigned)k >= PARTS_N)
        return 0;
    v = euc_len_step(t, k, steps);
    live_gen++;
    return v;
}

int live_view(int t, int playing, struct gen_sr *sr)
{
    const struct gen_sr *now;
    if ((unsigned)t >= LIVE_TRACKS)
        return -1;
    catch_up(t);
    now = &tur_tracks[t].reg.sr_now;
    sr->bits = now->bits;
    sr->seed = now->seed;
    sr->length = now->length;
    sr->prob = now->prob;
    return playing && euc_get(t, EP_ON) ? euc_tracks[t].now : -1;
}

int live_gate(int t, int step, int first)
{
    unsigned par;
    if ((unsigned)t >= LIVE_TRACKS || (unsigned)step >= GEN_MAX_STEPS || !euc_tracks[t].on)
        return -1;
    par = first ? clock_step(&live_clocks[t], step, clock_len[t]) : live_clocks[t].parity;
    return euc_gate(t, step, par);
}
