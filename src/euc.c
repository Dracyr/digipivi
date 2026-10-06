/* SPDX-License-Identifier: GPL-2.0-or-later */
/* euc: see euc.h. Moved out of live.c (split step 4); tools/test_live.py
 * checks it, through live.c's facade, against tools/live_ref.py. */
#include "euc.h"
#include <stddef.h>
#include "pvassert.h"

struct euc_track euc_tracks[EUC_TRACKS];
unsigned euc_gen;
unsigned euc_builds;                    /* rhythm rebuilds (tests: a register change makes none) */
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

static int reg_len(int t)
{
    return reg ? reg->len(t) : 16;
}

/* ---- the clock ---------------------------------------------------------- */

/* UI task: the step the clock saw last; a wrap marks a rebuild (the next
 * loop's buffer is to build). */
static void catch_up(int t, struct euc_track *tr)
{
    unsigned par = clk[t].parity & 1, last = clk[t].last;
    if (last == CLOCK_NONE)
        return;
    if (par != tr->seen) {
        tr->now = -1;
        tr->seen = par;
        tr->dirty = 1;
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
        tr->loop = 0;
        for (i = 0; i < PARTS_N; i++) {
            struct parts_part *p = &c->p[i];
            p->enabled = 1;
            p->logic = GEN_NONE;
            p->invert = p->sr = 0;
            p->density = p->length = p->clustering = p->rotation = 0;
            p->force_on = p->force_off = 0;
        }
        c->mode = PARTS_LOCKED;                 /* 0.8 (PV): four parts one after another */
        c->listen = 0;
        c->density = 64;                        /* 4 of 16 */
        c->clustering = 128;                    /* Euclid */
        c->rotation = 0;
        tr->stored = 0;
        tr->len = 16;
        tr->now = -1;
        tr->seen = 0;
        tr->mask[0][0] = tr->mask[0][1] = tr->mask[1][0] = tr->mask[1][1] = 0;
        tr->chain.n = 0;
        tr->next_seen = 0;
        tr->reg_builds = 0;
        tr->stale = 0;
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
    case EP_LEN:    return tr->loop;
    case EP_MODE:   return tr->cfg.mode;
    case EP_LISTEN: return tr->cfg.listen;
    case EP_DENS:   return tr->cfg.density;
    case EP_CLU:    return tr->cfg.clustering;
    case EP_ROT:    return tr->cfg.rotation;
    default:        return 0;
    }
}

int euc_set(int t, int param, int v)
{
    struct euc_track *tr;
    if ((unsigned)t >= EUC_TRACKS)
        return 0;
    tr = &euc_tracks[t];
    catch_up(t, tr);                    /* the steps played keep the old values */
    switch (param) {
    case EP_ON:     v = clampi(v, 0, 1); tr->on = v; break;
    case EP_LEN:    v = clampi(v, 0, GEN_MAX_STEPS); tr->loop = v; break;
    case EP_MODE:   v = clampi(v, PARTS_LOCKED, PARTS_BOOLEAN); tr->cfg.mode = (signed char)v; break;
    case EP_LISTEN: v = clampi(v, 0, PARTS_N - 1); tr->cfg.listen = (signed char)v; break;
    case EP_DENS:   v = clampi(v, 0, GEN_ONE); tr->cfg.density = (short)v; break;
    case EP_CLU:    v = clampi(v, 0, GEN_ONE); tr->cfg.clustering = (short)v; break;
    case EP_ROT:    v = clampi(v, -127, 127); tr->cfg.rotation = (short)v; break;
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

static int loop_n(const struct euc_track *tr, int track_len)
{
    return tr->loop && tr->loop < track_len ? tr->loop : track_len;
}

/* ---- the rhythm --------------------------------------------------------- */

/* The register as a mask sees it: none (a track whose heard chain reads the
 * register is live instead, see euc_chain). */
static const unsigned no_bits[2 * GEN_MAX_STEPS];

/* Does a part read the track's stored trigs (source TRK, boolean mode)? */
static int uses_trk(const struct parts_cfg *c)
{
    int i;
    if (c->mode != PARTS_BOOLEAN)
        return 0;
    for (i = 0; i < PARTS_N; i++)
        if (c->p[i].sr == PARTS_SRC_TRK)
            return 1;
    return 0;
}

/* One loop's mask for a track of track_len steps: a pattern of n steps
 * (LEN or the track's) repeated over the track; each repeat reads the
 * stored trigs of its own steps. rows (or 0): each part's pattern over the
 * loop, in the same pass. Only the stored trigs differ between repeats, so
 * without a TRK part the pattern is built once. */
static gen_mask loop_mask(const struct parts_cfg *c, int srlen, gen_mask trk, int n, int track_len,
                          gen_mask *rows)
{
    gen_mask r = 0, f = gen_low(track_len), q[PARTS_N], one = 0, *o;
    const gen_mask *p;
    int i, per_repeat = uses_trk(c);
    PV_ASSERT(n >= 1 && n <= track_len);
    PV_ASSERT(track_len <= GEN_MAX_STEPS);
    for (o = rows; o && o < rows + PARTS_N; o++)
        *o = 0;
    for (i = 0; i < track_len; i += n) {
        if (i == 0 || per_repeat)
            one = parts_rows(c, no_bits, srlen, trk >> i, n, rows ? q : 0);
        r |= one << i;
        for (o = rows, p = q; o && o < rows + PARTS_N; o++, p++)
            *o |= (*p << i) & f;
    }
    return r & f;
}

/* The page's BOOL rows (euc_part_rows) of a track that is not live: each
 * part's pattern as loop_mask builds it. One copy serves both buffers: no
 * register is in them. */
static gen_mask rows[EUC_TRACKS][PARTS_N];

static void put_words(unsigned *w, gen_mask m)
{
    w[0] = (unsigned)m;                 /* each a single aligned 32-bit store */
    w[1] = (unsigned)(m >> 32);
}

static gen_mask get_words(const unsigned *w)
{
    return ((gen_mask)w[1] << 32) | w[0];
}

/* one step of a part's logic with the part before (gen_logic for a bit) */
static int logic1(int p, int c, int op)
{
    switch (op) {
    case GEN_AND:  return p & c;
    case GEN_OR:   return p | c;
    case GEN_XOR:  return p ^ c;
    case GEN_NAND: return !(p & c);
    case GEN_NOR:  return !(p | c);
    case GEN_MASK: return p & !c;
    default:       return c;
    }
}

/* A live track's step s in buffer b (its parts' rows and the register's
 * bits of that buffer): the heard part's bit (as parts_pattern), and with
 * outs, each chain part's. Either thread: reads words written whole. With
 * no register an SR part reads 0. */
static int chain_bit(int t, const struct euc_track *tr, unsigned b, int s, int *outs)
{
    const struct euc_chain *ch = &tr->chain;
    const unsigned (*row)[2] = ch->row, (*fon)[2] = ch->fon, (*foff)[2] = ch->foff;
    const struct euc_reg *r = reg;
    int k, prev = 0, w = s >> 5, sh = s & 31, n = ch->n;
    PV_ASSERT((unsigned)s < GEN_MAX_STEPS);
    for (k = 0; k < n; k++) {
        int o;
        if (ch->src[k] == PARTS_SRC_SR) {
            int len = r ? r->len(t) : 1, tap = ch->rot[k] % len;
            if (tap < 0)
                tap += len;
            o = r ? (int)(r->bits(t, b, s) >> tap) & 1 : 0;
        } else {
            o = (int)(row[k][w] >> sh) & 1;
        }
        if (k > 0 && ch->logic[k])
            o = logic1(prev, o, ch->logic[k]);
        if (ch->invert[k])
            o ^= 1;
        if ((fon[k][w] >> sh) & 1)
            o = 1;
        else if ((foff[k][w] >> sh) & 1)
            o = 0;
        if (outs)
            outs[k] = o;
        prev = o;
    }
    return prev;
}

/* Is the track live (boolean, a part with source SR in the heard chain)? If
 * so set up its chain: the parts' settings, and the parts' own rows and
 * forced steps over the loop (one copy for both buffers: they do not depend
 * on the register). */
static int chain_setup(struct euc_track *tr)
{
    const struct parts_cfg *c = &tr->cfg;
    struct euc_chain *ch = &tr->chain;
    int n = clampi(c->listen, 0, PARTS_N - 1) + 1, live = 0, k, i, len = tr->len, ln = loop_n(tr, len);
    gen_mask f = gen_low(len);
    if (c->mode == PARTS_BOOLEAN)
        for (k = 0; k < n; k++)
            live |= c->p[k].sr == PARTS_SRC_SR;
    if (!live) {
        ch->n = 0;
        return 0;
    }
    ch->n = 0;                          /* the gate reads masks while the chain is built */
    for (k = 0; k < n; k++) {
        const struct parts_part *p = &c->p[k];
        gen_mask row = 0, on = 0, off = 0, pon = p->force_on & gen_low(ln),
                 poff = p->force_off & ~p->force_on & gen_low(ln);
        gen_mask one = 0;
        for (i = 0; i < len; i += ln) {
            if (i == 0 || p->sr == PARTS_SRC_TRK)   /* only the stored trigs differ per repeat */
                one = parts_source(c, k, tr->stored >> i, ln);
            row |= one << i;
            on |= pon << i;
            off |= poff << i;
        }
        ch->src[k] = p->sr;
        ch->logic[k] = p->logic;
        ch->invert[k] = p->invert;
        ch->rot[k] = (short)(c->rotation + p->rotation);
        put_words(ch->row[k], row & f);
        put_words(ch->fon[k], on & f);
        put_words(ch->foff[k], off & f);
    }
    ch->n = (unsigned char)n;
    return 1;
}

/* A live track's loop in buffer b: its chain over the register's bits in b. */
static gen_mask chain_mask(int t, const struct euc_track *tr, unsigned b)
{
    gen_mask m = 0;
    int s;
    PV_ASSERT(tr->chain.n);
    for (s = 0; s < tr->len; s++)
        if (chain_bit(t, tr, b, s, 0))
            m |= (gen_mask)1 << s;
    return m;
}

/* UI task: the loop in buffer b as the gate plays it. A live track's is
 * chain_mask, kept in mask[]: its chain and the register's buffers change
 * only in the ticks, so it is evaluated once per change (euc_tick: the next
 * loop's; here: a buffer it marked stale), not per call (the trig LEDs ask
 * once per key, every frame). */
static gen_mask mask_of(int t, struct euc_track *tr, unsigned b)
{
    unsigned *w = b & 1 ? tr->mask[1] : tr->mask[0];
    if (tr->chain.n && (tr->stale >> (b & 1) & 1)) {
        put_words(w, chain_mask(t, tr, b));
        tr->stale &= ~(1u << (b & 1));
    }
    return get_words(w);
}

/* The rest of the gate's loop (buffer par; its steps played keep their
 * bits) and the next loop (par ^ 1). A live track: its chain only. */
static void rebuild(int t, struct euc_track *tr, unsigned par)
{
    int len = tr->len, from = tr->now + 1, boolean = tr->cfg.mode == PARTS_BOOLEAN;
    unsigned *cur = par ? tr->mask[1] : tr->mask[0], *nxt = par ? tr->mask[0] : tr->mask[1];
    gen_mask keep, m;
    PV_ASSERT(len >= 1 && len <= GEN_MAX_STEPS);
    euc_builds++;
    if (chain_setup(tr))
        return;
    if (from > len)
        from = len;
    keep = gen_low(from);
    m = loop_mask(&tr->cfg, reg_len(t), tr->stored, loop_n(tr, len), len, boolean ? rows[t] : 0);
    put_words(cur, (get_words(cur) & keep) | (m & ~keep));
    put_words(nxt, m);
}

unsigned euc_tick(const int *track_len)
{
    unsigned changed = 0;
    int t;
    for (t = 0; t < EUC_TRACKS; t++) {
        struct euc_track *tr = &euc_tracks[t];
        int len = clampi(track_len[t], 1, GEN_MAX_STEPS), set, built = 0;
        unsigned rb = reg ? reg->builds(t) : 0, regbuilt = rb != tr->reg_builds;
        tr->reg_builds = rb;
        if (len != tr->len) {
            tr->len = len;
            tr->dirty = 1;
        }
        set = tr->dirty;                /* a change (not a wrap: catch_up marks those) */
        catch_up(t, tr);
        if (tr->dirty) {
            rebuild(t, tr, tr->seen);
            tr->dirty = 0;
            built = 1;
        }
        if (built || (regbuilt && tr->chain.n)) {
            gen_mask nx;
            tr->stale = 3;              /* live: both buffers' masks (the gate reads the chain) */
            /* a change: re-arm; a wrap alone: only if the next loop differs (an evolving
             * register), so a steady pattern costs the stopped sequencer nothing */
            nx = mask_of(t, tr, tr->seen ^ 1);
            if (set || nx != tr->next_seen)
                changed |= 1u << t;
            tr->next_seen = nx;
        }
    }
    return changed;
}

gen_mask euc_current_mask(int t)
{
    if ((unsigned)t >= EUC_TRACKS)
        return 0;
    return mask_of(t, &euc_tracks[t], clk[t].parity);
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
    if (uses_trk(&tr->cfg))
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
    cur = mask_of(t, tr, par);
    p = shown_past(t, tr);
    if (p < 0) {                        /* a wrap or change not built yet: the gate's loop */
        *m = cur;
        return tr->len;
    }
    past = gen_low(p + 1);
    *next = past;
    *m = (mask_of(t, tr, par ^ 1) & past) | (cur & ~past);
    return tr->len;
}

int euc_part_rows(int t, gen_mask *out)
{
    struct euc_track *tr;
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
    if (tr->chain.n) {                  /* live: each part's bit, step by step */
        int s, outs[PARTS_N];
        p = shown_past(t, tr);
        for (k = 0; k < n; k++)
            out[k] = 0;
        for (s = 0; s < tr->len; s++) {
            chain_bit(t, tr, s <= p ? par ^ 1 : par, s, outs);
            for (k = 0; k < n; k++)
                if (outs[k])
                    out[k] |= (gen_mask)1 << s;
        }
        return n;
    }
    for (k = 0; k < n; k++)
        out[k] = rows[t][k];
    return n;
}

int euc_hits(int t)
{
    struct euc_track *tr = &euc_tracks[t];
    gen_mask m = mask_of(t, tr, (clk[t].parity & 1) ^ 1);  /* the next loop: all of it built with the values now */
    int h = 0;
    for (; m; m &= m - 1)
        h++;
    return h;
}

void euc_part_counts(int t, int *lens, int *pulses)
{
    const struct euc_track *tr = &euc_tracks[t];
    parts_counts(&tr->cfg, loop_n(tr, tr->len), lens, pulses);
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
    parts_counts(c, loop_n(tr, tr->len), lens, pulses);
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
    if (tr->chain.n)                    /* live: the chain with the register's bit now */
        return chain_bit(t, tr, par, step, 0);
    return (int)(((par & 1 ? tr->mask[1] : tr->mask[0])[step >> 5] >> (step & 31)) & 1);
}
