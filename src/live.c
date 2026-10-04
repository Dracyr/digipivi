/* SPDX-License-Identifier: GPL-2.0-or-later */
/* live: see live.h. tools/test_live.py checks it against tools/live_ref.py. */
#include "live.h"

struct live_track live_tracks[LIVE_TRACKS];

/* Field by field: a struct assignment would compile to memcpy, and a mod has no C library. */
static void sr_copy(struct gen_sr *d, const struct gen_sr *s)
{
    d->bits = s->bits;
    d->seed = s->seed;
    d->length = s->length;
    d->prob = s->prob;
    d->tick_index = s->tick_index;
}

static int clampi(int v, int lo, int hi)
{
    return v < lo ? lo : v > hi ? hi : v;
}

void live_init(void)
{
    int t, i;
    for (t = 0; t < LIVE_TRACKS; t++) {
        struct live_track *tr = &live_tracks[t];
        struct parts_cfg *c = &tr->cfg;
        for (i = 0; i < LP_COUNT; i++)
            tr->p[i] = 0;
        tr->p[LP_MODE] = PARTS_BOOLEAN;
        tr->p[LP_DENS] = 64;                    /* 4 of 16 */
        tr->p[LP_CLU] = 128;                    /* Euclid */
        tr->p[LP_SR_LEN] = 16;
        tr->p[LP_SR_PROB] = GEN_ONE;            /* locked */
        tr->p[LP_SR_SEED] = 1 + t;
        for (i = 0; i < PARTS_N; i++) {
            struct parts_part *p = &c->p[i];
            p->enabled = 1;
            p->logic = GEN_NONE;
            p->invert = p->sr = 0;
            p->density = p->length = p->clustering = p->rotation = 0;
            p->force_on = p->force_off = 0;
        }
        c->mode = PARTS_BOOLEAN;
        c->listen = 0;
        c->density = 64;
        c->clustering = 128;
        c->rotation = 0;
        gen_sr_init(&tr->sr_cur, 16, 1 + t);
        sr_copy(&tr->sr_next, &tr->sr_cur);
        tr->len = 16;
        tr->mask[0][0] = tr->mask[0][1] = tr->mask[1][0] = tr->mask[1][1] = 0;
        tr->parity = tr->seen = 0;
        tr->last = 0;
        tr->dirty = 1;
    }
}

int live_get(int t, int param)
{
    return (unsigned)param < LP_COUNT ? live_tracks[t].p[param] : 0;
}

int live_set(int t, int param, int v)
{
    struct live_track *tr = &live_tracks[t];
    switch (param) {
    case LP_ON:      v = clampi(v, 0, 1); break;
    case LP_LEN:     v = clampi(v, 0, GEN_MAX_STEPS); break;
    case LP_MODE:    v = clampi(v, PARTS_LOCKED, PARTS_BOOLEAN); tr->cfg.mode = (signed char)v; break;
    case LP_LISTEN:  v = clampi(v, 0, PARTS_N - 1); tr->cfg.listen = (signed char)v; break;
    case LP_DENS:    v = clampi(v, 0, GEN_ONE); tr->cfg.density = (short)v; break;
    case LP_CLU:     v = clampi(v, 0, GEN_ONE); tr->cfg.clustering = (short)v; break;
    case LP_ROT:     v = clampi(v, -127, 127); tr->cfg.rotation = (short)v; break;
    case LP_SR_LEN:  v = clampi(v, 1, 32); break;
    case LP_SR_PROB: v = clampi(v, 0, GEN_ONE); break;
    case LP_SR_SEED: if (!v) v = 1; break;
    default:         return 0;
    }
    tr->p[param] = v;
    if (param == LP_SR_LEN || param == LP_SR_SEED) {
        gen_sr_init(&tr->sr_cur, tr->p[LP_SR_LEN], (unsigned)tr->p[LP_SR_SEED]);
        tr->sr_cur.prob = tr->p[LP_SR_PROB];
    }
    tr->dirty = 1;
    return v;
}

int live_get_part(int t, int part, int param)
{
    const struct parts_part *p;
    if ((unsigned)part >= PARTS_N)
        return 0;
    p = &live_tracks[t].cfg.p[part];
    switch (param) {
    case LPP_EN:    return p->enabled;
    case LPP_DENS:  return p->density;
    case LPP_LEN:   return p->length;
    case LPP_CLU:   return p->clustering;
    case LPP_ROT:   return p->rotation;
    case LPP_LOGIC: return p->logic;
    case LPP_INV:   return p->invert;
    case LPP_SRC:   return p->sr;
    default:        return 0;
    }
}

int live_set_part(int t, int part, int param, int v)
{
    struct parts_part *p;
    if ((unsigned)part >= PARTS_N)
        return 0;
    p = &live_tracks[t].cfg.p[part];
    switch (param) {
    case LPP_EN:    v = clampi(v, 0, 1); p->enabled = (signed char)v; break;
    case LPP_DENS:  v = clampi(v, -GEN_ONE, GEN_ONE); p->density = (short)v; break;
    case LPP_LEN:   v = clampi(v, -PARTS_WONE, PARTS_WONE); p->length = (short)v; break;
    case LPP_CLU:   v = clampi(v, -GEN_ONE, GEN_ONE); p->clustering = (short)v; break;
    case LPP_ROT:   v = clampi(v, -127, 127); p->rotation = (short)v; break;
    case LPP_LOGIC: v = clampi(v, GEN_NONE, GEN_MASK); p->logic = (signed char)v; break;
    case LPP_INV:   v = clampi(v, 0, 1); p->invert = (signed char)v; break;
    case LPP_SRC:   v = clampi(v, 0, 1); p->sr = (signed char)v; break;
    default:        return 0;
    }
    live_tracks[t].dirty = 1;
    return v;
}

void live_force(int t, int part, int step, int state)
{
    struct parts_part *p;
    gen_mask b;
    if ((unsigned)part >= PARTS_N || (unsigned)step >= GEN_MAX_STEPS)
        return;
    p = &live_tracks[t].cfg.p[part];
    b = (gen_mask)1 << step;
    p->force_on &= ~b;
    p->force_off &= ~b;
    if (state == 1)
        p->force_on |= b;
    else if (state == 0)
        p->force_off |= b;
    live_tracks[t].dirty = 1;
}

static int loop_n(const struct live_track *tr, int track_len)
{
    return tr->p[LP_LEN] && tr->p[LP_LEN] < track_len ? tr->p[LP_LEN] : track_len;
}

/* One loop's mask for a track of track_len steps: a pattern of LEN steps
 * (or the track's) repeated over the track. */
static gen_mask loop_mask(const struct live_track *tr, const struct gen_sr *sr, int track_len)
{
    int n = loop_n(tr, track_len), i;
    gen_mask m = parts_pattern(&tr->cfg, gen_sr_pattern(sr, n), n), r = 0;
    for (i = 0; i < track_len; i += n)
        r |= m << i;
    return track_len >= 64 ? r : r & (((gen_mask)1 << track_len) - 1);
}

/* The register as it will be one loop later: the pattern length's worth of ticks. */
static void advance(struct gen_sr *dst, const struct gen_sr *src, int n)
{
    int i;
    sr_copy(dst, src);
    for (i = 0; i < n; i++)
        gen_sr_tick(dst);
}

static void store(struct live_track *tr, int buf, gen_mask m)
{
    tr->mask[buf][0] = (unsigned)m;          /* each a single aligned 32-bit store */
    tr->mask[buf][1] = (unsigned)(m >> 32);
}

unsigned live_tick(const int *track_len)
{
    unsigned changed = 0;
    int t;
    for (t = 0; t < LIVE_TRACKS; t++) {
        struct live_track *tr = &live_tracks[t];
        int len = clampi(track_len[t], 1, GEN_MAX_STEPS);
        int n, par = (int)(tr->parity & 1);
        if (len != tr->len) {
            tr->len = len;
            tr->dirty = 1;
        }
        n = loop_n(tr, len);
        tr->sr_cur.prob = tr->p[LP_SR_PROB];
        if (tr->dirty) {
            /* both buffers: the change is heard from the next step on */
            store(tr, par, loop_mask(tr, &tr->sr_cur, len));
            advance(&tr->sr_next, &tr->sr_cur, n);
            store(tr, par ^ 1, loop_mask(tr, &tr->sr_next, len));
            tr->seen = (unsigned)par;
            tr->dirty = 0;
            changed |= 1u << t;
        } else if ((unsigned)par != tr->seen) {
            /* the gate wrapped: what was next is now playing; prepare the one after */
            gen_mask m, was;
            sr_copy(&tr->sr_cur, &tr->sr_next);
            advance(&tr->sr_next, &tr->sr_cur, n);
            m = loop_mask(tr, &tr->sr_next, len);
            was = ((gen_mask)tr->mask[par ^ 1][1] << 32) | tr->mask[par ^ 1][0];
            store(tr, par ^ 1, m);
            tr->seen = (unsigned)par;
            if (m != was)               /* only an evolving pattern needs a re-arm */
                changed |= 1u << t;
        }
    }
    return changed;
}

int live_gate(int t, int step, int first)
{
    struct live_track *tr;
    unsigned par;
    if ((unsigned)t >= LIVE_TRACKS || (unsigned)step >= GEN_MAX_STEPS)
        return -1;
    tr = &live_tracks[t];
    if (!tr->p[LP_ON])
        return -1;
    par = tr->parity;
    if (first) {
        if ((unsigned)step < tr->last)  /* a wrap: the next loop starts */
            tr->parity = par ^= 1;
        tr->last = (unsigned)step;
    }
    return (int)((tr->mask[par & 1][step >> 5] >> (step & 31)) & 1);
}
