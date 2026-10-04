#!/usr/bin/env python3
"""Sound parameter slots 0, 26, 41, 65 in the kits of patterns A01-A16 (Digitone 1.44).

    ref/digiemumac/.venv/bin/python tools/slotsurvey.py FOLDER

Selects each pattern (PTN + trig key, stopped) on a settled folder and prints
those slots of the four synth Sounds (sound_struct + 0x14 + 2*slot, s16 8.8),
then every slot that held 0 in every Sound seen (docs/findings/plocks.md 1.4).
"""
import os, sys, struct
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import snapcompare as sc
from emu import fwcompare as fc
from emu.session import run_script
s = sc.session(sys.argv[1])
rd = lambda a, n: bytes(s.m.uc.mem_read(a, n))
def slots():
    proj = struct.unpack('>I', rd(0x419f0de0, 4))[0]
    out = []
    for t in range(4):
        p = struct.unpack('>I', rd(proj + 0x250 + 0x60 + 0x328 * t + 0x10, 4))[0]
        v = struct.unpack('>79h', rd(p + 0x14, 158))
        out.append(v)
    cur = struct.unpack('>i', rd(struct.unpack('>I', rd(0x4138f214, 4))[0] + 0x16119, 4))[0]
    return cur, out
run_script(s, fc.parse_script('wait 500\n'))
ALL = {}
for n in range(1, 17):
    run_script(s, fc.parse_script('press PTN\ntap %d\nrelease PTN\nwait 600\n' % n))
    cur, v = slots()
    print('pattern', cur, ' '.join('T%d:%d/%d/%d/%d' % (t + 1, x[0], x[26], x[41], x[65]) for t, x in enumerate(v)))
    for t, x in enumerate(v):
        for i, val in enumerate(x):
            ALL.setdefault(i, set()).add(val)
print('slots whose value is 0 in every sound seen:', [i for i in ALL if ALL[i] == {0}])
s.close()
