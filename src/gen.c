/* SPDX-License-Identifier: GPL-2.0-or-later */
/* gen: see gen.h. Each function mirrors tools/gen_ref.py line for line;
 * tools/test_gen.py checks the two against each other. */
#include "gen.h"

#define BIT(i) ((gen_mask)1 << (i))

static gen_mask full(int n)
{
    return gen_low(n);
}

gen_mask gen_euclid(int k, int n)
{
    gen_mask m = 0;
    int i, acc = 0;  /* acc = (i*k) mod n, kept incrementally: no divide per step */
    if (n <= 0 || n > GEN_MAX_STEPS)
        return 0;
    if (k <= 0)
        return 0;
    if (k >= n)
        return full(n);
    for (i = 0; i < n; i++) {
        if (acc < k)
            m |= BIT(i);
        acc += k;
        if (acc >= n)
            acc -= n;
    }
    return m;
}

gen_mask gen_rotate(gen_mask m, int n, int r)
{
    if (n <= 0 || n > GEN_MAX_STEPS)
        return 0;
    r %= n;
    if (r < 0)
        r += n;
    if (!r)
        return m & full(n);
    m &= full(n);
    return ((m << r) | (m >> (n - r))) & full(n);
}

int gen_clamp_rot(int r, int n)
{
    if (n <= 0)
        return 0;
    if (r > n - 1)
        return n - 1;
    if (r < -(n - 1))
        return -(n - 1);
    return r;
}

gen_mask gen_anti_start(int k, int n)
{
    gen_mask m;
    int rem, clustered, spread, gap, i, p;
    if (k < 0 || n <= 0 || n > GEN_MAX_STEPS || k > n)
        return 0;
    if (k == 0)
        return 0;
    if (k == n)
        return full(n);
    if (k == 1)
        return BIT(0);
    if (k == 2)
        return BIT(0) | BIT(1);
    m = BIT(0);
    rem = k - 1;
    clustered = rem / 2;
    for (i = 0; i < clustered; i++)
        m |= BIT(i + 1);
    spread = rem - clustered;
    if (spread > 0) {
        gap = (n - 1 - clustered) / spread;
        for (i = 0; i < spread; i++) {
            p = clustered + 1 + i * gap;
            if (p < n)
                m |= BIT(p);
        }
    }
    return m;
}

gen_mask gen_anti_end(int k, int n)
{
    gen_mask s, m;
    int i;
    if (k < 0 || n <= 0 || n > GEN_MAX_STEPS || k > n)
        return 0;
    if (k == 0)
        return 0;
    if (k == n)
        return full(n);
    s = gen_anti_start(k, n);
    m = s & BIT(0);
    for (i = 1; i < n; i++)
        if (s & BIT(i))
            m |= BIT(n - i);
    return m;
}

static int onsets(gen_mask m, int n, signed char *out)
{
    int i, c = 0;
    for (i = 0; i < n; i++)
        if (m & BIT(i))
            out[c++] = (signed char)i;
    return c;
}

static int wrap(int d, int n)
{
    int ad = d < 0 ? -d : d;
    if (ad * 2 > n)
        d = d > 0 ? d - n : d + n;
    return d;
}

/* How far the i-th hit has to go: from cur[i] to sb[i], the short way round. */
static int hit_dist(const signed char *sb, const signed char *cur, int i, int n)
{
    int d = wrap(sb[i] - cur[i], n);
    return d < 0 ? -d : d;
}

gen_mask gen_interp(gen_mask a, gen_mask b, int n, int t)
{
    signed char sb[GEN_MAX_STEPS], cur[GEN_MAX_STEPS];   /* cur: a's hits, kept in order as they move */
    unsigned char order[GEN_MAX_STEPS];  /* the hits by distance, sorted before any moves */
    int ca, cb, i, j, total, nmoves, made, moved;
    gen_mask r;

    if (n <= 0 || n > GEN_MAX_STEPS)
        return 0;
    if (t <= 0)
        return a;
    if (t >= GEN_ONE)
        return b;
    ca = onsets(a, n, cur);
    cb = onsets(b, n, sb);
    if (ca != cb)
        return t * 2 < GEN_ONE ? a : b;

    total = 0;
    for (i = 0; i < ca; i++) {
        total += hit_dist(sb, cur, i, n);
        order[i] = (unsigned char)i;
    }
    /* stable insertion sort: distance descending, then index ascending (the
     * distances computed as compared: no array of them on the stack) */
    for (i = 1; i < ca; i++) {
        unsigned char o = order[i];
        int d = hit_dist(sb, cur, o, n);
        for (j = i; j > 0 && hit_dist(sb, cur, order[j - 1], n) < d; j--)
            order[j] = order[j - 1];
        order[j] = o;
    }
    nmoves = (t * total + GEN_ONE / 2) / GEN_ONE;

    r = a;
    made = 0;
    while (made < nmoves) {
        moved = 0;
        for (i = 0; i < ca; i++) {
            int idx = order[i], c, d, np;
            if (made >= nmoves)
                break;
            c = cur[idx];              /* the idx-th hit as it stands now */
            d = wrap(sb[idx] - c, n);
            if (d) {
                np = c + (d > 0 ? 1 : -1);
                if (np < 0)
                    np += n;
                else if (np >= n)
                    np -= n;
                if (!(r & BIT(np))) {
                    r &= ~BIT(c);
                    r |= BIT(np);
                    made++;
                    moved = 1;
                    /* a step to a free neighbour keeps the order, except across
                     * the end: the last hit becomes the first, or the first the last */
                    if (np == 0 && c == n - 1) {
                        for (j = ca - 1; j > 0; j--)
                            cur[j] = cur[j - 1];
                        cur[0] = 0;
                    } else if (np == n - 1 && c == 0) {
                        for (j = 0; j < ca - 1; j++)
                            cur[j] = cur[j + 1];
                        cur[ca - 1] = (signed char)(n - 1);
                    } else {
                        cur[idx] = (signed char)np;
                    }
                }
            }
        }
        if (!moved)
            break;
    }
    return r;
}

gen_mask gen_morph(int k, int n, int c)
{
    gen_mask e = gen_euclid(k, n);
    if (c * 2 < GEN_ONE)
        return gen_interp(gen_anti_start(k, n), e, n, c * 2);
    /* 0.9: from the end cluster towards Euclid, as the start side (pv.wtf
     * goes from Euclid towards the cluster: it clusters only near the end) */
    return gen_interp(gen_anti_end(k, n), e, n, (GEN_ONE - c) * 2);
}

int gen_pulses(int density, int n)
{
    int p;
    if (density * 100 >= 99 * GEN_ONE)
        return n;
    if (density * 100 <= GEN_ONE)
        return 0;
    p = (density * n + GEN_ONE / 2) / GEN_ONE;
    return p < 0 ? 0 : p > n ? n : p;
}

gen_mask gen_logic(gen_mask p, gen_mask c, int n, int op)
{
    gen_mask f = full(n);
    switch (op) {
    case GEN_AND:  return p & c;
    case GEN_OR:   return (p | c) & f;
    case GEN_XOR:  return (p ^ c) & f;
    case GEN_NAND: return ~(p & c) & f;
    case GEN_NOR:  return ~(p | c) & f;
    case GEN_MASK: return p & ~c & f;
    default:       return c & f;
    }
}

gen_mask gen_dn2(int n, int k1, int r1, int k2, int r2, int op, int tro)
{
    static const signed char ops[4] = { GEN_OR, GEN_XOR, GEN_AND, GEN_MASK };
    gen_mask a, b;
    if (n <= 0 || n > GEN_MAX_STEPS)
        return 0;
    r1 = gen_clamp_rot(r1, n);
    r2 = gen_clamp_rot(r2, n);
    tro = gen_clamp_rot(tro, n);
    a = gen_rotate(gen_euclid(k1, n), n, r1);
    b = gen_rotate(gen_euclid(k2, n), n, r2);
    return gen_rotate(gen_logic(a, b, n, ops[op & 3]), n, tro);
}
