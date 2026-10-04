#!/usr/bin/env python3
"""TRIG combine (leuclid 0.7) on the emulator: does every step of track 1 fire as the model says?

    DNOS=1.44 ref/digiemumac/.venv/bin/python tools/trigcheck.py FOLDER SCRIPT [--preset 1|3]

FOLDER is a settled live-euclid-test (preset 1: track 1 = E(5,16), LEN 16) or
live-euclid-pitchtest (preset 3: part 2 from a random register, pitch on)
build. Hooks, for track 1:
  - the gate's trig test (1.44 0x40094580, `move.w (a3,d0.l*2),d0`): every
    step the sequencer evaluates; reads the stored step word there (a3 + 2*d0)
    and the engine's TRIG mode (live_tracks[0].p[LP_TRIG], symbol from the
    .syx.map.json) at that instant;
  - the first instruction past the gate (0x40094594): the step fired a note;
  - the event build (0x4009480a): the note it played (a2 + 0x18).
Each evaluated step is compared with combine(mode, generated bit, stored bit)
(tools/live_ref.py; the generated pattern from the model, per loop), and each
note: a step with a stored note trig plays its own first note (track_t +
0x1c0 + 8*step), a generated-only step the model's register note (pitch on)
or the track's default note (track_t + 0x3c0). Step 0 of the first loop
(prepared at PLAY before the masks) is left out. Prints a line per snap
segment: the mode(s) seen, stored trigs, fired steps, mismatches.
"""
import glob, json, os, struct, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import snapcompare as sc
import live_ref as L
from emu import fwcompare as fc
from emu.session import run_script
from unicorn import UC_HOOK_CODE
from unicorn.m68k_const import (UC_M68K_REG_D0, UC_M68K_REG_D1, UC_M68K_REG_D3, UC_M68K_REG_D4,
                                UC_M68K_REG_A2, UC_M68K_REG_A3)

GATE, PASSED, EVENT = 0x40094580, 0x40094594, 0x4009480a       # OS 1.44
LT_SIZE, LT_P_TRIG = 0x28a, 4 * L.TRIG                           # struct live_track (m68k, 0.8)


def symbols(folder):
    syx = glob.glob(os.path.join(folder, '*.syx'))[0]
    for p in (syx + '.map.json', os.path.join(os.path.dirname(__file__), '..', 'out', os.path.basename(syx) + '.map.json')):
        if os.path.exists(p):
            return {k: int(v, 16) for k, v in json.load(open(p)).items() if isinstance(v, str) and v.startswith('0x')}
    sys.exit('no map for ' + syx)


def model(preset, track_len, loops):
    """-> per loop: (generated bits, notes or None)."""
    tr = L.Track(0)
    tr.p[L.ON] = 1
    tr.p[L.MODE] = 1                    # both presets set boolean (0.8's default is locked)
    if preset == 1:
        tr.p[L.LEN], tr.p[L.DENS], tr.p[L.SR_SEED] = 16, 80, 1
    else:
        tr.p[L.LISTEN] = 1
        tr.parts[1].sr = True
        tr.p[L.SR_LEN], tr.p[L.SR_SEED], tr.p[L.SR_PROB], tr.p[L.PITCH] = 16, 12345, 128, 1
        tr.p[L.P_SCALE] = 4             # the preset's pentatonic
    sr, contour, out = L.new_sr(tr.p), (0, 0), []
    for _ in range(loops):
        pat = tr.loop_pattern(sr, track_len)
        notes, sr, contour = tr.loop_notes(sr, contour, track_len)   # NOTE 60: the factory track's
        out.append((pat, notes if tr.p[L.PITCH] else None))
    return out


if __name__ == '__main__':
    args = sys.argv[1:]
    preset = 1
    if '--preset' in args:
        i = args.index('--preset')
        preset = int(args[i + 1])
        del args[i:i + 2]
    folder, script = args[:2]
    sym = symbols(folder)
    s = sc.session(folder)
    uc = s.m.uc
    rd = lambda a, n: bytes(uc.mem_read(a, n))
    evals = []          # [ms, step, word, mode, fired, note, pattern_t]

    def gate(uc_, addr, size, ud):
        if uc_.reg_read(UC_M68K_REG_D4) & 0xff:
            return
        a3, d0 = uc_.reg_read(UC_M68K_REG_A3), uc_.reg_read(UC_M68K_REG_D0)
        word = struct.unpack('>H', rd(a3 + 2 * d0, 2))[0]
        mode = struct.unpack('>i', rd(sym['live_tracks'] + LT_P_TRIG, 4))[0]
        evals.append([s.ms, uc_.reg_read(UC_M68K_REG_D3) & 0xff, word, mode, 0, None, a3])

    def passed(uc_, addr, size, ud):
        if uc_.reg_read(UC_M68K_REG_D4) & 0xff == 0 and uc_.reg_read(UC_M68K_REG_D1) & 1 and evals:
            if evals[-1][1] == uc_.reg_read(UC_M68K_REG_D3) & 0xff:
                evals[-1][4] = 1

    def event(uc_, addr, size, ud):
        if uc_.reg_read(UC_M68K_REG_D4) & 0xff == 0 and evals and evals[-1][4] and evals[-1][5] is None:
            evals[-1][5] = rd(uc_.reg_read(UC_M68K_REG_A2) + 0x18, 1)[0]
    uc.hook_add(UC_HOOK_CODE, gate, begin=GATE, end=GATE)
    uc.hook_add(UC_HOOK_CODE, passed, begin=PASSED, end=PASSED)
    uc.hook_add(UC_HOOK_CODE, event, begin=EVENT, end=EVENT)
    marks = run_script(s, fc.parse_script(open(script).read()))
    pat = struct.unpack('>I', rd(0x4138f214, 4))[0]
    track_len = struct.unpack('>H', rd(pat + 0x3c5, 2))[0]
    if not 1 <= track_len <= 64:
        track_len = 64
    stored_notes = [rd(pat + 0x1c0 + 8 * st, 1)[0] for st in range(64)]
    default_note = rd(pat + 0x3c0, 1)[0]
    s.close()

    # loops: a smaller step starts the next one (as the gate counts)
    k, last = 0, -1
    for e in evals:
        if e[1] < last:
            k += 1
        e.append(k)
        last = e[1]
    want = model(preset, track_len, k + 1)
    bad, notes_ok, notes_bad, prev = [], 0, 0, 0.0
    total_bad = 0
    for label, ms in marks:
        seg = [e for e in evals if prev <= e[0] < ms]
        prev = ms
        if not seg:
            print('%-10s %6.0f ms: no steps' % (label, ms))
            continue
        modes = sorted({L.TRIG_NAMES[e[3]] if 0 <= e[3] < 4 else str(e[3]) for e in seg})
        mis = []
        for ms_, st, word, mode, fired, note, _, loop in seg:
            if loop == 0 and st == 0:
                continue
            gen = want[loop][0][st]
            exp = L.combine(mode, gen, word & 1)
            if fired != exp:
                mis.append((loop, st + 1, 'fired' if fired else 'silent', 'gen %d stored %d %s' % (gen, word & 1, L.TRIG_NAMES[mode])))
            if fired and note is not None:
                if word & 1:
                    wn = stored_notes[st]
                elif want[loop][1] is not None:
                    wn = want[loop][1][st]
                else:
                    wn = default_note
                if note == wn:
                    notes_ok += 1
                else:
                    notes_bad += 1
                    mis.append((loop, st + 1, 'note %d' % note, 'want %d (%s)' % (wn, 'stored' if word & 1 else 'generated')))
        total_bad += len(mis)
        stored = sorted({e[1] + 1 for e in seg if e[2] & 1})
        fired = [e[1] + 1 for e in seg if e[4]]
        print('%-10s %6.0f..%6.0f ms  TRIG %-9s steps %3d  %s' % (label, seg[0][0], seg[-1][0], '/'.join(modes), len(seg),
                                                                 'MATCH' if not mis else '%d DIFFER' % len(mis)))
        print('    stored note trigs seen: %s' % stored)
        print('    fired: %s' % fired[:40])
        for m in mis[:8]:
            print('    differs: loop %d step %d %s, model %s' % m)
    print('track length %d, notes: %d as the model, %d not' % (track_len, notes_ok, notes_bad))
    print('%s: %d evaluated steps of track 1, %d differ' % ('OK' if not total_bad else 'FAILED', len(evals), total_bad))
    sys.exit(1 if total_bad else 0)
