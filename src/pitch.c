/* SPDX-License-Identifier: GPL-2.0-or-later */
/* pitch: see pitch.h. Mirrors tools/pitch_ref.py; tools/test_pitch.py checks the two
 * against each other and against PV's own code (tests/pvwtf_pitch_vectors.json). */
#include "pitch.h"
#include "pitch_table.h"

static const unsigned char scale_notes[PITCH_NSCALES][12] = {
    { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11 },  /* chromatic */
    { 0, 2, 4, 5, 7, 9, 11 },                  /* major */
    { 0, 2, 3, 5, 7, 8, 11 },                  /* harmonic-min */
    { 0, 2, 3, 5, 7, 9, 11 },                  /* melodic-min */
    { 0, 2, 4, 7, 9 },                         /* pentatonic */
    { 0, 3, 5, 6, 7, 10 },                     /* blues */
    { 0, 2, 4, 6, 8, 10 },                     /* whole-tone */
    { 0, 2, 3, 5, 6, 8, 9, 11 },               /* diminished */
};
static const unsigned char scale_len[PITCH_NSCALES] = { 12, 7, 7, 7, 5, 6, 6, 8 };

#define ANCHOR_WRAP 27720   /* lcm(1..12): the loop counter wraps without moving the anchor */

static int scale_of(const struct pitch_cfg *q)
{
    return q->scale < 0 || q->scale >= PITCH_NSCALES ? PITCH_CHROMATIC : q->scale;
}

/* The scale's semitones (ascending, from 0) and their count: a table row, or
 * kmask's bits for PITCH_MASK (bit 0 is taken as set; 0 = chromatic). */
static int notes_of(const struct pitch_cfg *q, const unsigned char **t, unsigned char *buf)
{
    unsigned m;
    int i, n = 0;
    if (q->scale != PITCH_MASK) {
        *t = scale_notes[scale_of(q)];
        return scale_len[scale_of(q)];
    }
    m = (q->kmask & 0xfffu) | 1u;
    if (m == 1u)
        m = 0xfffu;
    for (i = 0; i < 12; i++)
        if (m >> i & 1u)
            buf[n++] = (unsigned char)i;
    *t = buf;
    return n;
}

static int range_of(const struct pitch_cfg *q)
{
    return q->range < 1 ? 1 : q->range > PITCH_MAX_RANGE ? PITCH_MAX_RANGE : q->range;
}

static int mod(int a, int n)
{
    a %= n;
    return a < 0 ? a + n : a;
}

/* notes_of's count without building the notes: pitch_degrees runs twice a
 * step (the contour, the note), to_note's notes_of once. */
static int scale_size(const struct pitch_cfg *q)
{
    unsigned m;
    int n = 0;
    if (q->scale != PITCH_MASK)
        return scale_len[scale_of(q)];
    m = (q->kmask & 0xfffu) | 1u;
    if (m == 1u)
        return 12;
    for (; m; m &= m - 1)
        n++;
    return n;
}

int pitch_degrees(const struct pitch_cfg *q)
{
    int d = range_of(q) * scale_size(q) / 12;
    return d < 1 ? 1 : d;
}

/* degree (any int >= 0) -> MIDI note: pv.wtf's rotated scale, octave, root, base, fifths */
static int to_note(const struct pitch_cfg *q, int deg)
{
    const unsigned char *t;
    unsigned char buf[12];
    int n = notes_of(q, &t, buf), sh = mod(q->modal, n), o = deg / n, i = deg - o * n;
    int semi = mod(t[mod(i + sh, n)] - t[sh], 12);
    return q->base + q->root + 12 * o + semi + mod(q->fifths * 7, 12);
}

/* pv.wtf stretchDegrees: away from (s > 0) or toward the centre top/2, clamped to 0..top-1 */
static int stretch(int deg, int top, int s)
{
    int dev = 2 * deg - top;
    if (!s || !dev)
        return deg;
    deg += dev > 0 ? s : -s;
    return deg < 0 ? 0 : deg > top - 1 ? top - 1 : deg;
}

/* floor(v * t / (2^len - 1)) for v < 2^len, t < 128, with 32-bit operations only */
static int scale_value(unsigned v, int t, int len)
{
    unsigned m = len >= 32 ? 0xffffffffu : (1u << len) - 1, r = 0, tt = (unsigned)t;
    int i, d = 0;
    if (len <= 25)              /* v * t < 2^32 */
        return (int)(v * tt / m);
    /* long division, one bit of v at a time: prefix * t = d * m + r, r < m (and t < m) */
    for (i = len - 1; i >= 0; i--) {
        d <<= 1;
        if (r >= m - r) {       /* 2r >= m */
            r -= m - r;
            d++;
        } else {
            r += r;
        }
        if ((v >> i) & 1) {
            if (r >= m - tt) {
                r -= m - tt;
                d++;
            } else {
                r += tt;
            }
        }
    }
    return d;
}

int pitch_interval(int delta, int rho, unsigned bits)
{
    const unsigned char *th;
    int k = (int)(bits & (PITCH_RUNGS - 1)), sign = 1, i;
    delta = delta < 0 ? 0 : delta >= PITCH_GRID ? PITCH_GRID - 1 : delta;
    rho = rho < 0 ? 0 : rho >= PITCH_GRID ? PITCH_GRID - 1 : rho;
    if (rho < PITCH_CENTRE) {           /* falling: the mirror of rising */
        rho = 2 * PITCH_CENTRE - rho;
        k = PITCH_RUNGS - 1 - k;
        sign = -1;
    }
    th = pitch_rungs[delta][rho - PITCH_CENTRE];
    for (i = 0; i < 8 && k >= th[i]; i++)
        ;
    return sign * (i - 4);
}

void pitch_contour_reset(struct pitch_contour *c)
{
    c->pitch = 0;
    c->cycle = 0;
}

void pitch_contour_cycle(const struct pitch_cfg *q, struct pitch_contour *c)
{
    if (q->anchor > 0 && c->cycle % q->anchor == 0)
        c->pitch = 0;
    c->cycle = c->cycle + 1 >= ANCHOR_WRAP ? 0 : c->cycle + 1;
}

void pitch_contour_anchor(const struct pitch_cfg *q, struct pitch_contour *c)
{
    if (q->anchor <= 0)
        return;
    if (c->cycle >= q->anchor || c->cycle < 0)
        c->cycle = 0;                   /* ANCH shortened under the count: anchor now */
    if (c->cycle == 0)
        c->pitch = 0;
    c->cycle++;
}

void pitch_contour_tick(const struct pitch_cfg *q, struct pitch_contour *c, unsigned bits)
{
    int r = pitch_degrees(q), p = c->pitch + pitch_interval(q->delta, q->rho, bits);
    if (q->window == PITCH_FOLD) {
        /* pv.wtf mirrors about 0 and about r - 1/2: together a period of 2r - 1 */
        if (p < 0 || p >= r) {
            p = mod(p, 2 * r - 1);
            if (p >= r)
                p = 2 * r - 1 - p;
        }
    } else if (q->window == PITCH_CLAMP) {
        p = p < 0 ? 0 : p >= r ? r - 1 : p;
    } else {
        p = mod(p, r);
    }
    c->pitch = (short)p;
}

int pitch_note(const struct pitch_cfg *q, unsigned bits, int length, const struct pitch_contour *c)
{
    int t = pitch_degrees(q), d;
    if (q->mode == PITCH_INTERVALS) {
        d = c ? c->pitch : 0;
        if (q->invert) {
            d = t - 1 - d;
            if (d < 0)
                d = 0;
        }
        if (d)
            d = stretch(d, t, q->stretch);
    } else {
        unsigned m;
        length = length < 1 ? 1 : length > 32 ? 32 : length;
        m = length >= 32 ? 0xffffffffu : (1u << length) - 1;
        bits &= m;
        if (q->invert)
            bits = m - bits;
        d = stretch(scale_value(bits, t, length), t, q->stretch);
    }
    return to_note(q, d);
}

int pitch_step(const struct pitch_cfg *q, struct gen_sr *sr, struct pitch_contour *c)
{
    gen_sr_tick(sr);
    if (q->mode == PITCH_INTERVALS)
        pitch_contour_tick(q, c, sr->bits);
    return pitch_note(q, sr->bits, sr->length, c);
}

void pitch_loop(const struct pitch_cfg *q, struct gen_sr *sr, struct pitch_contour *c,
                int n, unsigned char *notes)
{
    int i, x;
    if (n > 0)
        pitch_contour_cycle(q, c);
    for (i = 0; i < n; i++) {
        x = pitch_step(q, sr, c);
        notes[i] = (unsigned char)(x < 0 ? 0 : x > 127 ? 127 : x);
    }
}
