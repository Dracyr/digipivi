/* SPDX-License-Identifier: GPL-2.0-or-later */
/* parts: see parts.h. Mirrors tools/parts_ref.py; tools/test_parts.py checks it. */
#include "parts.h"

static int clampi(int v, int lo, int hi)
{
    return v < lo ? lo : v > hi ? hi : v;
}

static gen_mask full(int n)
{
    return n >= 64 ? ~(gen_mask)0 : ((gen_mask)1 << n) - 1;
}

void parts_lengths(const struct parts_cfg *c, int n, int *lens)
{
    int w[PARTS_N], order[PARTS_N], total = 0, sum = 0, diff, inc, rem, i, j, cnt = 0;
    if (c->mode == PARTS_BOOLEAN) {
        for (i = 0; i < PARTS_N; i++)
            lens[i] = n;
        return;
    }
    for (i = 0; i < PARTS_N; i++) {
        int x = PARTS_WONE + c->p[i].length;
        w[i] = c->p[i].enabled ? (x > PARTS_WONE / 10 ? x : PARTS_WONE / 10) : 0;
        total += w[i];
    }
    if (!total) {
        for (i = 0; i < PARTS_N; i++)
            lens[i] = 0;
        return;
    }
    for (i = 0; i < PARTS_N; i++) {
        lens[i] = w[i] ? (2 * w[i] * n + total) / (2 * total) : 0;   /* round(w/total*n) */
        if (w[i] && lens[i] < 1)
            lens[i] = 1;
        sum += lens[i];
    }
    diff = n - sum;
    if (!diff)
        return;
    for (i = 0; i < PARTS_N; i++) {              /* enabled parts, longest first, stable */
        if (!c->p[i].enabled)
            continue;
        for (j = cnt; j > 0 && lens[order[j - 1]] < lens[i]; j--)
            order[j] = order[j - 1];
        order[j] = i;
        cnt++;
    }
    inc = diff > 0 ? 1 : -1;
    rem = diff > 0 ? diff : -diff;
    for (i = 0; i < cnt && rem > 0; i++) {
        if (inc < 0 && lens[order[i]] <= 1)
            continue;
        lens[order[i]] += inc;
        rem--;
    }
}

/* pulses for a part: density in 1/65536 so the original's float maths is exact */
static int part_pulses(int g, int pd, int n)
{
    long d;
    int k;
    if (pd > 0)
        d = (long)g * 256 + (long)(256 - g) * pd;
    else if (pd < 0)
        d = (long)g * (256 + pd);
    else
        d = (long)g * 256;
    if (d < 0)
        d = 0;
    if (d > 65536)
        d = 65536;
    if (d * 100 >= 99L * 65536)
        k = n;
    else if (d * 100 <= 65536)
        k = 0;
    else
        k = (int)((d * n + 32768) / 65536);
    return clampi(k, 0, n);
}

gen_mask parts_pattern(const struct parts_cfg *c, gen_mask sr, int n)
{
    int lens[PARTS_N], i, off = 0;
    gen_mask out[PARTS_N], r = 0;
    if (n <= 0 || n > GEN_MAX_STEPS)
        return 0;
    parts_lengths(c, n, lens);
    for (i = 0; i < PARTS_N; i++) {
        const struct parts_part *p = &c->p[i];
        int len = lens[i];
        gen_mask src, o;
        if (!len) {
            out[i] = 0;
            continue;
        }
        if (c->mode == PARTS_BOOLEAN && p->sr)
            src = sr & full(n);
        else
            src = gen_morph(part_pulses(c->density, p->density, len), len,
                            clampi(c->clustering + p->clustering, 0, GEN_ONE));
        o = gen_rotate(src, len, c->rotation + p->rotation);
        if (c->mode == PARTS_BOOLEAN && i > 0 && p->logic)
            o = gen_logic(out[i - 1], o, len, p->logic);
        if (p->invert)
            o = ~o & full(len);
        o = (o | (p->force_on & full(len))) & ~(p->force_off & ~p->force_on & full(len));
        out[i] = o;
    }
    if (c->mode == PARTS_BOOLEAN)
        return out[clampi(c->listen, 0, PARTS_N - 1)];
    for (i = 0; i < PARTS_N; i++) {            /* the parts one after another */
        if (lens[i])
            r |= (out[i] & full(lens[i])) << off;
        off += lens[i];
    }
    return r & full(n);
}
