/* SPDX-License-Identifier: GPL-2.0-or-later */
/* pdblock: an engine's settings as a sparse project-data block (core-dn1
 * 2.2's core_projdata: core copies the block to and from the project).
 * Static functions: each mod includes it once (a mod exports every global
 * symbol, and two mods may not export the same name).
 *   +0 version, +1 count n, then n entries of 3 bytes: key = synth track
 *   (0-3) << 6 | field (0..63, the engine's numbering), value s16
 *   big-endian. Only fields that differ from the engine's defaults; entries
 *   past the block's room are left out (full counts them). A block of the
 *   version before is read too: the mod's prior() first puts back what that
 *   version's defaults were (its entries only say how a project differed
 *   from them). */
#ifndef PDBLOCK_H
#define PDBLOCK_H

#define PDB_TRACKS 4

struct pdb {
    unsigned char *data;                /* the block (core's copy) */
    unsigned char *tmp;                 /* as large: the next packing */
    short *def;                         /* [PDB_TRACKS * fields]: the defaults */
    int size, fields, version;
    int (*get)(int t, int f);
    void (*set)(int t, int f, int v);
    int (*skip)(int f);                 /* never saved or loaded */
    unsigned *full;                     /* entries left out at the last packing (evidence): the
                                         * mod's, so the struct can be const (no writable data
                                         * among the code: docs/tiger-style.md) */
    void (*prior)(int on);              /* 1: a block of version - 1 follows (its defaults onto
                                         * the engine, its values read as it saved them); 0:
                                         * done. 0: no older version read */
};

/* right after the engine's init: its defaults */
static void pdb_defaults(const struct pdb *b)
{
    int t, f;
    for (t = 0; t < PDB_TRACKS; t++)
        for (f = 0; f < b->fields; f++)
            b->def[t * b->fields + f] = (short)b->get(t, f);
}

/* the engine's settings into data, if they changed it */
static void pdb_store(const struct pdb *b)
{
    int t, f, n = 0, i, max = (b->size - 2) / 3;
    *b->full = 0;
    for (i = 0; i < b->size; i++)
        b->tmp[i] = 0;
    for (t = 0; t < PDB_TRACKS; t++)
        for (f = 0; f < b->fields; f++) {
            int v = b->get(t, f);
            if (b->skip(f) || (short)v == b->def[t * b->fields + f])
                continue;
            if (n == max) {
                ++*b->full;
                continue;
            }
            b->tmp[2 + 3 * n] = (unsigned char)(t << 6 | f);
            b->tmp[3 + 3 * n] = (unsigned char)(v >> 8);
            b->tmp[4 + 3 * n] = (unsigned char)v;
            n++;
        }
    b->tmp[0] = (unsigned char)b->version;
    b->tmp[1] = (unsigned char)n;
    for (i = 0; i < b->size; i++)
        if (b->data[i] != b->tmp[i])
            break;
    if (i < b->size)
        for (i = 0; i < b->size; i++)
            b->data[i] = b->tmp[i];
}

/* a loaded block onto the engine (fresh from its init): -> 1 if it was ours */
static int pdb_apply(const struct pdb *b)
{
    const unsigned char *d = b->data;
    int i, n, max = (b->size - 2) / 3, old = b->prior && d[0] + 1 == b->version;
    if (d[0] != b->version && !old)
        return 0;
    if (old)
        b->prior(1);
    n = d[1] > max ? max : d[1];
    for (i = 0; i < n; i++) {
        int k = d[2 + 3 * i], t = k >> 6, f = k & 63;
        int v = (short)(d[3 + 3 * i] << 8 | d[4 + 3 * i]);
        if (t < PDB_TRACKS && f < b->fields && !b->skip(f))
            b->set(t, f, v);
    }
    if (old)
        b->prior(0);
    return 1;
}

#endif /* PDBLOCK_H */
