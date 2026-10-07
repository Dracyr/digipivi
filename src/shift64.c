/* SPDX-License-Identifier: GPL-2.0-or-later */
/* shift64: the two libgcc routines the mods' -Os code calls, a gen_mask
 * shifted by a variable count (gcc inlines that at -O2, at twice the code).
 * A mod has no libgcc, so pvbase exports them to every mod built on it.
 * In 32-bit halves: a 64-bit shift here would call itself. ColdFire is
 * big-endian; n is 0..63, as libgcc's contract. */
#if __BYTE_ORDER__ != __ORDER_BIG_ENDIAN__
#error shift64.c assumes a big-endian target
#endif

typedef union {
    unsigned long long v;
    struct { unsigned hi, lo; } w;
} shift64;

unsigned long long __ashldi3(unsigned long long a, int n);
unsigned long long __lshrdi3(unsigned long long a, int n);

unsigned long long __ashldi3(unsigned long long a, int n)
{
    shift64 x, r;
    x.v = a;
    if (n >= 32) {
        r.w.hi = x.w.lo << (n - 32);
        r.w.lo = 0;
    } else if (n > 0) {
        r.w.hi = x.w.hi << n | x.w.lo >> (32 - n);
        r.w.lo = x.w.lo << n;
    } else {
        return a;
    }
    return r.v;
}

unsigned long long __lshrdi3(unsigned long long a, int n)
{
    shift64 x, r;
    x.v = a;
    if (n >= 32) {
        r.w.lo = x.w.hi >> (n - 32);
        r.w.hi = 0;
    } else if (n > 0) {
        r.w.lo = x.w.lo >> n | x.w.hi << (32 - n);
        r.w.hi = x.w.hi >> n;
    } else {
        return a;
    }
    return r.v;
}
