#!/usr/bin/env python3
"""The Digitone's keyboard scales vs dulcarnon's copy (tur_kbd_mask, sec_turing's names).

    DNOS=1.44 ref/digiemumac/.venv/bin/python tools/kbdtable.py FOLDER

FOLDER is a settled leuclid 0.8 fwcheck work folder (its .syx.map.json gives
tur_kbd_mask). Reads, from the emulator's memory after boot:
  - the firmware's scale table (1.44 0x401d44b8: 35 rows of 8 s32 semitones,
    -1 padded) and its short names (0x40242160: 36 char pointers, CHRO first);
  - the mod's tur_kbd_mask (35 u16, bit i = semitone i) from its symbol.
Prints each row and checks mask == the row's semitones, and the names
against tools/live_ref.py's KBD_NAMES (= seqpage.c's t_kbd).
"""
import os, struct, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import snapcompare as sc
import live_ref as L
from livecheck import symbols

TABLE, NAMES, N = 0x401d44b8, 0x40242160, 35

if __name__ == '__main__':
    folder = sys.argv[1]
    sym = symbols(folder)
    s = sc.session(folder)
    rd = lambda a, n: bytes(s.m.uc.mem_read(a, n))
    mine = struct.unpack('>%dH' % N, rd(sym['tur_kbd_mask'], 2 * N))
    names = []
    for i in range(N + 1):
        p = struct.unpack('>I', rd(NAMES + 4 * i, 4))[0]
        names.append(rd(p, 8).split(b'\0')[0].decode('latin-1'))
    bad = 0
    for i in range(N):
        row = struct.unpack('>8i', rd(TABLE + 32 * i, 32))
        m = 0
        for v in row:
            if v >= 0:
                m |= 1 << (v % 12)
        ok = m == mine[i] == L.KBD_MASKS[i] and names[i + 1] == L.KBD_NAMES[i + 1]
        bad += not ok
        print('%2d %-5s %-32s fw 0x%03x mod 0x%03x %s' % (i, names[i + 1], row, m, mine[i], 'ok' if ok else 'DIFFERS'))
    if names[0] != L.KBD_NAMES[0]:
        bad += 1
    s.close()
    print('%s: %d scales, names[0] %r, %d differ' % ('OK' if not bad else 'FAILED', N, names[0], bad))
    sys.exit(1 if bad else 0)
