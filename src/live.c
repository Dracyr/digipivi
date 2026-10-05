/* SPDX-License-Identifier: GPL-2.0-or-later */
/* live: see live.h. tools/test_live.py checks it against tools/live_ref.py. */
#include "live.h"

struct live_track live_tracks[LIVE_TRACKS];
unsigned live_gen;

#define LIVE_NONE 0xffffffffu       /* gate: no step seen yet */

/* the field numbering (live.h) keeps 0.6's numbers: LP_TRIG sits where the parts begin */
typedef char live_field_check[LP_TRIG == LIVE_FIELD_PARTS ? 1 : -1];

/* Field by field: a struct assignment would compile to memcpy, and a mod has no C library. */
static void sr_copy(struct gen_sr *d, const struct gen_sr *s)
{
    d->bits = s->bits;
    d->seed = s->seed;
    d->length = s->length;
    d->prob = s->prob;
    d->tick_index = s->tick_index;
}

static void pc_copy(struct pitch_contour *d, const struct pitch_contour *s)
{
    d->pitch = s->pitch;
    d->cycle = s->cycle;
}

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

static void catch_up(struct live_track *tr);

/* root, base and the keyboard's mask from NOTE, SCAL and the keyboard setup */
static void apply_key(struct live_track *tr)
{
    int note = tr->note, root = note % 12;
    unsigned short m = 0;
    if (tr->p[LP_P_SCALE] == PITCH_MASK) {     /* KBD: the keyboard's ROOT, also when chromatic */
        root = tr->kroot % 12;
        if (tr->kscale >= 0 && tr->kscale < LIVE_KBD_SCALES)
            m = live_kbd_mask[(int)tr->kscale];
    }
    if (tr->p[LP_P_ROOT] == root && tr->p[LP_P_BASE] == note - note % 12 && tr->pq.kmask == m)
        return;
    catch_up(tr);                       /* the steps played keep the old key */
    tr->p[LP_P_ROOT] = root;
    tr->p[LP_P_BASE] = note - note % 12;
    tr->pq.root = (signed char)root;
    tr->pq.base = (signed char)(note - note % 12);
    tr->pq.kmask = m;
    tr->dirty = 1;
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
        tr->pq.scale = PITCH_MASK;
        tr->pq.kmask = 0;
        tr->pq.modal = tr->pq.fifths = 0;
        tr->pq.root = LIVE_DEFAULT_NOTE % 12;
        tr->pq.base = LIVE_DEFAULT_NOTE - LIVE_DEFAULT_NOTE % 12;
        tr->pq.range = 24;
        tr->pq.mode = PITCH_INTERVALS;
        tr->pq.ibits = 6;
        tr->pq.delta = tr->pq.rho = PITCH_CENTRE;
        tr->pq.window = PITCH_WRAP;
        tr->pq.anchor = tr->pq.invert = tr->pq.stretch = 0;
        pitch_contour_reset(&tr->pc_now);
        for (i = 0; i < 64; i++)
            tr->notes[0][i] = tr->notes[1][i] = 0;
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
        gen_sr_init(&tr->sr_now, 16, 1 + t);
        tr->now = -1;
        tr->write0 = 0;
        tr->len = 16;
        tr->mask[0][0] = tr->mask[0][1] = tr->mask[1][0] = tr->mask[1][1] = 0;
        tr->parity = tr->seen = 0;
        tr->last = LIVE_NONE;
        for (i = 0; i < LIVE_KN; i++) {
            int j;
            tr->koff[i] = 0;
            for (j = 0; j < 64; j++)
                tr->lock[i][j] = LIVE_NOLOCK;
        }
        tr->target[0] = LP_DENS;
        tr->target[1] = LP_CLU;
        tr->target[2] = LP_LISTEN;
        tr->nlocked = 0;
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
    catch_up(tr);                       /* the steps played keep the old values */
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
    case LP_SR_SEED: v = clampi(v, -32768, 32767); if (!v) v = 1; break;
    case LP_PITCH:    v = clampi(v, LIVE_PITCH_OFF, LIVE_PITCH_COUNT - 1); break;
    case LP_P_MODE:   v = clampi(v, PITCH_ABSOLUTE, PITCH_INTERVALS); tr->pq.mode = (signed char)v; break;
    case LP_P_SCALE:  v = clampi(v, 0, PITCH_MASK); tr->pq.scale = (signed char)v; break;
    case LP_P_ROOT:   v = clampi(v, 0, 11); tr->pq.root = (signed char)v; break;
    case LP_P_BASE:   v = clampi(v, 0, 120); tr->pq.base = (signed char)v; break;
    case LP_P_MODAL:  v = clampi(v, 0, 11); tr->pq.modal = (signed char)v; break;
    case LP_P_FIFTHS: v = clampi(v, -6, 6); tr->pq.fifths = (signed char)v; break;
    case LP_P_RANGE:  v = clampi(v, 1, PITCH_MAX_RANGE); tr->pq.range = (signed char)v; break;
    case LP_P_IBITS:  v = clampi(v, 1, PITCH_MAX_IBITS); tr->pq.ibits = (signed char)v; break;
    case LP_P_DELTA:  v = clampi(v, 0, PITCH_GRID - 1); tr->pq.delta = (signed char)v; break;
    case LP_P_RHO:    v = clampi(v, 0, PITCH_GRID - 1); tr->pq.rho = (signed char)v; break;
    case LP_P_WINDOW: v = clampi(v, PITCH_WRAP, PITCH_CLAMP); tr->pq.window = (signed char)v; break;
    case LP_P_ANCHOR: v = clampi(v, 0, 12); tr->pq.anchor = (signed char)v; break;
    case LP_TRIG:     v = clampi(v, LIVE_TRIG_REPL, LIVE_TRIG_COUNT - 1); break;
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
        gen_sr_init(&tr->sr_now, tr->p[LP_SR_LEN], sr_seed(t));    /* a new register, from now */
    if (param == LP_P_SCALE)
        apply_key(tr);                  /* KBD or not: the root's source changes */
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

/* ---- offsets and locks ------------------------------------------------ */

int live_target_unit(int field)
{
    if (field == LP_DENS || field == LP_CLU)
        return 2;                       /* 2/256 per step: -127..127 covers the range */
    if (field == LP_ROT || field == LP_LISTEN)
        return 1;
    if (field >= LIVE_FIELD_PARTS && field < LIVE_FIELD_PART(PARTS_N, 0)) {
        switch ((field - LIVE_FIELD_PARTS) % LPP_COUNT) {
        case LPP_DENS: case LPP_CLU: return 2;
        case LPP_LEN:  return 10;       /* 10/1280 per step */
        case LPP_ROT:  return 1;
        }
    }
    return 0;
}

int live_set_target(int t, int k, int field)
{
    struct live_track *tr = &live_tracks[t];
    if ((unsigned)k >= LIVE_KN || !live_target_unit(field))
        return 0;
    if (tr->target[k] != field) {
        tr->target[k] = (unsigned char)field;
        tr->dirty = 1;
    }
    return field;
}

int live_set_offset(int t, int k, int v)
{
    struct live_track *tr = &live_tracks[t];
    if ((unsigned)k >= LIVE_KN)
        return 0;
    v = clampi(v, -127, 127);
    if (tr->koff[k] != v) {
        tr->koff[k] = (short)v;
        tr->dirty = 1;
    }
    return v;
}

static int locked_at(const struct live_track *tr, int step)
{
    int k;
    for (k = 0; k < LIVE_KN; k++)
        if (tr->lock[k][step] != LIVE_NOLOCK)
            return 1;
    return 0;
}

int live_set_lock(int t, int k, int step, int v)
{
    struct live_track *tr = &live_tracks[t];
    int was;
    if ((unsigned)k >= LIVE_KN || (unsigned)step >= 64)
        return LIVE_NOLOCK;
    if (v != LIVE_NOLOCK)
        v = clampi(v, -127, 127);
    if (tr->lock[k][step] == v)
        return v;
    was = locked_at(tr, step);
    tr->lock[k][step] = (signed char)v;
    tr->nlocked = (unsigned char)(tr->nlocked - was + locked_at(tr, step));
    tr->dirty = 1;
    return v;
}

/* Field by field (no memcpy in a mod). */
static void cfg_copy(struct parts_cfg *d, const struct parts_cfg *s)
{
    int i;
    d->mode = s->mode;
    d->listen = s->listen;
    d->density = s->density;
    d->clustering = s->clustering;
    d->rotation = s->rotation;
    for (i = 0; i < PARTS_N; i++) {
        struct parts_part *a = &d->p[i];
        const struct parts_part *b = &s->p[i];
        a->enabled = b->enabled;
        a->logic = b->logic;
        a->invert = b->invert;
        a->sr = b->sr;
        a->density = b->density;
        a->length = b->length;
        a->clustering = b->clustering;
        a->rotation = b->rotation;
        a->force_on = b->force_on;
        a->force_off = b->force_off;
    }
}

/* Move one field by off steps of its unit, clamped as live_set* clamps. */
static void cfg_add(struct parts_cfg *c, int field, int off)
{
    struct parts_part *p;
    int d = off * live_target_unit(field);
    switch (field) {
    case LP_DENS: c->density = (short)clampi(c->density + d, 0, GEN_ONE); return;
    case LP_CLU:  c->clustering = (short)clampi(c->clustering + d, 0, GEN_ONE); return;
    case LP_ROT:  c->rotation = (short)clampi(c->rotation + d, -127, 127); return;
    case LP_LISTEN:                     /* not an offset: v > 0 = hear part v */
        if (off > 0)
            c->listen = (signed char)clampi(off - 1, 0, PARTS_N - 1);
        return;
    }
    if (field < LIVE_FIELD_PARTS || field >= LIVE_FIELD_PART(PARTS_N, 0))
        return;
    p = &c->p[(field - LIVE_FIELD_PARTS) / LPP_COUNT];
    switch ((field - LIVE_FIELD_PARTS) % LPP_COUNT) {
    case LPP_DENS: p->density = (short)clampi(p->density + d, -GEN_ONE, GEN_ONE); break;
    case LPP_LEN:  p->length = (short)clampi(p->length + d, -PARTS_WONE, PARTS_WONE); break;
    case LPP_CLU:  p->clustering = (short)clampi(p->clustering + d, -GEN_ONE, GEN_ONE); break;
    case LPP_ROT:  p->rotation = (short)clampi(p->rotation + d, -127, 127); break;
    }
}

/* One loop's mask for a track of track_len steps: a pattern of n steps
 * (LEN or the track's) repeated over the track; each repeat reads the
 * register and the stored trigs of its own steps (bits: 2 * 64 entries).
 * rows (or 0): each part's pattern over the loop, in the same pass. */
static gen_mask loop_mask(const struct parts_cfg *c, const unsigned *bits, int srlen, gen_mask trk,
                          int n, int track_len, gen_mask *rows)
{
    gen_mask r = 0, f = gen_low(track_len), q[PARTS_N], *o;
    const gen_mask *p;
    int i;
    for (o = rows; o && o < rows + PARTS_N; o++)
        *o = 0;
    for (i = 0; i < track_len; i += n) {
        r |= parts_rows(c, bits + i, srlen, trk >> i, n, rows ? q : 0) << i;
        for (o = rows, p = q; o && o < rows + PARTS_N; o++, p++)
            *o |= (*p << i) & f;
    }
    return r & f;
}

/* The page's BOOL rows (live_part_rows): per track and buffer, each part's
 * pattern as loop_mask builds it, with the kit's offsets (not the locks).
 * Built in boolean mode only. */
static gen_mask rows[LIVE_TRACKS][2][PARTS_N];
/* Buffer b of track t's rows. */
#define ROWS(t, b) ((b) ? rows[t][1] : rows[t][0])

/* The cfg moved by offsets off[] (UI task only: one static copy). */
static const struct parts_cfg *moved_cfg(const struct live_track *tr, const short *off)
{
    static struct parts_cfg c;
    int k;
    cfg_copy(&c, &tr->cfg);
    for (k = 0; k < LIVE_KN; k++)
        if (off[k])
            cfg_add(&c, tr->target[k], off[k]);
    return &c;
}

/* The mask with the cfg moved by offsets off[]. */
static gen_mask moved_mask(const struct live_track *tr, const short *off, const unsigned *bits, int n, int len,
                           gen_mask *rows)
{
    return loop_mask(moved_cfg(tr, off), bits, tr->p[LP_SR_LEN], tr->stored, n, len, rows);
}

/* One loop's effective mask: the pattern moved by the kit's offsets, and on
 * each step with a lock, that step's bit of the pattern moved by the step's
 * values (its locks, the kit's offsets for the slots it does not lock).
 * One pattern per distinct set of values (a step whose values equal the
 * kit's takes the base bit). rows (or 0): the base pattern's rows. */
#define LIVE_VARIANTS 16
static gen_mask effective_mask(const struct live_track *tr, const unsigned *bits, int len, gen_mask *rows)
{
    static short vv[LIVE_VARIANTS][LIVE_KN];
    static gen_mask vm[LIVE_VARIANTS];
    int n = loop_n(tr, len), nv = 0, s, k, i;
    gen_mask m, b;
    short off[LIVE_KN];
    m = moved_mask(tr, tr->koff, bits, n, len, rows);
    if (!tr->nlocked)
        return m;
    for (s = 0; s < len; s++) {
        int same = 1;
        for (k = 0; k < LIVE_KN; k++) {
            int l = tr->lock[k][s];
            off[k] = (short)(l == LIVE_NOLOCK ? tr->koff[k] : l);
            same &= off[k] == tr->koff[k];
        }
        if (same)
            continue;
        for (i = 0; i < nv; i++) {
            for (k = 0; k < LIVE_KN && vv[i][k] == off[k]; k++)
                ;
            if (k == LIVE_KN)
                break;
        }
        if (i == nv) {
            b = moved_mask(tr, off, bits, n, len, 0);
            if (nv < LIVE_VARIANTS) {   /* more distinct values than that: no cache */
                for (k = 0; k < LIVE_KN; k++)
                    vv[nv][k] = off[k];
                vm[nv++] = b;
            }
        } else {
            b = vm[i];
        }
        b = (gen_mask)1 << s & b;
        m = (m & ~((gen_mask)1 << s)) | b;
    }
    return m;
}


/* One step of the live register: the loop's anchor at step 0, a tick at the
 * track's probability, the contour (pitch on). -> the step's note, or -1. */
static int run_step(const struct live_track *tr, struct gen_sr *s, struct pitch_contour *c, int i)
{
    int x;
    s->prob = tr->p[LP_SR_PROB];
    if (tr->p[LP_PITCH] && i == 0)
        pitch_contour_cycle(&tr->pq, c);
    gen_sr_tick(s);                     /* as pitch_step, with the write switch between */
    if (tr->write0)
        s->bits &= ~1u;                 /* the new bit, at the head, written 0 */
    if (!tr->p[LP_PITCH])
        return -1;
    if (tr->pq.mode == PITCH_INTERVALS)
        pitch_contour_tick(&tr->pq, c, s->bits);
    x = pitch_note(&tr->pq, s->bits, s->length, c);
    return x < 0 ? 0 : x > 127 ? 127 : x;
}

/* UI task: bring sr_now/pc_now up to the step the gate saw last, with the
 * values in effect (so call it before changing one). A wrap the gate made
 * (parity) finishes our loop first and marks the track dirty (the next
 * loop's buffer is to build). The gate writes the parity before the step:
 * read in that order. */
static void catch_up(struct live_track *tr)
{
    unsigned par = tr->parity & 1, last = tr->last;
    int i;
    if (last == LIVE_NONE)
        return;
    if (par != tr->seen) {
        for (i = tr->now + 1; i < tr->len; i++)
            run_step(tr, &tr->sr_now, &tr->pc_now, i);
        tr->now = -1;
        tr->seen = par;
        tr->dirty = 1;                  /* the next loop's buffer is to build */
    }
    if (last >= (unsigned)tr->len)
        last = (unsigned)tr->len - 1;
    for (i = tr->now + 1; i <= (int)last; i++)
        run_step(tr, &tr->sr_now, &tr->pc_now, i);
    if ((int)last > tr->now)
        tr->now = (int)last;
}

static void put_mask(struct live_track *tr, int buf, gen_mask m)
{
    tr->mask[buf][0] = (unsigned)m;     /* each a single aligned 32-bit store */
    tr->mask[buf][1] = (unsigned)(m >> 32);
}

/* From the live register on: the rest of the gate's loop (buffer par; its
 * steps played keep their bits and notes) and the next loop (par ^ 1). */
static void rebuild(int t, struct live_track *tr, int par)
{
    static unsigned bits[2 * GEN_MAX_STEPS];    /* UI task only; past the loop: 0 */
    struct gen_sr s;
    struct pitch_contour c;
    int len = tr->len, from = tr->now + 1, i, x, boolean = tr->cfg.mode == PARTS_BOOLEAN;
    gen_mask keep, m;
    sr_copy(&s, &tr->sr_now);
    pc_copy(&c, &tr->pc_now);
    if (from > len)
        from = len;
    for (i = len; i < 2 * GEN_MAX_STEPS; i++)
        bits[i] = 0;                    /* a short last repeat of LEN reads past the loop */
    for (i = 0; i < len; i++) {
        bits[i] = 0;
        if (i < from)
            continue;
        x = run_step(tr, &s, &c, i);
        bits[i] = s.bits;
        if (x >= 0)
            tr->notes[par][i] = (unsigned char)x;
    }
    keep = gen_low(from);
    m = ((((gen_mask)tr->mask[par][1] << 32) | tr->mask[par][0]) & keep) | (effective_mask(tr, bits, len, boolean ? ROWS(t, par) : 0) & ~keep);
    put_mask(tr, par, m);
    for (i = 0; i < len; i++) {
        x = run_step(tr, &s, &c, i);
        bits[i] = s.bits;
        if (x >= 0)
            tr->notes[par ^ 1][i] = (unsigned char)x;
    }
    put_mask(tr, par ^ 1, effective_mask(tr, bits, len, boolean ? ROWS(t, !par) : 0));
}

unsigned live_tick(const int *track_len)
{
    unsigned changed = 0;
    int t;
    for (t = 0; t < LIVE_TRACKS; t++) {
        struct live_track *tr = &live_tracks[t];
        int len = clampi(track_len[t], 1, GEN_MAX_STEPS), par, dirty = tr->dirty;
        unsigned was0, was1;
        if (len != tr->len) {
            tr->len = len;
            dirty = tr->dirty = 1;
        }
        catch_up(tr);
        if (!tr->dirty)
            continue;
        par = (int)(tr->parity & 1);
        was0 = tr->mask[par ^ 1][0];
        was1 = tr->mask[par ^ 1][1];
        rebuild(t, tr, par);
        tr->dirty = 0;
        /* a change: re-arm; a wrap alone: only if the next loop differs (an evolving
         * register), so a steady pattern costs the stopped sequencer nothing */
        if (dirty || tr->mask[par ^ 1][0] != was0 || tr->mask[par ^ 1][1] != was1)
            changed |= 1u << t;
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
    return tr->notes[tr->parity & 1][step];
}

gen_mask live_current_mask(int t)
{
    const struct live_track *tr;
    unsigned par;
    if ((unsigned)t >= LIVE_TRACKS)
        return 0;
    tr = &live_tracks[t];
    par = tr->parity & 1;
    return ((gen_mask)tr->mask[par][1] << 32) | tr->mask[par][0];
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
    if (tr->write0 == on)
        return;
    catch_up(tr);                       /* the steps played keep their bits */
    tr->write0 = (unsigned char)on;
    tr->dirty = 1;
}

gen_mask live_display_mask(int t)
{
    struct live_track *tr;
    gen_mask cur, nxt, past;
    unsigned par;
    if ((unsigned)t >= LIVE_TRACKS)
        return 0;
    tr = &live_tracks[t];
    catch_up(tr);
    par = tr->parity & 1;
    cur = ((gen_mask)tr->mask[par][1] << 32) | tr->mask[par][0];
    if (tr->dirty || tr->now < 0)       /* a wrap or change not built yet: the gate's loop */
        return cur;
    nxt = ((gen_mask)tr->mask[par ^ 1][1] << 32) | tr->mask[par ^ 1][0];
    past = gen_low(tr->now + 1);
    return (nxt & past) | (cur & ~past);
}

int live_snapshot(int t, gen_mask *m, signed char *notes)
{
    struct live_track *tr;
    const unsigned char *cu, *nx;
    unsigned par;
    int s, past;
    if ((unsigned)t >= LIVE_TRACKS)
        return 0;
    tr = &live_tracks[t];
    *m = live_display_mask(t);          /* catches up */
    par = tr->parity & 1;
    cu = par ? tr->notes[1] : tr->notes[0];
    nx = par ? tr->notes[0] : tr->notes[1];
    past = tr->dirty || tr->now < 0 ? -1 : tr->now;     /* as live_display_mask */
    for (s = 0; s < GEN_MAX_STEPS; s++)
        notes[s] = (signed char)(!tr->p[LP_PITCH] ? -1 : s <= past ? nx[s] : cu[s]);
    return tr->len;
}

int live_part_rows(int t, gen_mask *out)
{
    struct live_track *tr;
    gen_mask past, *o;
    const gen_mask *nx, *cu;
    unsigned par;
    int n;
    if ((unsigned)t >= LIVE_TRACKS)
        return 0;
    tr = &live_tracks[t];
    if (tr->cfg.mode != PARTS_BOOLEAN)
        return 0;
    catch_up(tr);
    par = tr->parity & 1;
    n = clampi(moved_cfg(tr, tr->koff)->listen, 0, PARTS_N - 1) + 1;
    past = tr->dirty || tr->now < 0 ? 0                  /* as live_display_mask */
         : gen_low(tr->now + 1);
    nx = ROWS(t, !par);
    cu = ROWS(t, par);
    for (o = out; o < out + n; o++)
        *o = (*nx++ & past) | (*cu++ & ~past);
    return n;
}

int live_hits(int t)
{
    const struct live_track *tr = &live_tracks[t];
    unsigned nxt = (tr->parity & 1) ^ 1;    /* the next loop: all of it built with the values now */
    gen_mask m = ((gen_mask)tr->mask[nxt][1] << 32) | tr->mask[nxt][0];
    int h = 0;
    for (; m; m &= m - 1)
        h++;
    return h;
}

void live_part_counts(int t, int *lens, int *pulses)
{
    const struct live_track *tr = &live_tracks[t];
    parts_counts(moved_cfg(tr, tr->koff), loop_n(tr, tr->len), lens, pulses);
}

int live_view(int t, int playing, struct gen_sr *sr)
{
    struct live_track *tr;
    if ((unsigned)t >= LIVE_TRACKS)
        return -1;
    tr = &live_tracks[t];
    catch_up(tr);
    sr_copy(sr, &tr->sr_now);
    return playing && tr->p[LP_ON] ? tr->now : -1;
}

int live_combine(int t, int gen, int stored)
{
    switch (live_tracks[t].p[LP_TRIG]) {
    case LIVE_TRIG_OR:  return gen | stored;
    case LIVE_TRIG_AND: return gen & stored;
    case LIVE_TRIG_XOR: return gen ^ stored;
    default:            return gen;
    }
}

int live_gate(int t, int step, int first, unsigned stored)
{
    struct live_track *tr;
    unsigned par;
    int gen;
    if ((unsigned)t >= LIVE_TRACKS || (unsigned)step >= GEN_MAX_STEPS)
        return -1;
    tr = &live_tracks[t];
    if (!tr->p[LP_ON])
        return -1;
    par = tr->parity;
    if (first) {
        /* a wrap: the next loop starts. A smaller step marks it; a 1-step
         * track never has one, so there every step is a new loop (a re-arm
         * while stopped then moves it one loop on). */
        if (tr->last != LIVE_NONE && ((unsigned)step < tr->last || tr->len == 1))
            tr->parity = par ^= 1;
        tr->last = (unsigned)step;
    }
    gen = (int)((tr->mask[par & 1][step >> 5] >> (step & 31)) & 1);
    return live_combine(t, gen, (int)(stored & 1));
}
