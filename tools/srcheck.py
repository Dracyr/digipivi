#!/usr/bin/env python3
"""Shift-register test on the emulator: does each loop fire what tools/live_ref.py predicts?

    ref/digiemumac/.venv/bin/python tools/srcheck.py FOLDER SCRIPT [TRACK_LEN] [--pitch]

With --pitch (a live-euclid-pitchtest build) it also captures the note each
event plays (0x400947ea: notes at a2+0x18) and compares generated trigs'
notes with the model's; steps with a stored note trig keep their own notes and
are left out.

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
from unicorn.m68k_const import UC_M68K_REG_D3, UC_M68K_REG_D4, UC_M68K_REG_A2

# DNOS=1.44: the step-fire code is 0x20 higher and RAM globals 0x1000 higher (dn1_144.h)
_D144 = os.environ.get('DNOS') == '1.44'
PASSED_143 = 0x40094574 + (0x20 if _D144 else 0)
EVENT_143 = 0x400947ea + (0x20 if _D144 else 0)          # the event is built: notes at a2 + 0x18
PATDATA_PP_143 = 0x4138e214 + (0x1000 if _D144 else 0)


def expected(track_len, loops, pitch=False):
    tr = L.Track(0)
    tr.p[L.MODE] = 1
    tr.p[L.LISTEN] = 1
    tr.parts[1].sr = True
    tr.p[L.SR_LEN] = 16
    tr.p[L.SR_SEED] = 12345
    tr.p[L.SR_PROB] = 128
    tr.p[L.PITCH] = int(pitch)
    sr = L.new_sr(tr.p)
    contour = (0, 0)
    out, notes = [], []
    for _ in range(loops):
        pat = tr.loop_pattern(sr, track_len)
        out.append([i for i, v in enumerate(pat) if v])
        ns, sr, contour = tr.loop_notes(sr, contour, track_len)
        notes.append(ns)
    return (out, notes) if pitch else out


if __name__ == '__main__':
    pitch = '--pitch' in sys.argv
    args = [a for a in sys.argv[1:] if a != '--pitch']
    folder, script = args[:2]
    track_len = int(args[2]) if len(args) > 2 else 64
    s = sc.session(folder)
    fires = []

    def hook(uc, addr, size, ud):
        if uc.reg_read(UC_M68K_REG_D4) & 0xff == 0:
            fires.append((round(s.ms), uc.reg_read(UC_M68K_REG_D3) & 0xff))
    s.m.uc.hook_add(UC_HOOK_CODE, hook, begin=PASSED_143, end=PASSED_143)
    played = []                 # (fire index, first note) for track 1's events

    def ev_hook(uc, addr, size, ud):
        if uc.reg_read(UC_M68K_REG_D4) & 0xff == 0:
            a2 = uc.reg_read(UC_M68K_REG_A2)
            played.append((len(fires) - 1, uc.mem_read(a2 + 0x18, 1)[0]))
    s.m.uc.hook_add(UC_HOOK_CODE, ev_hook, begin=EVENT_143, end=EVENT_143)
    run_script(s, fc.parse_script(open(script).read()))
    import struct
    pat = struct.unpack('>I', s.m.uc.mem_read(PATDATA_PP_143, 4))[0]
    stored = {i for i in range(64)
              if struct.unpack('>H', s.m.uc.mem_read(pat + 2 * i, 2))[0] & 1}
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
    if pitch:
        want, want_notes = expected(track_len, len(loops), True)
    else:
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
    if pitch:
        # which loop each fire belongs to, then its played note vs the model's
        loop_of, k, last = [], 0, -1
        for _, step in fires:
            if step < last:
                k += 1
            loop_of.append(k)
            last = step
        good = bad = 0
        sample = []
        for idx, note in played:
            if idx < 0:
                continue
            k, step = loop_of[idx], fires[idx][1]
            if step in stored or (k == 0 and step == 0):
                continue
            m = want_notes[k][step]
            if note == m:
                good += 1
            else:
                bad += 1
            if len(sample) < 12:
                sample.append((k, step, note, m))
        print('notes: %d generated trigs played the model note, %d did not; stored-trig steps left out: %s'
              % (good, bad, sorted(stored)))
        print('  (loop, step, played, model): %s' % sample)
        ok &= bad == 0 and good > 0
    distinct = len({tuple(sorted(set(l) - {0})) for l in loops[1:-1]})
    print('%s: %d loops, %d distinct full-loop patterns' % ('OK' if ok else 'FAILED', len(loops), distinct))
    sys.exit(0 if ok else 1)
