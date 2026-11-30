/* SPDX-License-Identifier: GPL-2.0-or-later */
/* gentest: generators the tests check against their references (DN2's full
 * generator, pv.wtf's density to pulses) that no mod uses, so no mod.json
 * lists this file: a mod links every function of its sources. */
#include "rhythm/pattern.h"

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
