#!/usr/bin/env python3
"""Every evaluated step of one track against the model of the engine's own state.

    DNOS=1.44 ref/digiemumac/.venv/bin/python tools/livecheck.py FOLDER SCRIPT [TRACK]

For settings with no shift-register part (0.9: the register is live, its
state is not in the settings; tools/srcheck.py checks it): at each of the track's gate evaluations (1.44
0x40094580) the tool reads the engine's settings for that track from RAM
(live_tracks[t].p[] and .cfg's parts, symbol from the .syx.map.json) and the
stored step word, builds tools/live_ref.py's pattern for them and checks
fired == combine(TRIG, generated bit, stored bit) (fired: 0x40094594).
Steps right after a settings change (the engine rebuilds at its next UI
tick) are counted apart, not as mismatches. Prints per snap segment the
settings (MODE, DENS, CLU, ROT, part density offsets, enabled parts, TRIG,
SEED), the fired steps with the note each played (0x4009480a) and the result. Step 0 of the first loop (prepared at
PLAY, before the masks) is left out.

With --png DIR every snap is written as a panel PNG.
"""
import glob, json, os, struct, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import snapcompare as sc
import live_ref as L
import parts_ref as P
from emu import fwcompare as fc, panel
from emu.session import run_script
from unicorn import UC_HOOK_CODE
from unicorn.m68k_const import (UC_M68K_REG_D0, UC_M68K_REG_D1, UC_M68K_REG_D3, UC_M68K_REG_D4, UC_M68K_REG_A2,
                                UC_M68K_REG_A3)

GATE, PASSED, EVENT = 0x40094580, 0x40094594, 0x4009480a   # OS 1.44
# struct live_track / parts_part as the build lays them out: read from the mod's le_layout
# (layout()); these are gcc 12's, for a build without it
LT_SIZE, LT_CFG, PART_SIZE, LT_STORED = 0x27e, 96, 28, 0x272


def layout(rd, sym):
    """Set LT_SIZE, LT_CFG, PART_SIZE, LT_STORED from the mod's le_layout (u16[4])."""
    global LT_SIZE, LT_CFG, PART_SIZE, LT_STORED
    if 'le_layout' in sym:
        LT_SIZE, LT_CFG, PART_SIZE, LT_STORED = struct.unpack('>4H', rd(sym['le_layout'], 8))
    return LT_SIZE, LT_CFG, PART_SIZE, LT_STORED


def symbols(folder):
    syx = glob.glob(os.path.join(folder, '*.syx'))[0]
    for p in (syx + '.map.json', os.path.join(os.path.dirname(__file__), '..', 'out', os.path.basename(syx) + '.map.json')):
        if os.path.exists(p):
            return {k: int(v, 16) for k, v in json.load(open(p)).items() if isinstance(v, str) and v.startswith('0x')}
    sys.exit('no map for ' + syx)


def state(raw):
    """live_track bytes -> (p list, parts as (enabled, logic, invert, sr, dens, len, clu, rot, fon, foff))"""
    p = list(struct.unpack('>24i', raw[:96]))
    parts = []
    for i in range(4):
        o = LT_CFG + 8 + PART_SIZE * i
        parts.append(struct.unpack('>4b4h2Q', raw[o:o + PART_SIZE]))
    return tuple(p), tuple(parts), struct.unpack('>Q', raw[LT_STORED:LT_STORED + 8])[0]


def model(st, track_len):
    p, parts, stored = st
    tr = L.Track(0)
    tr.p = list(p)
    tr.stored = [stored >> s & 1 for s in range(64)]     # 0.9: a part with source TRK
    for pt, v in zip(tr.parts, parts):
        pt.enabled, pt.logic, pt.invert, pt.sr = bool(v[0]), v[1], bool(v[2]), v[3]
        pt.density, pt.length, pt.clustering, pt.rotation, pt.force_on, pt.force_off = v[4:]
    return tr.loop_pattern([0] * track_len, track_len)   # no SR part here: see the skip below


def describe(st):
    p, parts, _ = st
    return ('MODE %s DENS %d CLU %d ROT %d TRIG %s SEED %d ON %d | parts dens %s clu %s en %s src %s'
            % ('BOOL' if p[L.MODE] else 'LOCK', p[L.DENS], p[L.CLU], p[L.ROT], L.TRIG_NAMES[p[L.TRIG] & 3],
               p[L.SR_SEED], p[L.ON], [v[4] for v in parts], [v[6] for v in parts], [v[0] for v in parts],
               [v[3] for v in parts]))


PNG = None
if '--png' in sys.argv:                 # --png DIR: every snap as a panel PNG
    i = sys.argv.index('--png')
    PNG = sys.argv[i + 1]
    del sys.argv[i:i + 2]

if __name__ == '__main__':
    folder, script = sys.argv[1:3]
    track = int(sys.argv[3]) - 1 if len(sys.argv) > 3 else 0
    TRACK = track
    sym = symbols(folder)
    s = sc.session(folder)
    uc = s.m.uc
    rd = lambda a, n: bytes(uc.mem_read(a, n))
    layout(rd, sym)
    base = sym['live_tracks'] + LT_SIZE * track
    evals = []          # [ms, step, word, state, fired]

    def gate(uc_, addr, size, ud):
        if uc_.reg_read(UC_M68K_REG_D4) & 0xff != track:
            return
        a3, d0 = uc_.reg_read(UC_M68K_REG_A3), uc_.reg_read(UC_M68K_REG_D0)
        word = struct.unpack('>H', rd(a3 + 2 * d0, 2))[0]
        evals.append([s.ms, uc_.reg_read(UC_M68K_REG_D3) & 0xff, word, state(rd(base, LT_SIZE)), 0])

    def passed(uc_, addr, size, ud):
        if uc_.reg_read(UC_M68K_REG_D4) & 0xff == track and uc_.reg_read(UC_M68K_REG_D1) & 1 and evals:
            if evals[-1][1] == uc_.reg_read(UC_M68K_REG_D3) & 0xff:
                evals[-1][4] = 1
    def event(uc_, addr, size, ud):
        if uc_.reg_read(UC_M68K_REG_D4) & 0xff == track and evals and evals[-1][4] and len(evals[-1]) == 5:
            evals[-1].append(rd(uc_.reg_read(UC_M68K_REG_A2) + 0x18, 1)[0])
    uc.hook_add(UC_HOOK_CODE, event, begin=EVENT, end=EVENT)
    uc.hook_add(UC_HOOK_CODE, gate, begin=GATE, end=GATE)
    uc.hook_add(UC_HOOK_CODE, passed, begin=PASSED, end=PASSED)
    marks = run_script(s, fc.parse_script(open(script).read()))
    pat = struct.unpack('>I', rd(0x4138f214, 4))[0]
    track_len = struct.unpack('>H', rd(pat + 976 * track + 0x3c5, 2))[0]
    if not 1 <= track_len <= 64:
        track_len = 64
    if PNG:
        os.makedirs(PNG, exist_ok=True)
        for label, ms in marks:
            fb = s.screen_at(ms)
            if fb is not None:
                panel.write_png(fb, os.path.join(PNG, label + '.png'), 3)
    s.close()
    cache, prev, total_bad, total_trans, first = {}, 0.0, 0, 0, True
    last_st = None
    for label, ms in marks:
        seg = [e for e in evals if prev <= e[0] < ms]
        prev = ms
        if not seg:
            print('%-14s %7.0f ms: no steps of track %d' % (label, ms, track + 1))
            continue
        bad, trans = [], 0
        for e in seg:
            ms_, st_, word, stt, fired = e[:5]
            changed = last_st is not None and stt != last_st
            last_st = stt
            if first:
                first = False
                if st_ == 0:
                    continue
            if stt[0][L.ON] == 0:
                continue
            if any(v[3] == P.SRC_SR for v in stt[1]) and stt[0][L.MODE] == P.BOOLEAN:
                continue        # a live register (0.9): its state is not in the settings; srcheck.py's
            if stt not in cache:
                cache[stt] = model(stt, track_len)
            exp = L.combine(stt[0][L.TRIG] & 3, cache[stt][st_], word & 1)
            if fired != exp:
                if changed:
                    trans += 1
                else:
                    bad.append((st_ + 1, fired, exp))
        total_bad += len(bad)
        total_trans += trans
        sts = []
        for e in seg:
            if not sts or sts[-1] != e[3]:
                sts.append(e[3])
        print('%-14s %7.0f..%7.0f ms  steps %3d  %s%s' % (label, seg[0][0], seg[-1][0], len(seg),
                                                         'MATCH' if not bad else '%d DIFFER' % len(bad),
                                                         ' (%d at a change)' % trans if trans else ''))
        for x in sts[:3]:
            print('    ' + describe(x))
        print('    fired: %s' % [e[1] + 1 for e in seg if e[4]][:48])
        print('    notes (step:note): %s' % ' '.join('%d:%d' % (e[1] + 1, e[5]) for e in seg if len(e) > 5)[:400])
        for b in bad[:6]:
            print('    differs: step %d fired %d model %d' % b)
    print('track %d length %d' % (track + 1, track_len))
    print('%s: %d evaluated steps, %d differ, %d at a change' % ('OK' if not total_bad else 'FAILED', len(evals),
                                                                total_bad, total_trans))
    sys.exit(1 if total_bad else 0)
