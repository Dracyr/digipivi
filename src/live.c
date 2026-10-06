/* SPDX-License-Identifier: GPL-2.0-or-later */
/* live: see live.h. The rhythm and the facade over clock.c and sreg.c.
 * tools/test_live.py checks it against tools/live_ref.py. */
#include "live.h"

struct live_track live_tracks[LIVE_TRACKS];
unsigned live_gen;
unsigned live_rhythm_builds;            /* rhythm rebuilds (tests: a register change makes none) */

static int clampi(int v, int lo, int hi)
{
    return v < lo ? lo : v > hi ? hi : v;
}

static unsigned (*live_entropy)(void);

void live_set_entropy(unsigned (*fn)(void))
{
    live_entropy = fn;
}

/* The register's seed: LP_SR_SEED, or 1 + t while none was taken (0.7's default). */
static unsigned sr_seed(int t)
{
    int s = live_tracks[t].p[LP_SR_SEED];
    return s ? (unsigned)s : (unsigned)(1 + t);
}

/* The firmware's keyboard scales (1.44: 35 rows of 8 s32 semitones, -1
 * padded, at 0x401d44b8; names at 0x40242160), as masks. Same order as
 * track_t + 0x3ce. */
const unsigned short live_kbd_mask[LIVE_KBD_SCALES] = {
    0xab5, 0x6ad, 0x5ab, 0xad5, 0x6b5, 0x5ad, 0x56b, 0x4a9, 0x295, 0xaad, 0x9ad, 0x555,
    0x4e9, 0xdad, 0x973, 0x463, 0x4a3, 0x18d, 0x18b, 0x5b3, 0xb6d, 0x6db, 0x57b, 0x575,
    0x55b, 0x6ab, 0xb55, 0x6d5, 0x9b3, 0xcd9, 0x39b, 0x9cd, 0x673, 0xb39, 0x367
};

/* ---- the rhythm's clock ------------------------------------------------ */

/* UI task: the step the clock saw last; a wrap marks a rebuild (the next
 * loop's buffer is to build). */
static void rhythm_catch_up(struct live_track *tr)
{
    unsigned par = tr->ck.parity & 1, last = tr->ck.last;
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

static void catch_up(struct live_track *tr)
{
    sreg_catch_up(&tr->reg, &tr->ck);
    rhythm_catch_up(tr);
}

/* root, base and the keyboard's mask from NOTE, SCAL and the keyboard setup */
static void apply_key(struct live_track *tr)
{
    struct pitch_cfg *q = &tr->reg.pq;
    int note = tr->note, root = note % 12;
    unsigned short m = 0;
    if (tr->p[LP_P_SCALE] == PITCH_MASK) {     /* KBD: the keyboard's ROOT, also when chromatic */
        root = tr->kroot % 12;
        if (tr->kscale >= 0 && tr->kscale < LIVE_KBD_SCALES)
            m = live_kbd_mask[(int)tr->kscale];
    }
    if (tr->p[LP_P_ROOT] == root && tr->p[LP_P_BASE] == note - note % 12 && q->kmask == m)
        return;
    sreg_touch(&tr->reg, &tr->ck);      /* the steps played keep the old key */
    tr->p[LP_P_ROOT] = root;
    tr->p[LP_P_BASE] = note - note % 12;
    q->root = (signed char)root;
    q->base = (signed char)(note - note % 12);
    q->kmask = m;
}

void live_set_note(int t, int note)
{
    if ((unsigned)t >= LIVE_TRACKS)
        return;
    live_tracks[t].note = (unsigned char)clampi(note, 0, 127);
    apply_key(&live_tracks[t]);
}

void live_set_kbd(int t, int scale, int root)
{
    if ((unsigned)t >= LIVE_TRACKS)
        return;
    live_tracks[t].kscale = (signed char)clampi(scale, -1, LIVE_KBD_SCALES - 1);
    live_tracks[t].kroot = (unsigned char)clampi(root, 0, 127);
    apply_key(&live_tracks[t]);
}

void live_init(void)
{
    int t, i;
    live_gen++;
    for (t = 0; t < LIVE_TRACKS; t++) {
        struct live_track *tr = &live_tracks[t];
        struct parts_cfg *c = &tr->cfg;
        struct pitch_cfg *q = &tr->reg.pq;
        for (i = 0; i < LP_COUNT; i++)
            tr->p[i] = 0;
        tr->p[LP_MODE] = PARTS_LOCKED;          /* 0.8 (PV): four parts one after another */
        tr->p[LP_DENS] = 64;                    /* 4 of 16 */
        tr->p[LP_CLU] = 128;                    /* Euclid */
        tr->p[LP_SR_LEN] = 16;
        tr->p[LP_SR_PROB] = GEN_ONE;            /* locked */
        tr->p[LP_SR_SEED] = 0;                  /* none yet: the first ON takes one */
        /* pv.wtf's defaults (pentatonic, range 24, intervals, 6 bits); root and
         * base from the track's NOTE (live_set_note), 60 until the glue says */
        tr->p[LP_P_MODE] = PITCH_INTERVALS;
        tr->p[LP_P_SCALE] = PITCH_MASK;         /* KBD: the keyboard's scale */
        tr->note = LIVE_DEFAULT_NOTE;
        tr->kscale = -1;                        /* chromatic until the glue says */
        tr->kroot = LIVE_DEFAULT_NOTE;
        tr->p[LP_P_BASE] = LIVE_DEFAULT_NOTE - LIVE_DEFAULT_NOTE % 12;
        tr->p[LP_P_ROOT] = LIVE_DEFAULT_NOTE % 12;
        tr->p[LP_P_RANGE] = 24;
        tr->p[LP_P_IBITS] = 6;
        tr->p[LP_P_DELTA] = tr->p[LP_P_RHO] = PITCH_CENTRE;
        clock_reset(&tr->ck);
        sreg_reset(&tr->reg, 16, 1 + t);
        q->scale = PITCH_MASK;
        q->kmask = 0;
        q->modal = q->fifths = 0;
        q->root = LIVE_DEFAULT_NOTE % 12;
        q->base = LIVE_DEFAULT_NOTE - LIVE_DEFAULT_NOTE % 12;
        q->range = 24;
        q->mode = PITCH_INTERVALS;
        q->ibits = 6;
        q->delta = q->rho = PITCH_CENTRE;
        q->window = PITCH_WRAP;
        q->anchor = q->invert = q->stretch = 0;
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
    struct pitch_cfg *q = &tr->reg.pq;
    int rhythm = 0;
    catch_up(tr);                       /* the steps played keep the old values */
    switch (param) {
    case LP_ON:      v = clampi(v, 0, 1); rhythm = 1; break;
    case LP_LEN:     v = clampi(v, 0, GEN_MAX_STEPS); rhythm = 1; break;
    case LP_MODE:    v = clampi(v, PARTS_LOCKED, PARTS_BOOLEAN); tr->cfg.mode = (signed char)v; rhythm = 1; break;
    case LP_LISTEN:  v = clampi(v, 0, PARTS_N - 1); tr->cfg.listen = (signed char)v; rhythm = 1; break;
    case LP_DENS:    v = clampi(v, 0, GEN_ONE); tr->cfg.density = (short)v; rhythm = 1; break;
    case LP_CLU:     v = clampi(v, 0, GEN_ONE); tr->cfg.clustering = (short)v; rhythm = 1; break;
    case LP_ROT:     v = clampi(v, -127, 127); tr->cfg.rotation = (short)v; rhythm = 1; break;
    case LP_SR_LEN:  v = clampi(v, 1, 32); break;
    case LP_SR_PROB: v = clampi(v, 0, GEN_ONE); tr->reg.prob = v; break;
    case LP_SR_SEED: v = clampi(v, -32768, 32767); if (!v) v = 1; break;
    case LP_PITCH:    v = clampi(v, LIVE_PITCH_OFF, LIVE_PITCH_COUNT - 1); tr->reg.pitch = v != LIVE_PITCH_OFF; break;
    case LP_P_MODE:   v = clampi(v, PITCH_ABSOLUTE, PITCH_INTERVALS); q->mode = (signed char)v; break;
    case LP_P_SCALE:  v = clampi(v, 0, PITCH_MASK); q->scale = (signed char)v; break;
    case LP_P_ROOT:   v = clampi(v, 0, 11); q->root = (signed char)v; break;
    case LP_P_BASE:   v = clampi(v, 0, 120); q->base = (signed char)v; break;
    case LP_P_MODAL:  v = clampi(v, 0, 11); q->modal = (signed char)v; break;
    case LP_P_FIFTHS: v = clampi(v, -6, 6); q->fifths = (signed char)v; break;
    case LP_P_RANGE:  v = clampi(v, 1, PITCH_MAX_RANGE); q->range = (signed char)v; break;
    case LP_P_IBITS:  v = clampi(v, 1, PITCH_MAX_IBITS); q->ibits = (signed char)v; break;
    case LP_P_DELTA:  v = clampi(v, 0, PITCH_GRID - 1); q->delta = (signed char)v; break;
    case LP_P_RHO:    v = clampi(v, 0, PITCH_GRID - 1); q->rho = (signed char)v; break;
    case LP_P_WINDOW: v = clampi(v, PITCH_WRAP, PITCH_CLAMP); q->window = (signed char)v; break;
    case LP_P_ANCHOR: v = clampi(v, 0, 12); q->anchor = (signed char)v; break;
    default:         return 0;
    }
    tr->p[param] = v;
    live_gen++;
    if (param == LP_ON && v && !tr->p[LP_SR_SEED] && live_entropy) {
        /* the first ON of a track with no seed: one from the free-running source */
        tr->p[LP_SR_SEED] = (int)(live_entropy() % 32767u) + 1;
        param = LP_SR_SEED;             /* re-seed the register below */
    }
    if (param == LP_SR_LEN || param == LP_SR_SEED)
        sreg_restart(&tr->reg, tr->p[LP_SR_LEN], sr_seed(t));     /* a new register, from now */
    if (param == LP_P_SCALE)
        apply_key(tr);                  /* KBD or not: the root's source changes */
    if (rhythm)
        tr->dirty = 1;
    if (!rhythm || param == LP_ON || param == LP_SR_SEED)
        tr->reg.dirty = 1;              /* the register's settings (ON: a seed may be new) */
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
    case LPP_SRC:   v = clampi(v, PARTS_SRC_EUC, PARTS_SRC_COUNT - 1); p->sr = (signed char)v; break;
    default:        return 0;
    }
    live_tracks[t].dirty = 1;
    live_gen++;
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
    live_gen++;
}

static int loop_n(const struct live_track *tr, int track_len)
{
    return tr->p[LP_LEN] && tr->p[LP_LEN] < track_len ? tr->p[LP_LEN] : track_len;
}

/* ---- the rhythm --------------------------------------------------------- */

/* The register as a mask sees it: none (a track whose heard chain reads the
 * register is live instead, see live_chain). */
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

/* The page's BOOL rows (live_part_rows) of a track that is not live: per
 * track and buffer, each part's pattern as loop_mask builds it. */
static gen_mask rows[LIVE_TRACKS][2][PARTS_N];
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
 * outs, each chain part's. Either thread: reads words written whole. */
static int chain_bit(const struct live_track *tr, unsigned b, int s, int *outs)
{
    const struct live_chain *ch = &tr->chain;
    const unsigned (*row)[2] = b & 1 ? ch->row[1] : ch->row[0];
    const unsigned (*fon)[2] = b & 1 ? ch->fon[1] : ch->fon[0];
    const unsigned (*foff)[2] = b & 1 ? ch->foff[1] : ch->foff[0];
    int k, prev = 0, w = s >> 5, sh = s & 31, n = ch->n;
    for (k = 0; k < n; k++) {
        int o;
        if (ch->src[k] == PARTS_SRC_SR) {
            int len = tr->p[LP_SR_LEN], tap = ch->rot[k] % len;
            if (tap < 0)
                tap += len;
            o = (int)(sreg_bits(&tr->reg, b, s) >> tap) & 1;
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
static int chain_setup(struct live_track *tr)
{
    const struct parts_cfg *c = &tr->cfg;
    struct live_chain *ch = &tr->chain;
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
static gen_mask mask_of(const struct live_track *tr, unsigned b)
{
    gen_mask m = 0;
    int s;
    if (!tr->chain.n)
        return get_words(b & 1 ? tr->mask[1] : tr->mask[0]);
    for (s = 0; s < tr->len; s++)
        if (chain_bit(tr, b, s, 0))
            m |= (gen_mask)1 << s;
    return m;
}

/* The rest of the gate's loop (buffer par; its steps played keep their
 * bits) and the next loop (par ^ 1). A live track: its chain only. */
static void rhythm_rebuild(int t, struct live_track *tr, unsigned par)
{
    int len = tr->len, from = tr->now + 1, boolean = tr->cfg.mode == PARTS_BOOLEAN;
    unsigned *cur = par ? tr->mask[1] : tr->mask[0], *nxt = par ? tr->mask[0] : tr->mask[1];
    gen_mask keep, m;
    live_rhythm_builds++;
    if (chain_setup(tr))
        return;
    if (from > len)
        from = len;
    keep = gen_low(from);
    m = loop_mask(&tr->cfg, tr->p[LP_SR_LEN], tr->stored, loop_n(tr, len), len, boolean ? ROWS(t, par) : 0);
    if (boolean) {                      /* the same rows in both buffers: no register in them */
        gen_mask *a = ROWS(t, par), *b = ROWS(t, !par), *e = a + PARTS_N;
        for (; a < e; a++, b++)
            *b = *a;
    }
    put_words(cur, (get_words(cur) & keep) | (m & ~keep));
    put_words(nxt, m);
}

unsigned live_tick(const int *track_len)
{
    unsigned changed = 0;
    int t;
    for (t = 0; t < LIVE_TRACKS; t++) {
        struct live_track *tr = &live_tracks[t];
        int len = clampi(track_len[t], 1, GEN_MAX_STEPS), set, rset, reg, built = 0;
        if (len != tr->len) {
            tr->len = len;
            tr->dirty = 1;
        }
        tr->ck.len = len;
        set = tr->dirty;                /* a change (not a wrap: catch_up marks those) */
        rset = tr->reg.dirty;
        reg = sreg_tick(&tr->reg, &tr->ck, len);
        rhythm_catch_up(tr);
        if (tr->dirty) {
            rhythm_rebuild(t, tr, tr->seen);
            tr->dirty = 0;
            built = 1;
        }
        if (built || (reg && tr->chain.n)) {
            /* a change: re-arm; a wrap alone: only if the next loop differs (an evolving
             * register), so a steady pattern costs the stopped sequencer nothing */
            gen_mask nx = mask_of(tr, tr->seen ^ 1);
            if (set || rset || nx != tr->next_seen)
                changed |= 1u << t;
            tr->next_seen = nx;
        } else if (rset) {
            changed |= 1u << t;
        }
    }
    return changed;
}

int live_note(int t, int step)
{
    const struct live_track *tr;
    if ((unsigned)t >= LIVE_TRACKS || (unsigned)step >= GEN_MAX_STEPS)
        return -1;
    tr = &live_tracks[t];
    if (!tr->p[LP_ON] || !tr->p[LP_PITCH])
        return -1;
    return sreg_note(&tr->reg, tr->ck.parity, step);
}

gen_mask live_current_mask(int t)
{
    if ((unsigned)t >= LIVE_TRACKS)
        return 0;
    return mask_of(&live_tracks[t], live_tracks[t].ck.parity);
}

static int uses_trk(const struct live_track *tr)
{
    int i;
    if (tr->cfg.mode != PARTS_BOOLEAN)
        return 0;
    for (i = 0; i < PARTS_N; i++)
        if (tr->cfg.p[i].sr == PARTS_SRC_TRK)
            return 1;
    return 0;
}

void live_set_stored(int t, gen_mask m)
{
    struct live_track *tr;
    if ((unsigned)t >= LIVE_TRACKS)
        return;
    tr = &live_tracks[t];
    if (tr->stored == m)
        return;
    tr->stored = m;
    if (uses_trk(tr))
        tr->dirty = 1;
}

void live_set_write(int t, int on)
{
    struct live_track *tr;
    if ((unsigned)t >= LIVE_TRACKS)
        return;
    tr = &live_tracks[t];
    on = on != 0;
    if (tr->reg.write0 == on)
        return;
    sreg_touch(&tr->reg, &tr->ck);      /* the steps played keep their bits */
    tr->reg.write0 = (unsigned char)on;
}

/* The steps played (0..past) show as the next loop, the rest as the loop
 * playing; past = -1 while a wrap or change is not built yet. */
static int shown_past(const struct live_track *tr)
{
    return tr->dirty || tr->reg.dirty || tr->now < 0 ? -1 : tr->now;
}

gen_mask live_display_mask(int t)
{
    struct live_track *tr;
    gen_mask cur, past;
    unsigned par;
    int p;
    if ((unsigned)t >= LIVE_TRACKS)
        return 0;
    tr = &live_tracks[t];
    catch_up(tr);
    par = tr->ck.parity & 1;
    cur = mask_of(tr, par);
    p = shown_past(tr);
    if (p < 0)                          /* a wrap or change not built yet: the gate's loop */
        return cur;
    past = gen_low(p + 1);
    return (mask_of(tr, par ^ 1) & past) | (cur & ~past);
}

int live_snapshot(int t, gen_mask *m, signed char *notes)
{
    struct live_track *tr;
    unsigned par;
    int s, past;
    if ((unsigned)t >= LIVE_TRACKS)
        return 0;
    tr = &live_tracks[t];
    *m = live_display_mask(t);          /* catches up */
    par = tr->ck.parity & 1;
    past = shown_past(tr);
    for (s = 0; s < GEN_MAX_STEPS; s++)
        notes[s] = (signed char)(!tr->p[LP_PITCH] ? -1 : sreg_note(&tr->reg, s <= past ? par ^ 1 : par, s));
    return tr->len;
}

int live_part_rows(int t, gen_mask *out)
{
    struct live_track *tr;
    gen_mask past, *o;
    unsigned par;
    int n, p;
    if ((unsigned)t >= LIVE_TRACKS)
        return 0;
    tr = &live_tracks[t];
    if (tr->cfg.mode != PARTS_BOOLEAN)
        return 0;
    catch_up(tr);
    par = tr->ck.parity & 1;
    n = clampi(tr->cfg.listen, 0, PARTS_N - 1) + 1;
    p = shown_past(tr);
    if (tr->chain.n) {                  /* live: each part's bit, step by step */
        int s, k, outs[PARTS_N];
        for (o = out; o < out + n; o++)
            *o = 0;
        for (s = 0; s < tr->len; s++) {
            chain_bit(tr, s <= p ? par ^ 1 : par, s, outs);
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

int live_hits(int t)
{
    const struct live_track *tr = &live_tracks[t];
    gen_mask m = mask_of(tr, (tr->ck.parity & 1) ^ 1);  /* the next loop: all of it built with the values now */
    int h = 0;
    for (; m; m &= m - 1)
        h++;
    return h;
}

void live_part_counts(int t, int *lens, int *pulses)
{
    const struct live_track *tr = &live_tracks[t];
    parts_counts(&tr->cfg, loop_n(tr, tr->len), lens, pulses);
}

/* The Euclid pulses a density gives: part k's (k >= 0, d its offset), or
 * (k < 0, d the main density) the sum over the Euclid parts in play. */
static int dens_pulses(struct live_track *tr, int k, int d)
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

int live_dens_step(int t, int k, int steps)
{
    struct live_track *tr = &live_tracks[t];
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
    return k < 0 ? live_set(t, LP_DENS, v) : live_set_part(t, k, LPP_DENS, v);
}

int live_view(int t, int playing, struct gen_sr *sr)
{
    struct live_track *tr;
    if ((unsigned)t >= LIVE_TRACKS)
        return -1;
    tr = &live_tracks[t];
    catch_up(tr);
    sr->bits = tr->reg.sr_now.bits;
    sr->seed = tr->reg.sr_now.seed;
    sr->length = tr->reg.sr_now.length;
    sr->prob = tr->reg.sr_now.prob;
    sr->tick_index = tr->reg.sr_now.tick_index;
    return playing && tr->p[LP_ON] ? tr->now : -1;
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
    par = first ? clock_step(&tr->ck, step) : tr->ck.parity;
    if (tr->chain.n)                    /* live: the chain with the register's bit now */
        return chain_bit(tr, par, step, 0);
    return (int)(((par & 1 ? tr->mask[1] : tr->mask[0])[step >> 5] >> (step & 31)) & 1);
}
