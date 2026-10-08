/* SPDX-License-Identifier: GPL-2.0-or-later */
/* tur: see tur.h. Moved out of live.c (split step 4); tools/test_live.py
 * checks it, through live.c's facade, against tools/live_ref.py. */
#include "tur.h"
#include <stddef.h>

struct tur_track tur_tracks[TUR_TRACKS];
unsigned tur_gen;
static const struct live_clock *clk;    /* the caller's clocks */
static unsigned (*entropy)(void);
/* For the emulator tools (srcheck): struct tur_track as this compiler lays it out. */
const unsigned short tur_layout[6] = {
    sizeof(struct tur_track), offsetof(struct tur_track, reg.pq), offsetof(struct tur_track, seed),
    offsetof(struct tur_track, reg.sr_now.length), offsetof(struct tur_track, reg.prob),
    offsetof(struct tur_track, reg.pitch)
};

/* The firmware's keyboard scales (1.44: 35 rows of 8 s32 semitones, -1
 * padded, at 0x401d44b8; names at 0x40242160), as masks. Same order as
 * track_t + 0x3ce. */
const unsigned short tur_kbd_mask[TUR_KBD_SCALES] = {
    0xab5, 0x6ad, 0x5ab, 0xad5, 0x6b5, 0x5ad, 0x56b, 0x4a9, 0x295, 0xaad, 0x9ad, 0x555,
    0x4e9, 0xdad, 0x973, 0x463, 0x4a3, 0x18d, 0x18b, 0x5b3, 0xb6d, 0x6db, 0x57b, 0x575,
    0x55b, 0x6ab, 0xb55, 0x6d5, 0x9b3, 0xcd9, 0x39b, 0x9cd, 0x673, 0xb39, 0x367
};

static int clampi(int v, int lo, int hi)
{
    return v < lo ? lo : v > hi ? hi : v;
}

void tur_set_entropy(unsigned (*fn)(void))
{
    entropy = fn;
}

/* The register's seed: TP_SR_SEED, or 1 + t while none was taken (0.7's default). */
static unsigned sr_seed(int t)
{
    int s = tur_tracks[t].seed;
    return s ? (unsigned)s : (unsigned)(1 + t);
}

/* root, base and the keyboard's mask from NOTE, SCAL and the keyboard setup */
static void apply_key(int t)
{
    struct tur_track *tr = &tur_tracks[t];
    struct pitch_cfg *q = &tr->reg.pq;
    int note = tr->note, root = note % 12;
    unsigned short m = 0;
    if (q->scale == PITCH_MASK) {     /* KBD: the keyboard's ROOT, also when chromatic */
        root = tr->kroot % 12;
        m = tur_kbd_mask[tr->kscale >= 0 && tr->kscale < TUR_KBD_SCALES ? tr->kscale : TUR_KBD_FALLBACK];
    }
    if (q->root == root && q->base == note - note % 12 && q->kmask == m)
        return;
    sreg_touch(&tr->reg, &clk[t]);      /* the steps played keep the old key */
    q->root = (signed char)root;
    q->base = (signed char)(note - note % 12);
    q->kmask = m;
}

void tur_set_note(int t, int note)
{
    if ((unsigned)t >= TUR_TRACKS)
        return;
    tur_tracks[t].note = (unsigned char)clampi(note, 0, 127);
    apply_key(t);
}

void tur_set_kbd(int t, int scale, int root)
{
    if ((unsigned)t >= TUR_TRACKS)
        return;
    tur_tracks[t].kscale = (signed char)clampi(scale, -1, TUR_KBD_SCALES - 1);
    tur_tracks[t].kroot = (unsigned char)clampi(root, 0, 127);
    apply_key(t);
}

void tur_init(const struct live_clock *clocks)
{
    int t;
    clk = clocks;
    tur_gen++;
    for (t = 0; t < TUR_TRACKS; t++) {
        struct tur_track *tr = &tur_tracks[t];
        struct pitch_cfg *q = &tr->reg.pq;
        tr->seed = 0;                           /* none yet: the first use takes one */
        tr->note = TUR_DEFAULT_NOTE;
        tr->kscale = -1;                        /* chromatic until the glue says */
        tr->kroot = TUR_DEFAULT_NOTE;
        sreg_reset(&tr->reg, 16, 1 + t);        /* LEN 16, PROB 256 (locked), PTCH off */
        /* pv.wtf's defaults (range 24, intervals, 6 bits), the keyboard's scale
         * (KBD); root and base from the track's NOTE (tur_set_note), 60 until
         * the glue says */
        q->scale = PITCH_MASK;
        q->kmask = tur_kbd_mask[TUR_KBD_FALLBACK];     /* the keyboard chromatic until the glue says */
        q->modal = q->fifths = 0;
        q->root = TUR_DEFAULT_NOTE % 12;
        q->base = TUR_DEFAULT_NOTE - TUR_DEFAULT_NOTE % 12;
        q->range = 24;
        q->mode = PITCH_INTERVALS;
        q->delta = q->rho = PITCH_CENTRE;
        q->window = PITCH_WRAP;
        q->anchor = TUR_ANCHOR_DEFAULT;         /* WALK comes back every 64 steps */
        q->invert = q->stretch = 0;
    }
}

int tur_get(int t, int param)
{
    const struct tur_track *tr;
    const struct pitch_cfg *q;
    if ((unsigned)t >= TUR_TRACKS)
        return 0;
    tr = &tur_tracks[t];
    q = &tr->reg.pq;
    switch (param) {
    case TP_SR_LEN:   return tr->reg.sr_now.length;
    case TP_SR_PROB:  return tr->reg.prob;
    case TP_SR_SEED:  return tr->seed;
    case TP_PITCH:    return tr->reg.pitch;
    case TP_P_MODE:   return q->mode;
    case TP_P_SCALE:  return q->scale;
    case TP_P_ROOT:   return q->root;
    case TP_P_BASE:   return q->base;
    case TP_P_MODAL:  return q->modal;
    case TP_P_FIFTHS: return q->fifths;
    case TP_P_RANGE:  return q->range;
    case TP_P_IBITS:  return PITCH_IBITS;
    case TP_P_DELTA:  return q->delta;
    case TP_P_RHO:    return q->rho;
    case TP_P_WINDOW: return q->window;
    case TP_P_ANCHOR: return q->anchor;
    default:          return 0;
    }
}

void tur_catch_up(int t)
{
    if ((unsigned)t < TUR_TRACKS)
        sreg_catch_up(&tur_tracks[t].reg, &clk[t]);
}

int tur_set(int t, int param, int v)
{
    struct tur_track *tr;
    struct pitch_cfg *q;
    if ((unsigned)t >= TUR_TRACKS)
        return 0;
    tr = &tur_tracks[t];
    q = &tr->reg.pq;
    sreg_catch_up(&tr->reg, &clk[t]);   /* the steps played keep the old values */
    switch (param) {
    case TP_SR_LEN:   v = clampi(v, 1, 32); sreg_restart(&tr->reg, v, sr_seed(t)); break;  /* from now */
    case TP_SR_PROB:  v = clampi(v, 0, GEN_ONE); tr->reg.prob = v; break;
    case TP_SR_SEED:  v = clampi(v, -32768, 32767); if (!v) v = 1;
                      tr->seed = v; sreg_restart(&tr->reg, tr->reg.sr_now.length, sr_seed(t)); break;
    case TP_PITCH:    v = clampi(v, TUR_PITCH_OFF, TUR_PITCH_COUNT - 1); tr->reg.pitch = v; break;
    case TP_P_MODE:   v = clampi(v, PITCH_ABSOLUTE, PITCH_INTERVALS); q->mode = (signed char)v; break;
    case TP_P_SCALE:  v = clampi(v, 0, PITCH_MASK); q->scale = (signed char)v; break;
    case TP_P_ROOT:   v = clampi(v, 0, 11); q->root = (signed char)v; break;
    case TP_P_BASE:   v = clampi(v, 0, 120); q->base = (signed char)v; break;
    case TP_P_MODAL:  v = clampi(v, 0, 11); q->modal = (signed char)v; break;
    case TP_P_FIFTHS: v = clampi(v, -6, 6); q->fifths = (signed char)v; break;
    case TP_P_RANGE:  v = clampi(v, 1, PITCH_MAX_RANGE); q->range = (signed char)v; break;
    case TP_P_IBITS:  v = PITCH_IBITS; break;   /* fixed: kept for the saves' numbering */
    case TP_P_DELTA:  v = clampi(v, 0, PITCH_GRID - 1); q->delta = (signed char)v; break;
    case TP_P_RHO:    v = clampi(v, 0, PITCH_GRID - 1); q->rho = (signed char)v; break;
    case TP_P_WINDOW: v = clampi(v, PITCH_WRAP, PITCH_CLAMP); q->window = (signed char)v; break;
    case TP_P_ANCHOR: v = clampi(v, 0, TUR_ANCHOR_MAX); q->anchor = (signed char)v; break;
    default:          return 0;
    }
    tur_gen++;
    if (param == TP_P_SCALE)
        apply_key(t);                   /* KBD or not: the root's source changes */
    tr->reg.dirty = 1;
    return v;
}

void tur_use(int t)
{
    struct tur_track *tr;
    if ((unsigned)t >= TUR_TRACKS)
        return;
    tr = &tur_tracks[t];
    sreg_catch_up(&tr->reg, &clk[t]);
    if (!tr->seed && entropy) {
        /* the first use of a track with no seed: one from the free-running source */
        tr->seed = (int)(entropy() % 32767u) + 1;
        tur_gen++;
        sreg_restart(&tr->reg, tr->reg.sr_now.length, sr_seed(t));     /* re-seed, from now */
    }
    tr->reg.dirty = 1;                  /* as any setting (a seed may be new) */
}

void tur_set_write(int t, int on)
{
    struct tur_track *tr;
    if ((unsigned)t >= TUR_TRACKS)
        return;
    tr = &tur_tracks[t];
    on = on != 0;
    if (tr->reg.write0 == on)
        return;
    sreg_touch(&tr->reg, &clk[t]);      /* the steps played keep their bits */
    tr->reg.write0 = (unsigned char)on;
}

unsigned tur_tick(const int *track_len)
{
    unsigned changed = 0;
    int t;
    for (t = 0; t < TUR_TRACKS; t++) {
        struct tur_track *tr = &tur_tracks[t];
        int len = clampi(track_len[t], 1, GEN_MAX_STEPS);
        if (tr->reg.dirty)
            changed |= 1u << t;         /* a setting changed (a wrap alone is not one) */
        sreg_tick(&tr->reg, &clk[t], len);
    }
    return changed;
}

const unsigned *tur_buf(int t, unsigned b)
{
    return (unsigned)t < TUR_TRACKS ? tur_tracks[t].reg.bits[b & 1] : 0;
}

int tur_note(int t, unsigned b, int step)
{
    if ((unsigned)t >= TUR_TRACKS || (unsigned)step >= GEN_MAX_STEPS || !tur_tracks[t].reg.pitch)
        return -1;
    return sreg_note(&tur_tracks[t].reg, b, step);
}

int tur_len(int t)
{
    return (unsigned)t < TUR_TRACKS ? tur_tracks[t].reg.sr_now.length : 16;
}

unsigned tur_builds(int t)
{
    return (unsigned)t < TUR_TRACKS ? tur_tracks[t].reg.gen : 0;
}
