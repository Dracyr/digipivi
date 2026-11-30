/* SPDX-License-Identifier: GPL-2.0-or-later */
/* The register's project block with everything changed, for tools/test_turpd.py:
 * -> 0 if all of it was saved and loads back, else the number of the failed check. */
#include "turing/turing.h"
#include "base/pdblock.h"

static unsigned data[TUR_PD_SIZE / 4], tmp[TUR_PD_SIZE / 4], full;
static short def[PDB_TRACKS * TP_COUNT];
static unsigned short pat[PDB_PATTERNS];
static const struct live_clock clocks[TUR_TRACKS];

static void set(int t, int f, int v) { tur_set(t, f, v); }
static int skip(int f) { (void)f; return 0; }

static const struct pdb pd = { data, tmp, def, TUR_PD_SIZE, TP_COUNT, 3, tur_get, set, skip, &full, 0, pat, TP_PITCH };

int turpd_roundtrip(void)
{
    static const int v[TP_COUNT] = { 7, 100, 1234, TUR_PITCH_WALK, -36, 3, 12, PITCH_CLAMP };
    int t, f, p;
    tur_init(clocks);
    pdb_defaults(&pd);
    for (t = 0; t < PDB_TRACKS; t++)
        for (f = 0; f < TP_COUNT; f++)
            tur_set(t, f, v[f]);
    for (p = 0; p < PDB_PATTERNS; p++)
        pat[p] = 0x249;
    pdb_store(&pd);
    if (full)
        return 1;
    tur_init(clocks);
    for (p = 0; p < PDB_PATTERNS; p++)
        pat[p] = 0;
    if (pdb_apply(&pd) != 2)
        return 2;
    for (t = 0; t < PDB_TRACKS; t++)
        for (f = 0; f < TP_COUNT; f++)
            if (f != TP_PITCH && tur_get(t, f) != v[f])
                return 3;
    for (p = 0; p < PDB_PATTERNS; p++)
        if (pat[p] != 0x249)
            return 4;
    return 0;
}
