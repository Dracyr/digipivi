#!/usr/bin/env python3
"""Every evaluated step of one track against the model of the engine's own state.

    DNOS=1.44 ref/digiemumac/.venv/bin/python tools/livecheck.py FOLDER SCRIPT [TRACK]

For settings with no shift-register part (0.9: the register is live, its
state is not in the settings; tools/srcheck.py checks it): at each of the track's gate evaluations (1.44
0x40094580) the tool reads the engine's settings for that track from RAM
(euc_tracks[t] and tur_tracks[t], symbols from the .syx.map.json) and the
stored step word, builds tools/live_ref.py's pattern for them and checks
fired == the generated bit (fired: 0x40094594).
Steps right after a settings change (the engine rebuilds at its next UI
tick) are counted apart, not as mismatches. Prints per snap segment the
settings (MODE, DENS, CLU, ROT, part density offsets, enabled parts,
SEED), the fired steps with the note each played (0x4009480a) and the result. Step 0 of the first loop (prepared at
PLAY, before the masks) is left out.

With --png DIR every snap is written as a panel PNG.
"""
import glob, json, os, struct, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import snapcompare as sc
import keyscript
import live_ref as L
import parts_ref as P
from emu import fwcompare as fc, panel
from emu.session import run_script
from unicorn import UC_HOOK_CODE
from unicorn.m68k_const import (UC_M68K_REG_D0, UC_M68K_REG_D1, UC_M68K_REG_D3, UC_M68K_REG_D4, UC_M68K_REG_A2,
                                UC_M68K_REG_A3)

GATE, PASSED, EVENT = 0x40094580, 0x40094594, 0x4009480a   # OS 1.44
# struct euc_track / parts_part / tur_track as the build lays them out: read from the engines'
# euc_layout and tur_layout (layout())
EUC_SIZE = EUC_CFG = PART_SIZE = EUC_STORED = TUR_SIZE = TUR_PQ = None
TUR_SEED = TUR_SRLEN = TUR_PROB = TUR_PITCH = None


def layout(rd, sym):
    """Set the struct layout from the build's euc_layout (u16[4]) and tur_layout (u16[6]: the
    size, then the offsets of reg.pq, seed, reg.sr_now.length, reg.prob, reg.pitch)."""
    global EUC_SIZE, EUC_CFG, PART_SIZE, EUC_STORED, TUR_SIZE, TUR_PQ, TUR_SEED, TUR_SRLEN, TUR_PROB, TUR_PITCH
    EUC_SIZE, EUC_CFG, PART_SIZE, EUC_STORED = struct.unpack('>4H', rd(sym['euc_layout'], 8))
    if 'tur_layout' in sym:             # no register installed (pveuclid alone): its fields read as defaults
        TUR_SIZE, TUR_PQ, TUR_SEED, TUR_SRLEN, TUR_PROB, TUR_PITCH = struct.unpack('>6H', rd(sym['tur_layout'], 12))
    return EUC_SIZE, EUC_CFG, PART_SIZE, EUC_STORED, TUR_SIZE, TUR_PQ


# the register's settings with no register installed (src/tur.c tur_init): LEN 16, PROB 256, the
# rest 0 (only LEN reaches the rhythm's model: an SR part's tap, and those are silent without a
# register)
TUR_DEFAULT = [16, 256] + [0] * 14


def tur_settings(tur):
    """tur_track bytes -> its settings in tur.h's TP_* order (the engine keeps them in reg and
    reg.pq, as tur_get reads them)"""
    i32 = lambda o: struct.unpack('>i', tur[o:o + 4])[0]
    q = struct.unpack('>12b', tur[TUR_PQ:TUR_PQ + 12])  # scale root base modal fifths range mode ibits
    scale, root, base, modal, fifths, rnge, mode, ibits, delta, rho, window, anchor = q  # delta rho window anchor
    return [i32(TUR_SRLEN), i32(TUR_PROB), i32(TUR_SEED), i32(TUR_PITCH), mode, scale, root, base, modal,
            fifths, rnge, ibits, delta, rho, window, anchor]


def track_state(rd, sym, t):
    """track t's settings in RAM -> state(): its euc_track bytes and the register's settings"""
    tur = tur_settings(rd(sym['tur_tracks'] + TUR_SIZE * t, TUR_SIZE)) if 'tur_tracks' in sym else TUR_DEFAULT
    return state(rd(sym['euc_tracks'] + EUC_SIZE * t, EUC_SIZE), tur)


def symbols(folder):
    syx = glob.glob(os.path.join(folder, '*.syx'))[0]
    for p in (syx + '.map.json', os.path.join(os.path.dirname(__file__), '..', 'out', os.path.basename(syx) + '.map.json')):
        if os.path.exists(p):
            return {k: int(v, 16) for k, v in json.load(open(p)).items() if isinstance(v, str) and v.startswith('0x')}
    sys.exit('no map for ' + syx)


def state(euc, tur):
    """euc_track bytes and the register's settings -> (p list in live.h's LP_* order: the
    rhythm's EP_* then the register's TP_*, parts as (enabled, logic, invert, sr, dens, len,
    clu, rot, fon, foff), stored trigs)"""
    on, loop = struct.unpack('>2i', euc[:8])                     # euc_track: on, loop, then cfg
    mode, listen, dens, clu, rot = struct.unpack('>2b3h', euc[EUC_CFG:EUC_CFG + 8])
    p = [on, loop, mode, listen, dens, clu, rot] + list(tur)
    assert len(p) == L.NP
    parts = []
    for i in range(4):
        o = EUC_CFG + 8 + PART_SIZE * i
        parts.append(struct.unpack('>4b4h2Q', euc[o:o + PART_SIZE]))
    return tuple(p), tuple(parts), struct.unpack('>Q', euc[EUC_STORED:EUC_STORED + 8])[0]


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
    return ('MODE %s DENS %d CLU %d ROT %d SEED %d ON %d | parts dens %s clu %s en %s src %s'
            % ('BOOL' if p[L.MODE] else 'LOCK', p[L.DENS], p[L.CLU], p[L.ROT],
               p[L.SR_SEED], p[L.ON], [v[4] for v in parts], [v[6] for v in parts], [v[0] for v in parts],
               [v[3] for v in parts]))


PNG = None

if __name__ == '__main__':
    if '--png' in sys.argv:             # --png DIR: every snap as a panel PNG
        i = sys.argv.index('--png')
        PNG = sys.argv[i + 1]
        del sys.argv[i:i + 2]
    folder, script = sys.argv[1:3]
    track = int(sys.argv[3]) - 1 if len(sys.argv) > 3 else 0
    TRACK = track
    sym = symbols(folder)
    s = sc.session(folder)
    uc = s.m.uc
    rd = lambda a, n: bytes(uc.mem_read(a, n))
    layout(rd, sym)
    evals = []          # [ms, step, word, state, fired]

    def gate(uc_, addr, size, ud):
        if uc_.reg_read(UC_M68K_REG_D4) & 0xff != track:
            return
        a3, d0 = uc_.reg_read(UC_M68K_REG_A3), uc_.reg_read(UC_M68K_REG_D0)
        word = struct.unpack('>H', rd(a3 + 2 * d0, 2))[0]
        evals.append([s.ms, uc_.reg_read(UC_M68K_REG_D3) & 0xff, word, track_state(rd, sym, track), 0])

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
    marks = keyscript.run(s, sym, open(script).read())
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
            exp = cache[stt][st_]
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
