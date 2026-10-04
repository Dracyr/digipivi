#!/usr/bin/env python3
"""Count sequencer step fires per (track, step) on a settled Digitone 1.43 folder.

    ref/digiemumac/.venv/bin/python tools/dnfires.py FOLDER SCRIPT [TRACK STEP]

Hooks 0x40094574 (1.43), the first instruction past the step-fire gate's trig
test (d4 = track, d3 = step; dn1-144-sequencer.md 2.4). Prints, for each snap
segment of the script, how often TRACK/STEP fired, and the total fires per track.
A fire that passed only as a lock trig (word & 3 == 2: the step's locks, no
note) is printed as (ms, track, 'L<step>').
"""
import collections, os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import snapcompare as sc
from emu import fwcompare as fc
from emu.session import run_script
from unicorn import UC_HOOK_CODE
from unicorn.m68k_const import UC_M68K_REG_D1, UC_M68K_REG_D3, UC_M68K_REG_D4

# DNOS=1.44: the step-fire code is 0x20 higher and RAM globals 0x1000 higher (dn1_144.h)
_D144 = os.environ.get('DNOS') == '1.44'
PASSED_143 = 0x40094574 + (0x20 if _D144 else 0)

if __name__ == '__main__':
    folder, script = sys.argv[1:3]
    track, step = (int(sys.argv[3]), int(sys.argv[4])) if len(sys.argv) > 4 else (0, 0)
    s = sc.session(folder)
    fires = []
    def hook(uc, addr, size, ud):
        fires.append((s.ms, uc.reg_read(UC_M68K_REG_D4) & 0xff, uc.reg_read(UC_M68K_REG_D3) & 0xff,
                      uc.reg_read(UC_M68K_REG_D1) & 3))   # word & 3 after the gate
    s.m.uc.hook_add(UC_HOOK_CODE, hook, begin=PASSED_143, end=PASSED_143)
    marks = run_script(s, fc.parse_script(open(script).read()))
    s.close()
    prev = 0.0
    for label, ms in marks:
        seg = [f for f in fires if prev <= f[0] < ms]
        hit = sum(1 for _, t, st, w in seg if t == track and st == step and w & 1)
        per = collections.Counter(t for _, t, _, _ in seg)
        print('%-12s %7.0f..%7.0f ms  track %d step %d fired %d x;  fires per track %s'
              % (label, prev, ms, track + 1, step + 1, hit, dict(sorted(per.items()))))
        print("   fires (ms, track, step):", [(round(f[0]), f[1] + 1, f[2] + 1 if f[3] & 1 else 'L%d' % (f[2] + 1))
                                         for f in seg][:24])
        prev = ms
