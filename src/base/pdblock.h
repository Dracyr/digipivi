/* SPDX-License-Identifier: GPL-2.0-or-later */
/* pdblock: an engine's settings as a sparse, variable-size project-data block
 * (core-dn1 4.2's CORE_PROJDATA_VARIABLE: core saves only the bytes used).
 * Static functions: each mod includes it once (a mod exports every global
 * symbol, and two mods may not export the same name).
 *   +0..3 used bytes (u32, native word, rounded up to 4: core's stamp reads it),
 *   +4 version, +5 count n, then n entries of 3 bytes: key = synth track
 *   (0-3) << 6 | field (0..63, the engine's numbering), value s16
 *   big-endian. Only fields that differ from the engine's defaults; entries
 *   past the block's room are left out (full counts them). Legacy fixed-size
 *   blocks (without the 4-byte length word: byte 0 is version 1-3, so word 0
 *   is outside [8, size]) and blocks of the version before are read too: the
 *   mod's prior() first puts back what that version's defaults were. */
#ifndef PDBLOCK_H
#define PDBLOCK_H

#define PDB_TRACKS   4
#define PDB_PATTERNS 128
#define PDB_HDR      4                  /* 4-byte CORE_PROJDATA_VARIABLE length word */

struct pdb {
    unsigned *data;                     /* the block (core's copy, 4-byte aligned) */
    unsigned *tmp;                      /* as large: the next packing */
    short *def;                         /* [PDB_TRACKS * fields]: the defaults */
    int size, fields, version;          /* size: max bytes, multiple of 4, including PDB_HDR */
    int (*get)(int t, int f);
    void (*set)(int t, int f, int v);
    int (*skip)(int f);                 /* never saved or loaded */
    unsigned *full;                     /* entries left out at the last packing (evidence): the
                                         * mod's, so the struct can be const (no writable data
                                         * among the code: docs/tiger-style.md) */
    void (*prior)(int on);              /* 1: a block of version - 1 follows (its defaults onto
                                         * the engine, its values read as it saved them); 0:
                                         * done. 0: no older version read */
    unsigned short *pat;                /* optional [PDB_PATTERNS] sparse tail (0 = default) */
    int pat_field;                      /* field stored in pat[] (-1: none); read from legacy */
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
    unsigned char *tmp = (unsigned char *)b->tmp;
    int t, f, n = 0, i, words = b->size / 4, max = (b->size - PDB_HDR - 2) / 3, end;
    *b->full = 0;
    for (i = 0; i < words; i++)
        b->tmp[i] = 0;
    for (t = 0; t < PDB_TRACKS; t++)
        for (f = 0; f < b->fields; f++) {
            int v = b->get(t, f);
            if (b->skip(f) || f == b->pat_field || (short)v == b->def[t * b->fields + f])
                continue;
            if (n == max) {
                ++*b->full;
                continue;
            }
            tmp[PDB_HDR + 2 + 3 * n] = (unsigned char)(t << 6 | f);
            tmp[PDB_HDR + 3 + 3 * n] = (unsigned char)(v >> 8);
            tmp[PDB_HDR + 4 + 3 * n] = (unsigned char)v;
            n++;
        }
    end = PDB_HDR + 2 + 3 * n;
    if (b->pat) {
        int p, np = 0;
        for (p = 0; p < PDB_PATTERNS; p++) {
            unsigned short v = b->pat[p];
            if (!v)
                continue;
            if (end + 1 + 3 * (np + 1) > b->size) {
                ++*b->full;
                continue;
            }
            tmp[end + 1 + 3 * np] = (unsigned char)p;
            tmp[end + 2 + 3 * np] = (unsigned char)(v >> 8);
            tmp[end + 3 + 3 * np] = (unsigned char)v;
            np++;
        }
        if (np > 0) {
            tmp[end] = (unsigned char)np;
            end += 1 + 3 * np;
        }
    }
    tmp[PDB_HDR] = (unsigned char)b->version;
    tmp[PDB_HDR + 1] = (unsigned char)n;
    b->tmp[0] = (unsigned)((end + 3) & ~3);
    for (i = 0; i < words; i++)
        if (b->data[i] != b->tmp[i])
            break;
    if (i < words)
        for (i = 0; i < words; i++)
            b->data[i] = b->tmp[i];
}

/* a loaded block onto the engine (fresh from its init): -> 0 not ours, 1 loaded,
 * 2 loaded with a per-pattern tail */
static int pdb_apply(const struct pdb *b)
{
    const unsigned char *d = (const unsigned char *)b->data;
    int i, n, max, old, payload = b->size, had_pat = 0;
    if (b->data[0] >= PDB_HDR + 4u && b->data[0] <= (unsigned)b->size) {
        payload = (int)b->data[0] - PDB_HDR;
        d += PDB_HDR;                   /* 4.2 variable block: length word, then payload */
    }
    max = (payload - 2) / 3;
    old = b->prior && d[0] + 1 == b->version;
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
    if (b->pat) {
        int off = 2 + 3 * n;
        if (off < payload && d[off] > 0) {
            int np = d[off], pmax = (payload - off - 1) / 3;
            if (np > pmax)
                np = pmax;
            for (i = 0; i < np; i++) {
                int p = d[off + 1 + 3 * i];
                unsigned short v = (unsigned short)(d[off + 2 + 3 * i] << 8 | d[off + 3 + 3 * i]);
                if (p < PDB_PATTERNS)
                    b->pat[p] = v;
            }
            had_pat = 1;
        }
    }
    return had_pat ? 2 : 1;
}

#endif /* PDBLOCK_H */
