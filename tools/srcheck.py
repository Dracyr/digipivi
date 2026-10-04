#!/usr/bin/env python3
"""Shift-register test on the emulator: does each loop fire what tools/live_ref.py predicts?

    ref/digiemumac/.venv/bin/python tools/srcheck.py FOLDER SCRIPT [TRACK_LEN]

FOLDER is a settled live-euclid-srtest build (track 1 preset: boolean mode,
part 2 heard, source = a 16-bit register at seed 12345, probability 128, over
the whole track). Hooks the step-fire gate (1.43 0x40094574), splits track 1's
fires into loops (a wrap = a smaller step), and compares each loop with the
model. Step 0 of the first loop is prepared before the mod's masks exist and
is left out.
"""
import os
import sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import snapcompare as sc
import live_ref as L
from emu import fwcompare as fc
from emu.session import run_script
from unicorn import UC_HOOK_CODE
from unicorn.m68k_const import UC_M68K_REG_D3, UC_M68K_REG_D4

PASSED_143 = 0x40094574


def expected(track_len, loops):
    tr = L.Track(0)
    tr.p[L.MODE] = 1
    tr.p[L.LISTEN] = 1
    tr.parts[1].sr = True
    tr.p[L.SR_LEN] = 16
    tr.p[L.SR_SEED] = 12345
    tr.p[L.SR_PROB] = 128
    sr = L.new_sr(tr.p)
    out = []
    for _ in range(loops):
        pat = tr.loop_pattern(sr, track_len)
        out.append([i for i, v in enumerate(pat) if v])
        sr = L.advanced(sr, tr.loop_len(track_len))
    return out


if __name__ == '__main__':
    folder, script = sys.argv[1:3]
    track_len = int(sys.argv[3]) if len(sys.argv) > 3 else 64
    s = sc.session(folder)
    fires = []

    def hook(uc, addr, size, ud):
        if uc.reg_read(UC_M68K_REG_D4) & 0xff == 0:
            fires.append((round(s.ms), uc.reg_read(UC_M68K_REG_D3) & 0xff))
    s.m.uc.hook_add(UC_HOOK_CODE, hook, begin=PASSED_143, end=PASSED_143)
    run_script(s, fc.parse_script(open(script).read()))
    s.close()
    loops, cur, last = [], [], -1
    for ms, step in fires:
        if step < last and cur:
            loops.append(cur)
            cur = []
        cur.append(step)
        last = step
    if cur:
        loops.append(cur)
    want = expected(track_len, len(loops))
    ok = True
    for i, (got, w) in enumerate(zip(loops, want)):
        g = sorted(set(got) - ({0} if i == 0 else set()))
        w2 = sorted(set(w) - ({0} if i == 0 else set()))
        complete = i < len(loops) - 1          # the last loop is cut by STOP
        if not complete:
            w2 = [x for x in w2 if x <= max(got)]
        match = g == w2
        ok &= match
        print('loop %d: %s  fired %s' % (i, 'MATCH' if match else 'DIFFERS', g))
        if not match:
            print('        model  %s' % w2)
    distinct = len({tuple(sorted(set(l) - {0})) for l in loops[1:-1]})
    print('%s: %d loops, %d distinct full-loop patterns' % ('OK' if ok else 'FAILED', len(loops), distinct))
    sys.exit(0 if ok else 1)
