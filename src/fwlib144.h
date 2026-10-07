/* SPDX-License-Identifier: GPL-2.0-or-later */
/* fwlib144: the stock OS 1.44's own library routines, for mods (no C library of their own).
 * newlib's and libgcc's, linked into the firmware: plain leaf functions, no locks and no
 * globals but crc32's table, so callable from the UI task and at interrupt level.
 * Each [V]: decompiled in Ghidra (tools/ghidra_leaves.py) and called on the emulated CPU
 * against Python (tools/fwlibcheck.py). OS 1.44 only: another OS needs its own table.
 * docs/findings/fwlib.md. */
#ifndef FWLIB144_H
#define FWLIB144_H

#define FW_MEMCPY   ((void *(*)(void *, const void *, unsigned))0x400fbad8)  /* returns dst */
#define FW_MEMSET   ((void *(*)(void *, int, unsigned))0x400fbb20)           /* returns p */
#define FW_MEMCHR   ((void *(*)(const void *, int, unsigned))0x4013c238)
#define FW_STRCMP   ((int (*)(const char *, const char *))0x4013cdb8)
#define FW_STRNCMP  ((int (*)(const char *, const char *, unsigned))0x4013d270)
#define FW_STRCHR   ((char *(*)(const char *, int))0x4013cc4c)
#define FW_STRNCPY  ((void (*)(char *, const char *, unsigned))0x4013d360)
/* CRC-32 (zlib's: poly 0xedb88320, ~crc in and out); crc = 0 to start */
#define FW_CRC32    ((unsigned (*)(unsigned crc, const void *, unsigned))0x40103b00)
/* libgcc's 64-bit shifts, for a mod's -Os code (gcc calls them by these names) */
#define FW_ASHLDI3  0x4013726c
#define FW_LSHRDI3  0x4013721c
#define FW_ASHRDI3  0x401372bc

#endif /* FWLIB144_H */
