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

/* root, base and the keyboard's mask from NOTE, SCAL and the keyboard setup */
static void apply_key(struct live_track *tr)
{
    int note = tr->note, root = note % 12;
    unsigned short m = 0;
    int kbd = tr->p[LP_P_SCALE] == PITCH_MASK;
    if (kbd && tr->kscale >= 0 && tr->kscale < LIVE_KBD_SCALES) {
        m = live_kbd_mask[(int)tr->kscale];
        root = tr->kroot % 12;
    }
    if (tr->p[LP_P_ROOT] == root && tr->p[LP_P_BASE] == note - note % 12 && tr->pq.kmask == m)
        return;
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
        pitch_contour_reset(&tr->pc_cur);
        pitch_contour_reset(&tr->pc_next);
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
        gen_sr_init(&tr->sr_cur, 16, 1 + t);
        sr_copy(&tr->sr_next, &tr->sr_cur);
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
    case LP_PITCH:    v = clampi(v, 0, 1); break;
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
    if (param == LP_SR_LEN || param == LP_SR_SEED) {
        gen_sr_init(&tr->sr_cur, tr->p[LP_SR_LEN], sr_seed(t));
        tr->sr_cur.prob = tr->p[LP_SR_PROB];
    }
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
    case LPP_SRC:   v = clampi(v, 0, 1); p->sr = (signed char)v; break;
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
 * (LEN or the track's) repeated over the track. */
static gen_mask loop_mask(const struct parts_cfg *c, gen_mask srp, int n, int track_len)
{
    gen_mask m = parts_pattern(c, srp, n), r = 0;
    int i;
    for (i = 0; i < track_len; i += n)
        r |= m << i;
    return track_len >= 64 ? r : r & (((gen_mask)1 << track_len) - 1);
}

/* The mask with the cfg moved by offsets off[]. */
static gen_mask moved_mask(const struct live_track *tr, const short *off, gen_mask srp, int n, int len)
{
    static struct parts_cfg c;          /* UI task only */
    int k;
    cfg_copy(&c, &tr->cfg);
    for (k = 0; k < LIVE_KN; k++)
        if (off[k])
            cfg_add(&c, tr->target[k], off[k]);
    return loop_mask(&c, srp, n, len);
}

/* One loop's effective mask: the pattern moved by the kit's offsets, and on
 * each step with a lock, that step's bit of the pattern moved by the step's
 * values (its locks, the kit's offsets for the slots it does not lock).
 * One pattern per distinct set of values (a step whose values equal the
 * kit's takes the base bit). */
#define LIVE_VARIANTS 16
static gen_mask effective_mask(const struct live_track *tr, const struct gen_sr *sr, int len)
{
    static short vv[LIVE_VARIANTS][LIVE_KN];
    static gen_mask vm[LIVE_VARIANTS];
    int n = loop_n(tr, len), nv = 0, s, k, i;
    gen_mask srp = gen_sr_pattern(sr, n), m, b;
    short off[LIVE_KN];
    m = moved_mask(tr, tr->koff, srp, n, len);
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
            b = moved_mask(tr, off, srp, n, len);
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

/* One loop from the given register and contour: its mask in buffer buf, its
 * notes (pitch on), and the register/contour at the next loop's start in
 * sr_out/pc_out. The register ticks once per track step. */
static void build(struct live_track *tr, int buf, const struct gen_sr *sr, const struct pitch_contour *pc,
                  int len, struct gen_sr *sr_out, struct pitch_contour *pc_out)
{
    struct gen_sr s;
    struct pitch_contour c;
    gen_mask m = effective_mask(tr, sr, len);
    int i;
    sr_copy(&s, sr);
    pc_copy(&c, pc);
    if (tr->p[LP_PITCH])
        pitch_loop(&tr->pq, &s, &c, len, tr->notes[buf]);
    else
        for (i = 0; i < len; i++)
            gen_sr_tick(&s);
    tr->mask[buf][0] = (unsigned)m;          /* each a single aligned 32-bit store */
    tr->mask[buf][1] = (unsigned)(m >> 32);
    if (sr_out)
        sr_copy(sr_out, &s);
    if (pc_out)
        pc_copy(pc_out, &c);
}

unsigned live_tick(const int *track_len)
{
    unsigned changed = 0;
    int t;
    for (t = 0; t < LIVE_TRACKS; t++) {
        struct live_track *tr = &live_tracks[t];
        int len = clampi(track_len[t], 1, GEN_MAX_STEPS);
        int par = (int)(tr->parity & 1);
        if (len != tr->len) {
            tr->len = len;
            tr->dirty = 1;
        }
        tr->sr_cur.prob = tr->p[LP_SR_PROB];
        if (tr->dirty) {
            /* both buffers: the change is heard from the next step on */
            build(tr, par, &tr->sr_cur, &tr->pc_cur, len, &tr->sr_next, &tr->pc_next);
            build(tr, par ^ 1, &tr->sr_next, &tr->pc_next, len, 0, 0);
            tr->seen = (unsigned)par;
            tr->dirty = 0;
            changed |= 1u << t;
        } else if ((unsigned)par != tr->seen) {
            /* the gate wrapped: what was next is now playing; prepare the one after */
            unsigned was0 = tr->mask[par ^ 1][0], was1 = tr->mask[par ^ 1][1];
            sr_copy(&tr->sr_cur, &tr->sr_next);
            pc_copy(&tr->pc_cur, &tr->pc_next);
            build(tr, par, &tr->sr_cur, &tr->pc_cur, len, &tr->sr_next, &tr->pc_next);
            build(tr, par ^ 1, &tr->sr_next, &tr->pc_next, len, 0, 0);
            tr->seen = (unsigned)par;
            if (tr->mask[par ^ 1][0] != was0 || tr->mask[par ^ 1][1] != was1)
                changed |= 1u << t;     /* only an evolving pattern needs a re-arm */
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
