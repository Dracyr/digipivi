#!/usr/bin/env python3
"""FUNC + EUCL off (freeze) on the emulator: does the frozen track play what the generator played?

    DNOS=1.44 ref/digiemumac/.venv/bin/python tools/freezecheck.py FOLDER tests/freeze09.keys [--track 2] [--png DIR]

The melody must repeat each loop (the script sets P.MODE ABS, PROB 256): the
steps already played when YES is pressed are frozen as the next loop has
them, the rest as the loop playing, and the check compares with one loop.
Hooks the synth-track step fire (as tools/trigcheck.py: the gate's step test, the first
instruction past it, the event's note) for one track. Takes the steps that fired and
their notes in the snap segment ending at 'before' (EUCL on, generated) and in the one
ending at 'after' (EUCL off, the frozen trigs), one loop each, and compares them. Also
checks the step words after the freeze against le_frozen_mask (the loop the mod froze)
and that EUCL is off.
"""
import glob, json, os, struct, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import snapcompare as sc
import keyscript
import livecheck as LC
from emu import fwcompare as fc, panel
from emu.session import run_script
from unicorn import UC_HOOK_CODE
from unicorn.m68k_const import UC_M68K_REG_D1, UC_M68K_REG_D3, UC_M68K_REG_D4, UC_M68K_REG_A2

GATE, PASSED, EVENT = 0x40094580, 0x40094594, 0x4009480a       # OS 1.44
PATDATA = 0x4138f214


def symbols(folder):
    syx = glob.glob(os.path.join(folder, '*.syx'))[0]
    for p in (syx + '.map.json', os.path.join(os.path.dirname(__file__), '..', 'out', os.path.basename(syx) + '.map.json')):
        if os.path.exists(p):
            return {k: int(v, 16) for k, v in json.load(open(p)).items() if isinstance(v, str) and v.startswith('0x')}
    sys.exit('no map for ' + syx)


def loops(evs, length):
    """evs [(ms, step, fired, note)] -> whole loops [(start ms, {step: note} of the steps that
    fired)], from one step 1 to the next. The first is left out: its step 1 is the one the
    sequencer prepares at PLAY, before the masks (as tools/trigcheck.py)."""
    starts = [i for i, e in enumerate(evs) if e[1] == 0][1:]
    out = []
    for a, b in zip(starts, starts[1:]):
        seg = evs[a:b]
        if sorted(e[1] for e in seg) == list(range(length)):
            out.append((seg[0][0], {e[1] + 1: e[3] for e in seg if e[2]}))
    return out


if __name__ == '__main__':
    args = sys.argv[1:]
    opt = lambda k, d: (args.pop(args.index(k) + 1), args.remove(k))[0] if k in args else d
    track, png = int(opt('--track', '2')) - 1, opt('--png', None)
    folder, script = args[:2]
    sym = symbols(folder)
    s = sc.session(folder)
    uc = s.m.uc
    rd = lambda a, n: bytes(uc.mem_read(a, n))
    evs = []                            # [ms, step, fired, note]

    def gate(u, addr, size, ud):
        if u.reg_read(UC_M68K_REG_D4) & 0xff == track:
            evs.append([s.ms, u.reg_read(UC_M68K_REG_D3) & 0xff, 0, None])

    def passed(u, addr, size, ud):
        if (u.reg_read(UC_M68K_REG_D4) & 0xff == track and u.reg_read(UC_M68K_REG_D1) & 1 and evs
                and evs[-1][1] == u.reg_read(UC_M68K_REG_D3) & 0xff):
            evs[-1][2] = 1

    def event(u, addr, size, ud):
        if u.reg_read(UC_M68K_REG_D4) & 0xff == track and evs and evs[-1][2] and evs[-1][3] is None:
            evs[-1][3] = rd(u.reg_read(UC_M68K_REG_A2) + 0x18, 1)[0]
    uc.hook_add(UC_HOOK_CODE, gate, begin=GATE, end=GATE)
    uc.hook_add(UC_HOOK_CODE, passed, begin=PASSED, end=PASSED)
    uc.hook_add(UC_HOOK_CODE, event, begin=EVENT, end=EVENT)
    marks = dict(keyscript.run(s, sym, open(script).read()))
    pat = struct.unpack('>I', rd(PATDATA, 4))[0]
    trk = pat + 976 * track
    length = struct.unpack('>H', rd(trk + 0x3c5, 2))[0]
    words = [struct.unpack('>H', rd(trk + 2 * i, 2))[0] for i in range(length)]
    stored = sum(1 << i for i, w in enumerate(words) if w & 1)
    fm = sym.get('le_frozen_mask', sym.get('euc_frozen_mask'))
    frozen = struct.unpack('>Q', rd(fm, 8))[0]
    nfrozen = struct.unpack('>I', rd(sym.get('le_frozen', sym.get('euc_frozen')), 4))[0]
    on = struct.unpack('>i', rd(sym['euc_tracks'] + LC.layout(rd, sym)[0] * track, 4))[0]   # EP_ON
    notes = {i + 1: rd(trk + 0x1c0 + 8 * i, 1)[0] for i in range(length) if words[i] & 1}
    if png:
        os.makedirs(png, exist_ok=True)
        for label, ms in marks.items():
            if s.screens.get(label) if hasattr(s, 'screens') else None:
                panel.write_png(s.screens[label], os.path.join(png, label + '.png'), 3)
    s.close()
    if os.environ.get('FREEZE_DEBUG'):
        for e in evs:
            print('  %7.0f step %2d fired %d note %s' % tuple(e))
    ls = loops(evs, length)
    pre = [l for st, l in ls if st < marks['prompt'] and st + 1 < marks['prompt']]
    post = [l for st, l in ls if st > marks['frozen']]
    before, after = (pre[-1] if pre else None), (post[-1] if post else None)
    print('loops before the freeze: %d, after: %d' % (len(pre), len(post)))
    ok = True
    print('track %d, length %d; freezes %d, EUCL now %d' % (track + 1, length, nfrozen, on))
    print('before (generated): %s' % before)
    print('after  (frozen)   : %s' % after)
    print('step words: note trigs %s, stored notes %s' % (sorted(notes), notes))
    print('frozen mask %#x, stored %#x' % (frozen, stored))
    if nfrozen != 1 or on != 0:
        ok = False; print('FAIL: not frozen once, or EUCL still on')
    if frozen != stored:
        ok = False; print('FAIL: the step words differ from the frozen loop')
    if before is None or after is None or before != after:
        ok = False; print('FAIL: the frozen loop does not play as the generated one')
    print('OK' if ok else 'FAILED')
    sys.exit(0 if ok else 1)
