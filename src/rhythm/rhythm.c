/* SPDX-License-Identifier: GPL-2.0-or-later */
/* euc: see euc.h. tools/test_live.py checks it, through live.c's facade,
 * against tools/live_ref.py. */
#include "rhythm/rhythm.h"
#include <stddef.h>
#include "base/assert.h"

struct euc_track euc_tracks[EUC_TRACKS];
unsigned euc_gen;
unsigned euc_builds;                    /* mask builds (tests: a register change builds only tracks hearing it) */
static const struct live_clock *clk;    /* the caller's clocks */
static const struct euc_reg *reg;       /* the register SR parts read, or 0 */
/* For the emulator tools (livecheck, freezecheck): struct euc_track as this
 * compiler lays it out (gcc versions differ). */
const unsigned short euc_layout[4] = {
    sizeof(struct euc_track), offsetof(struct euc_track, cfg), sizeof(struct parts_part),
    offsetof(struct euc_track, stored)
};

static int clampi(int v, int lo, int hi)
{
    return v < lo ? lo : v > hi ? hi : v;
}

void euc_set_reg(const struct euc_reg *r)
{
    reg = r;
}

/* ---- the clock ---------------------------------------------------------- */

/* UI task: the step the clock saw last, for the display (the playhead, and
 * which steps show as the next loop). */
static void catch_up(int t, struct euc_track *tr)
{
    unsigned par = clk[t].parity & 1, last = clk[t].last;
    if (last == CLOCK_NONE)
        return;
    if (par != tr->seen) {
        tr->now = -1;
        tr->seen = par;
    }
    if (last >= (unsigned)tr->len)
        last = (unsigned)tr->len - 1;
    if ((int)last > tr->now)
        tr->now = (int)last;
}

void euc_catch_up(int t)
{
    if ((unsigned)t < EUC_TRACKS)
        catch_up(t, &euc_tracks[t]);
}

void euc_init(const struct live_clock *clocks)
{
    int t, i;
    clk = clocks;
    euc_gen++;
    for (t = 0; t < EUC_TRACKS; t++) {
        struct euc_track *tr = &euc_tracks[t];
        struct parts_cfg *c = &tr->cfg;
        tr->on = 0;
        for (i = 0; i < PARTS_N; i++) {
            struct parts_part *p = &c->p[i];
            p->enabled = i == 0;                /* SPLT1: one split over the loop */
            p->logic = GEN_NONE;
            p->invert = p->sr = 0;
            p->density = p->length = p->clustering = p->rotation = 0;
            p->force_on = p->force_off = 0;
        }
        c->mode = PARTS_LOCKED;                 /* SPLT1 (0.12; 0.8-0.11: SPLT4, where DENS
                                                 * moved four pulses per detent) */
        c->listen = 0;
        c->density = 64;                        /* 4 of 16 */
        c->clustering = 128;                    /* Euclid */
        c->rotation = 0;                        /* each part's own only */
        tr->stored = 0;
        tr->len = 16;
        tr->now = -1;
        tr->seen = 0;
        tr->mask[0][0] = tr->mask[0][1] = tr->mask[1][0] = tr->mask[1][1] = 0;
        tr->next_seen = 0;
        tr->reg_builds = 0;
        tr->dirty = 1;
    }
}

int euc_get(int t, int param)
{
    const struct euc_track *tr;
    if ((unsigned)t >= EUC_TRACKS)
        return 0;
    tr = &euc_tracks[t];
    switch (param) {
    case EP_ON:     return tr->on;
    case EP_MODE:   return tr->cfg.mode;
    case EP_LISTEN: return tr->cfg.listen;
    case EP_DENS:   return tr->cfg.density;
    case EP_CLU:    return tr->cfg.clustering;
    default:        return 0;           /* EP_LEN, EP_ROT: always 0 */
    }
}

int euc_set(int t, int param, int v)
{
    struct euc_track *tr;
    if ((unsigned)t >= EUC_TRACKS)
        return 0;
    tr = &euc_tracks[t];
    switch (param) {
    case EP_ON:     v = clampi(v, 0, 1); tr->on = v; break;
    case EP_LEN:    return 0;           /* kept for the saves' numbering */
    case EP_MODE:   v = clampi(v, PARTS_LOCKED, PARTS_BOOLEAN); tr->cfg.mode = (signed char)v; break;
    case EP_LISTEN: v = clampi(v, 0, PARTS_N - 1); tr->cfg.listen = (signed char)v; break;
    case EP_DENS:   v = clampi(v, 0, GEN_ONE); tr->cfg.density = (short)v; break;
    case EP_CLU:    v = clampi(v, 0, GEN_ONE); tr->cfg.clustering = (short)v; break;
    case EP_ROT:    return 0;           /* likewise */
    default:        return 0;
    }
    euc_gen++;
    tr->dirty = 1;
    if (param == EP_ON && v && reg && reg->use)
        reg->use(t);                    /* the register's first use: a seed */
    return v;
}

int euc_get_part(int t, int part, int param)
{
    const struct parts_part *p;
    if ((unsigned)t >= EUC_TRACKS || (unsigned)part >= PARTS_N)
        return 0;
    p = &euc_tracks[t].cfg.p[part];
    switch (param) {
    case EPP_EN:    return p->enabled;
    case EPP_DENS:  return p->density;
    case EPP_LEN:   return p->length;
    case EPP_CLU:   return p->clustering;
    case EPP_ROT:   return p->rotation;
    case EPP_LOGIC: return p->logic;
    case EPP_INV:   return p->invert;
    case EPP_SRC:   return p->sr;
    default:        return 0;
    }
}

int euc_set_part(int t, int part, int param, int v)
{
    struct parts_part *p;
    if ((unsigned)t >= EUC_TRACKS || (unsigned)part >= PARTS_N)
        return 0;
    p = &euc_tracks[t].cfg.p[part];
    switch (param) {
    case EPP_EN:    v = clampi(v, 0, 1); p->enabled = (signed char)v; break;
    case EPP_DENS:  v = clampi(v, -GEN_ONE, GEN_ONE); p->density = (short)v; break;
    case EPP_LEN:   v = clampi(v, -PARTS_WONE, PARTS_WONE); p->length = (short)v; break;
    case EPP_CLU:   v = clampi(v, -GEN_ONE, GEN_ONE); p->clustering = (short)v; break;
    case EPP_ROT:   v = clampi(v, -127, 127); p->rotation = (short)v; break;
    case EPP_LOGIC: v = clampi(v, GEN_NONE, GEN_MASK); p->logic = (signed char)v; break;
    case EPP_INV:   v = clampi(v, 0, 1); p->invert = (signed char)v; break;
    case EPP_SRC:   v = clampi(v, PARTS_SRC_EUC, PARTS_SRC_COUNT - 1); p->sr = (signed char)v; break;
    default:        return 0;
    }
    euc_tracks[t].dirty = 1;
    euc_gen++;
    return v;
}

void euc_force(int t, int part, int step, int state)
{
    struct parts_part *p;
    gen_mask b;
    if ((unsigned)t >= EUC_TRACKS || (unsigned)part >= PARTS_N || (unsigned)step >= GEN_MAX_STEPS)
        return;
    p = &euc_tracks[t].cfg.p[part];
    b = (gen_mask)1 << step;
    p->force_on &= ~b;
    p->force_off &= ~b;
    if (state == 1)
        p->force_on |= b;
    else if (state == 0)
        p->force_off |= b;
    euc_tracks[t].dirty = 1;
    euc_gen++;
}

/* ---- the rhythm --------------------------------------------------------- */

/* Does a part play source src (SR or TRK: boolean mode only)? */
static int uses(const struct parts_cfg *c, int src)
{
    int i;
    if (c->mode != PARTS_BOOLEAN)
        return 0;
    for (i = 0; i < PARTS_N; i++)
        if (c->p[i].sr == src)
            return 1;
    return 0;
}

/* The loop track t plays in buffer b (the register's bits of that loop), and
 * with rows (PARTS_N, or 0) each part's own pattern. */
static gen_mask loop_of(int t, const struct euc_track *tr, unsigned b, gen_mask *rows)
{
    const unsigned *sr = reg && uses(&tr->cfg, PARTS_SRC_SR) ? reg->buf(t, b & 1) : 0;
    PV_ASSERT(tr->len >= 1 && tr->len <= GEN_MAX_STEPS);
    return parts_rows(&tr->cfg, sr, sr ? reg->len(t) : 0, tr->stored, tr->len, rows);
}

static void put_words(unsigned *w, gen_mask m)
{
    w[0] = (unsigned)m;                 /* each a single aligned 32-bit store */
    w[1] = (unsigned)(m >> 32);
}

static gen_mask get_words(const unsigned *w)
{
    return ((gen_mask)w[1] << 32) | w[0];
}

/* The loop in buffer b as the gate plays it. */
static gen_mask mask_of(const struct euc_track *tr, unsigned b)
{
    return get_words(b & 1 ? tr->mask[1] : tr->mask[0]);
}

/* The page's BOOL rows (euc_part_rows): per track and buffer, each part's own
 * pattern, from the same parts_rows call as the mask (computed at a change,
 * not per draw: under the page's draw the generator would be the deepest
 * stack). */
static gen_mask rows[EUC_TRACKS][2][PARTS_N];

/* Both buffers' masks and rows: the same unless a part reads the register. */
static void build(int t, struct euc_track *tr)
{
    gen_mask m = loop_of(t, tr, 0, rows[t][0]);
    int k;
    euc_builds++;
    put_words(tr->mask[0], m);
    if (uses(&tr->cfg, PARTS_SRC_SR)) {
        put_words(tr->mask[1], loop_of(t, tr, 1, rows[t][1]));
        return;
    }
    put_words(tr->mask[1], m);
    for (k = 0; k < PARTS_N; k++)
        rows[t][1][k] = rows[t][0][k];
}

unsigned euc_tick(const int *track_len)
{
    unsigned changed = 0;
    int t;
    for (t = 0; t < EUC_TRACKS; t++) {
        struct euc_track *tr = &euc_tracks[t];
        int len = clampi(track_len[t], 1, GEN_MAX_STEPS), set;
        unsigned rb = reg ? reg->builds(t) : 0, regbuilt = rb != tr->reg_builds;
        gen_mask nx;
        tr->reg_builds = rb;
        if (len != tr->len) {
            tr->len = len;
            tr->dirty = 1;
        }
        catch_up(t, tr);
        set = tr->dirty;
        if (!set && !(regbuilt && uses(&tr->cfg, PARTS_SRC_SR)))
            continue;                   /* a loop wraps with nothing to build: the same masks */
        build(t, tr);
        tr->dirty = 0;
        /* a change: re-arm; the register alone: only if the next loop differs, so a
         * steady pattern costs the stopped sequencer nothing */
        nx = mask_of(tr, tr->seen ^ 1);
        if (set || nx != tr->next_seen)
            changed |= 1u << t;
        tr->next_seen = nx;
    }
    return changed;
}

gen_mask euc_current_mask(int t)
{
    if ((unsigned)t >= EUC_TRACKS)
        return 0;
    return mask_of(&euc_tracks[t], clk[t].parity);
}

void euc_set_stored(int t, gen_mask m)
{
    struct euc_track *tr;
    if ((unsigned)t >= EUC_TRACKS)
        return;
    tr = &euc_tracks[t];
    if (tr->stored == m)
        return;
    tr->stored = m;
    if (uses(&tr->cfg, PARTS_SRC_TRK))
        tr->dirty = 1;
}

/* The steps played (0..past) show as the next loop, the rest as the loop
 * playing; past = -1 while a wrap or change is not built yet (here or in
 * the register). */
static int shown_past(int t, const struct euc_track *tr)
{
    return tr->dirty || (reg && reg->pending && reg->pending(t)) || tr->now < 0 ? -1 : tr->now;
}

gen_mask euc_display_mask(int t)
{
    gen_mask m, next;
    euc_snapshot(t, &m, &next);
    return m;
}

int euc_snapshot(int t, gen_mask *m, gen_mask *next)
{
    struct euc_track *tr;
    gen_mask cur, past;
    unsigned par;
    int p;
    *m = *next = 0;
    if ((unsigned)t >= EUC_TRACKS)
        return 0;
    tr = &euc_tracks[t];
    catch_up(t, tr);
    par = clk[t].parity & 1;
    cur = mask_of(tr, par);
    p = shown_past(t, tr);
    if (p < 0) {                        /* a wrap or change not built yet: the gate's loop */
        *m = cur;
        return tr->len;
    }
    past = gen_low(p + 1);
    *next = past;
    *m = (mask_of(tr, par ^ 1) & past) | (cur & ~past);
    return tr->len;
}

int euc_part_rows(int t, gen_mask *out)
{
    struct euc_track *tr;
    const gen_mask *cur, *nx;
    gen_mask past;
    unsigned par;
    int n, p, k;
    if ((unsigned)t >= EUC_TRACKS)
        return 0;
    tr = &euc_tracks[t];
    if (tr->cfg.mode != PARTS_BOOLEAN)
        return 0;
    catch_up(t, tr);
    par = clk[t].parity & 1;
    n = clampi(tr->cfg.listen, 0, PARTS_N - 1) + 1;
    p = shown_past(t, tr);
    past = p < 0 ? 0 : gen_low(p + 1);
    cur = rows[t][par];
    nx = rows[t][par ^ 1];
    for (k = 0; k < n; k++)
        out[k] = (nx[k] & past) | (cur[k] & ~past);
    return n;
}

int euc_hits(int t)
{
    const struct euc_track *tr = &euc_tracks[t];
    gen_mask m = mask_of(tr, (clk[t].parity & 1) ^ 1);  /* the next loop: all of it built with the values now */
    int h = 0;
    for (; m; m &= m - 1)
        h++;
    return h;
}

void euc_part_counts(int t, int *lens, int *pulses)
{
    const struct euc_track *tr = &euc_tracks[t];
    parts_counts(&tr->cfg, tr->len, lens, pulses);
}

enum { STEP_DENS, STEP_LEN };

/* What a detent of `what` counts with value w (tried, then put back):
 * STEP_DENS the Euclid pulses a density gives, part k's (k >= 0, w its
 * offset) or (k < 0, w the main density) the sum over the Euclid parts in
 * play; STEP_LEN part k's length with its LEN weight offset w. */
static int step_count(struct euc_track *tr, int what, int k, int w)
{
    struct parts_cfg *c = &tr->cfg;
    short *at = what == STEP_LEN ? &c->p[k].length : k >= 0 ? &c->p[k].density : &c->density, was = *at;
    int lens[PARTS_N], pulses[PARTS_N], i, n = 0;
    PV_ASSERT(what == STEP_DENS || k >= 0);
    *at = (short)w;
    parts_counts(c, tr->len, lens, pulses);
    *at = was;
    if (what == STEP_LEN)
        return lens[k];
    if (k >= 0)
        return pulses[k];
    for (i = 0; i < PARTS_N; i++)
        if (c->mode != PARTS_BOOLEAN || (i <= c->listen && c->p[i].sr == PARTS_SRC_EUC))
            n += pulses[i];
    return n;
}

/* The last value from w towards dir (to the end lim) whose count is still w's.
 * The count grows with the value (pulses with density, length with weight):
 * a galloping search, 1, 2, 4.. away until the count changes, then a
 * bisection. A count often spans a few values: a bisection of the whole
 * range would cost more than the scan it replaces. */
static int step_edge(struct euc_track *tr, int what, int k, int w, int dir, int lim)
{
    int c = step_count(tr, what, k, w), lo = w, hi = w, d;  /* lo: same count; hi: not */
    for (d = 1; hi != lim; d *= 2) {
        hi = (lim - w) * dir <= d ? lim : w + d * dir;
        if (step_count(tr, what, k, hi) != c)
            break;
        lo = hi;
    }
    if (lo == lim)
        return lim;
    while ((hi - lo) * dir > 1) {
        int mid = lo + (hi - lo) / 2;
        if (step_count(tr, what, k, mid) == c)
            lo = mid;
        else
            hi = mid;
    }
    PV_ASSERT(step_count(tr, what, k, lo) == c);
    PV_ASSERT(step_count(tr, what, k, lo + dir) != c);
    return lo;
}

/* From v, steps times: to the middle of the range of the next count towards
 * the sign of steps, between lo and hi; stops where the count no longer changes. */
static int step_value(struct euc_track *tr, int what, int k, int v, int steps, int lo, int hi)
{
    int dir = steps < 0 ? -1 : 1, lim = dir < 0 ? lo : hi, a;
    for (; steps; steps -= dir) {
        a = step_edge(tr, what, k, v, dir, lim);
        if (a == lim)
            break;                      /* no other count that way */
        a += dir;                       /* the first value of the next count */
        v = (a + step_edge(tr, what, k, a, dir, lim)) / 2;   /* the middle of its range: robust to rounding */
    }
    return v;
}

int euc_dens_step(int t, int k, int steps)
{
    struct euc_track *tr = &euc_tracks[t];
    if (k >= PARTS_N)
        return 0;
    if (k < 0)
        return euc_set(t, EP_DENS, step_value(tr, STEP_DENS, k, tr->cfg.density, steps, 0, GEN_ONE));
    return euc_set_part(t, k, EPP_DENS, step_value(tr, STEP_DENS, k, tr->cfg.p[k].density, steps, -GEN_ONE, GEN_ONE));
}

int euc_len_step(int t, int k, int steps)
{
    struct euc_track *tr = &euc_tracks[t];
    return euc_set_part(t, k, EPP_LEN, step_value(tr, STEP_LEN, k, tr->cfg.p[k].length, steps, -PARTS_WONE, PARTS_WONE));
}

int euc_part_pulse_diff(int t, int k)
{
    struct euc_track *tr = &euc_tracks[t];
    return step_count(tr, STEP_DENS, k, tr->cfg.p[k].density) - step_count(tr, STEP_DENS, k, 0);
}

int euc_now(int t)
{
    if ((unsigned)t >= EUC_TRACKS)
        return -1;
    catch_up(t, &euc_tracks[t]);
    return euc_tracks[t].on ? euc_tracks[t].now : -1;
}

int euc_gate(int t, int step, unsigned par)
{
    const struct euc_track *tr;
    if ((unsigned)t >= EUC_TRACKS || (unsigned)step >= GEN_MAX_STEPS)
        return -1;
    tr = &euc_tracks[t];
    if (!tr->on)
        return -1;
    return (int)(((par & 1 ? tr->mask[1] : tr->mask[0])[step >> 5] >> (step & 31)) & 1);
}
