/* SPDX-License-Identifier: GPL-2.0-or-later */
/* live: see live.h. tools/test_live.py checks it against tools/live_ref.py. */
#include "live.h"

struct live_track live_tracks[LIVE_TRACKS];

static const signed char ops[6] = { GEN_OR, GEN_XOR, GEN_AND, GEN_MASK, GEN_NAND, GEN_NOR };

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
    int t;
    for (t = 0; t < LIVE_TRACKS; t++) {
        struct live_track *tr = &live_tracks[t];
        int i;
        for (i = 0; i < LP_COUNT; i++)
            tr->p[i] = 0;
        tr->p[LP_K1] = 4;
        tr->p[LP_CLU1] = tr->p[LP_CLU2] = 128;  /* Euclid */
        tr->p[LP_SR_LEN] = 16;
        tr->p[LP_SR_PROB] = GEN_ONE;           /* locked */
        tr->p[LP_SR_SEED] = 1 + t;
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
    return live_tracks[t].p[param];
}

int live_set(int t, int param, int v)
{
    struct live_track *tr = &live_tracks[t];
    int n = tr->p[LP_LEN] ? tr->p[LP_LEN] : tr->len;
    switch (param) {
    case LP_ON:      v = clampi(v, 0, 1); break;
    case LP_K1:
    case LP_K2:      v = clampi(v, 0, n); break;
    case LP_R1:
    case LP_R2:
    case LP_TRO:     v = gen_clamp_rot(v, n); break;
    case LP_OP:      v = clampi(v, 0, 5); break;
    case LP_LEN:     v = clampi(v, 0, GEN_MAX_STEPS); break;
    case LP_CLU1:
    case LP_CLU2:    v = clampi(v, 0, GEN_ONE); break;
    case LP_SRC2:    v = clampi(v, 0, 1); break;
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

gen_mask live_pattern(const int *p, const struct gen_sr *sr, int n)
{
    gen_mask a, b;
    if (n <= 0 || n > GEN_MAX_STEPS)
        return 0;
    a = gen_rotate(gen_morph(clampi(p[LP_K1], 0, n), n, p[LP_CLU1]), n, gen_clamp_rot(p[LP_R1], n));
    if (p[LP_SRC2])
        b = gen_rotate(gen_sr_pattern(sr, n), n, gen_clamp_rot(p[LP_R2], n));
    else
        b = gen_rotate(gen_morph(clampi(p[LP_K2], 0, n), n, p[LP_CLU2]), n, gen_clamp_rot(p[LP_R2], n));
    return gen_rotate(gen_logic(a, b, n, ops[clampi(p[LP_OP], 0, 5)]), n, gen_clamp_rot(p[LP_TRO], n));
}

/* One loop's pattern for a track of track_len steps: a pattern of LEN steps
 * (or the track's) repeated over the track. */
static gen_mask loop_mask(const struct live_track *tr, const struct gen_sr *sr, int track_len)
{
    int n = tr->p[LP_LEN] && tr->p[LP_LEN] < track_len ? tr->p[LP_LEN] : track_len, i;
    gen_mask m = live_pattern(tr->p, sr, n), r = 0;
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
        n = tr->p[LP_LEN] && tr->p[LP_LEN] < len ? tr->p[LP_LEN] : len;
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
            sr_copy(&tr->sr_cur, &tr->sr_next);
            advance(&tr->sr_next, &tr->sr_cur, n);
            store(tr, par ^ 1, loop_mask(tr, &tr->sr_next, len));
            tr->seen = (unsigned)par;
            if (tr->p[LP_SRC2] && tr->p[LP_SR_PROB] < GEN_ONE)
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
