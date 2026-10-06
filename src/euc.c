/* SPDX-License-Identifier: GPL-2.0-or-later */
/* euc: see euc.h. Moved out of live.c (split step 4); tools/test_live.py
 * checks it, through live.c's facade, against tools/live_ref.py. */
#include "euc.h"
#include <stddef.h>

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
        for (i = 0; i < EP_COUNT; i++)
            tr->p[i] = 0;
        tr->p[EP_MODE] = PARTS_LOCKED;          /* 0.8 (PV): four parts one after another */
        tr->p[EP_DENS] = 64;                    /* 4 of 16 */
        tr->p[EP_CLU] = 128;                    /* Euclid */
        for (i = 0; i < PARTS_N; i++) {
            struct parts_part *p = &c->p[i];
            p->enabled = 1;
            p->logic = GEN_NONE;
            p->invert = p->sr = 0;
            p->density = p->length = p->clustering = p->rotation = 0;
            p->force_on = p->force_off = 0;
        }
        c->mode = PARTS_LOCKED;
        c->listen = 0;
        c->density = 64;
        c->clustering = 128;
        c->rotation = 0;
        tr->stored = 0;
        tr->len = 16;
        tr->now = -1;
        tr->seen = 0;
        tr->mask[0][0] = tr->mask[0][1] = tr->mask[1][0] = tr->mask[1][1] = 0;
        tr->chain.n = 0;
        tr->next_seen = 0;
        tr->reg_builds = 0;
        tr->dirty = 1;
    }
}

int euc_get(int t, int param)
{
    return (unsigned)t < EUC_TRACKS && (unsigned)param < EP_COUNT ? euc_tracks[t].p[param] : 0;
}

int euc_set(int t, int param, int v)
{
    struct euc_track *tr;
    if ((unsigned)t >= EUC_TRACKS)
        return 0;
    tr = &euc_tracks[t];
    catch_up(t, tr);                    /* the steps played keep the old values */
    switch (param) {
    case EP_ON:     v = clampi(v, 0, 1); break;
    case EP_LEN:    v = clampi(v, 0, GEN_MAX_STEPS); break;
    case EP_MODE:   v = clampi(v, PARTS_LOCKED, PARTS_BOOLEAN); tr->cfg.mode = (signed char)v; break;
    case EP_LISTEN: v = clampi(v, 0, PARTS_N - 1); tr->cfg.listen = (signed char)v; break;
    case EP_DENS:   v = clampi(v, 0, GEN_ONE); tr->cfg.density = (short)v; break;
    case EP_CLU:    v = clampi(v, 0, GEN_ONE); tr->cfg.clustering = (short)v; break;
    case EP_ROT:    v = clampi(v, -127, 127); tr->cfg.rotation = (short)v; break;
    default:        return 0;
    }
    tr->p[param] = v;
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
    return tr->p[EP_LEN] && tr->p[EP_LEN] < track_len ? tr->p[EP_LEN] : track_len;
}

/* ---- the rhythm --------------------------------------------------------- */

/* The register as a mask sees it: none (a track whose heard chain reads the
 * register is live instead, see euc_chain). */
static const unsigned no_bits[2 * GEN_MAX_STEPS];

/* One loop's mask for a track of track_len steps: a pattern of n steps
 * (LEN or the track's) repeated over the track; each repeat reads the
 * stored trigs of its own steps. rows (or 0): each part's pattern over the
 * loop, in the same pass. */
static gen_mask loop_mask(const struct parts_cfg *c, int srlen, gen_mask trk, int n, int track_len,
                          gen_mask *rows)
{
    gen_mask r = 0, f = gen_low(track_len), q[PARTS_N], *o;
    const gen_mask *p;
    int i;
    for (o = rows; o && o < rows + PARTS_N; o++)
        *o = 0;
    for (i = 0; i < track_len; i += n) {
        r |= parts_rows(c, no_bits, srlen, trk >> i, n, rows ? q : 0) << i;
        for (o = rows, p = q; o && o < rows + PARTS_N; o++, p++)
            *o |= (*p << i) & f;
    }
    return r & f;
}

/* The page's BOOL rows (euc_part_rows) of a track that is not live: per
 * track and buffer, each part's pattern as loop_mask builds it. */
static gen_mask rows[EUC_TRACKS][2][PARTS_N];
/* Buffer b of track t's rows. */
#define ROWS(t, b) ((b) ? rows[t][1] : rows[t][0])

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
    const unsigned (*row)[2] = b & 1 ? ch->row[1] : ch->row[0];
    const unsigned (*fon)[2] = b & 1 ? ch->fon[1] : ch->fon[0];
    const unsigned (*foff)[2] = b & 1 ? ch->foff[1] : ch->foff[0];
    const struct euc_reg *r = reg;
    int k, prev = 0, w = s >> 5, sh = s & 31, n = ch->n;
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
 * so set up its chain: the parts' settings, and in both buffers the parts'
 * own rows and forced steps over the loop (the same in both: they do not
 * depend on the register). */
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
        for (i = 0; i < len; i += ln) {
            row |= parts_source(c, k, tr->stored >> i, ln) << i;
            on |= pon << i;
            off |= poff << i;
        }
        ch->src[k] = p->sr;
        ch->logic[k] = p->logic;
        ch->invert[k] = p->invert;
        ch->rot[k] = (short)(c->rotation + p->rotation);
        put_words(ch->row[0][k], row & f);
        put_words(ch->row[1][k], row & f);
        put_words(ch->fon[0][k], on & f);
        put_words(ch->fon[1][k], on & f);
        put_words(ch->foff[0][k], off & f);
        put_words(ch->foff[1][k], off & f);
    }
    ch->n = (unsigned char)n;
    return 1;
}

/* The loop in buffer b as the gate plays it (a live track: composed from
 * its chain and the register's bits in b). */
static gen_mask mask_of(int t, const struct euc_track *tr, unsigned b)
{
    gen_mask m = 0;
    int s;
    if (!tr->chain.n)
        return get_words(b & 1 ? tr->mask[1] : tr->mask[0]);
    for (s = 0; s < tr->len; s++)
        if (chain_bit(t, tr, b, s, 0))
            m |= (gen_mask)1 << s;
    return m;
}

/* The rest of the gate's loop (buffer par; its steps played keep their
 * bits) and the next loop (par ^ 1). A live track: its chain only. */
static void rebuild(int t, struct euc_track *tr, unsigned par)
{
    int len = tr->len, from = tr->now + 1, boolean = tr->cfg.mode == PARTS_BOOLEAN;
    unsigned *cur = par ? tr->mask[1] : tr->mask[0], *nxt = par ? tr->mask[0] : tr->mask[1];
    gen_mask keep, m;
    euc_builds++;
    if (chain_setup(tr))
        return;
    if (from > len)
        from = len;
    keep = gen_low(from);
    m = loop_mask(&tr->cfg, reg_len(t), tr->stored, loop_n(tr, len), len, boolean ? ROWS(t, par) : 0);
    if (boolean) {                      /* the same rows in both buffers: no register in them */
        gen_mask *a = ROWS(t, par), *b = ROWS(t, !par), *e = a + PARTS_N;
        for (; a < e; a++, b++)
            *b = *a;
    }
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
            /* a change: re-arm; a wrap alone: only if the next loop differs (an evolving
             * register), so a steady pattern costs the stopped sequencer nothing */
            gen_mask nx = mask_of(t, tr, tr->seen ^ 1);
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

static int uses_trk(const struct euc_track *tr)
{
    int i;
    if (tr->cfg.mode != PARTS_BOOLEAN)
        return 0;
    for (i = 0; i < PARTS_N; i++)
        if (tr->cfg.p[i].sr == PARTS_SRC_TRK)
            return 1;
    return 0;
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
    if (uses_trk(tr))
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
    gen_mask past, *o;
    unsigned par;
    int n, p;
    if ((unsigned)t >= EUC_TRACKS)
        return 0;
    tr = &euc_tracks[t];
    if (tr->cfg.mode != PARTS_BOOLEAN)
        return 0;
    catch_up(t, tr);
    par = clk[t].parity & 1;
    n = clampi(tr->cfg.listen, 0, PARTS_N - 1) + 1;
    p = shown_past(t, tr);
    if (tr->chain.n) {                  /* live: each part's bit, step by step */
        int s, k, outs[PARTS_N];
        for (o = out; o < out + n; o++)
            *o = 0;
        for (s = 0; s < tr->len; s++) {
            chain_bit(t, tr, s <= p ? par ^ 1 : par, s, outs);
            for (k = 0; k < n; k++)
                if (outs[k])
                    out[k] |= (gen_mask)1 << s;
        }
        return n;
    }
    past = p < 0 ? 0 : gen_low(p + 1);
    {
        const gen_mask *nx = ROWS(t, !par), *cu = ROWS(t, par);
        for (o = out; o < out + n; o++)
            *o = (*nx++ & past) | (*cu++ & ~past);
    }
    return n;
}

int euc_hits(int t)
{
    const struct euc_track *tr = &euc_tracks[t];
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

/* The Euclid pulses a density gives: part k's (k >= 0, d its offset), or
 * (k < 0, d the main density) the sum over the Euclid parts in play. */
static int dens_pulses(struct euc_track *tr, int k, int d)
{
    struct parts_cfg *c = &tr->cfg;
    short *at = k >= 0 ? &c->p[k].density : &c->density, was = *at;
    int lens[PARTS_N], pulses[PARTS_N], i, n = 0;
    *at = (short)d;                     /* tried, then put back */
    parts_counts(c, loop_n(tr, tr->len), lens, pulses);
    *at = was;
    if (k >= 0)
        return pulses[k];
    for (i = 0; i < PARTS_N; i++)
        if (c->mode != PARTS_BOOLEAN || (i <= c->listen && c->p[i].sr == PARTS_SRC_EUC))
            n += pulses[i];
    return n;
}

int euc_dens_step(int t, int k, int steps)
{
    struct euc_track *tr = &euc_tracks[t];
    int lo = k < 0 ? 0 : -GEN_ONE, v = k < 0 ? tr->cfg.density : tr->cfg.p[k].density;
    int dir = steps < 0 ? -1 : 1, a, b, c;
    if (k >= PARTS_N)
        return 0;
    for (; steps; steps -= dir) {
        c = dens_pulses(tr, k, v);
        for (a = v; a + dir >= lo && a + dir <= GEN_ONE && dens_pulses(tr, k, a) == c; a += dir)
            ;
        c = dens_pulses(tr, k, a);
        if (c == dens_pulses(tr, k, v))
            break;                      /* no other count that way */
        for (b = a; b + dir >= lo && b + dir <= GEN_ONE && dens_pulses(tr, k, b + dir) == c; b += dir)
            ;
        v = (a + b) / 2;                /* the middle of its range: robust to rounding */
    }
    return k < 0 ? euc_set(t, EP_DENS, v) : euc_set_part(t, k, EPP_DENS, v);
}

/* Part k's length with its LEN weight offset w (tried, then put back). */
static int len_steps(struct euc_track *tr, int k, int w)
{
    struct parts_cfg *c = &tr->cfg;
    short was = c->p[k].length;
    int lens[PARTS_N], pulses[PARTS_N];
    c->p[k].length = (short)w;
    parts_counts(c, loop_n(tr, tr->len), lens, pulses);
    c->p[k].length = was;
    return lens[k];
}

/* The last weight from w towards dir (to the end lim) whose length is still len_steps(w):
 * the length grows with the weight, so a binary search. */
static int len_edge(struct euc_track *tr, int k, int w, int dir, int lim)
{
    int c = len_steps(tr, k, w), lo = w, hi = lim;  /* lo: same length; hi: maybe not */
    if (len_steps(tr, k, hi) == c)
        return hi;
    while ((hi - lo) * dir > 1) {
        int mid = lo + (hi - lo) / 2;
        if (len_steps(tr, k, mid) == c)
            lo = mid;
        else
            hi = mid;
    }
    return lo;
}

int euc_len_step(int t, int k, int steps)
{
    struct euc_track *tr = &euc_tracks[t];
    int v = tr->cfg.p[k].length, dir = steps < 0 ? -1 : 1, lim = dir * PARTS_WONE, a;
    for (; steps; steps -= dir) {
        a = len_edge(tr, k, v, dir, lim);
        if (a == lim)
            break;                      /* no other length that way */
        a += dir;                       /* the first weight of the next length */
        v = (a + len_edge(tr, k, a, dir, lim)) / 2;   /* the middle of its range */
    }
    return euc_set_part(t, k, EPP_LEN, v);
}

int euc_part_pulse_diff(int t, int k)
{
    struct euc_track *tr = &euc_tracks[t];
    return dens_pulses(tr, k, tr->cfg.p[k].density) - dens_pulses(tr, k, 0);
}

int euc_now(int t)
{
    if ((unsigned)t >= EUC_TRACKS)
        return -1;
    catch_up(t, &euc_tracks[t]);
    return euc_tracks[t].p[EP_ON] ? euc_tracks[t].now : -1;
}

int euc_gate(int t, int step, unsigned par)
{
    const struct euc_track *tr;
    if ((unsigned)t >= EUC_TRACKS || (unsigned)step >= GEN_MAX_STEPS)
        return -1;
    tr = &euc_tracks[t];
    if (!tr->p[EP_ON])
        return -1;
    if (tr->chain.n)                    /* live: the chain with the register's bit now */
        return chain_bit(t, tr, par, step, 0);
    return (int)(((par & 1 ? tr->mask[1] : tr->mask[0])[step >> 5] >> (step & 31)) & 1);
}
