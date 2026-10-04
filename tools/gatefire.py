#!/usr/bin/env python3
"""Step fires of the Digitone mk1 1.43 synth-track step fire while a key script runs.

    ref/digiemumac/.venv/bin/python tools/gatefire.py FOLDER OUT_DIR SCRIPT [SCRIPT2 ...]

FOLDER is a settled fwcheck work folder (stock or a build). Hooks the step fire 0x400944fe
(docs/findings/live-euclid.md): 0x40094574 (past the trig test: d4 = track, d3 = step) and
0x400947ea (the event is built: notes in a2+0x18, count d6, velocity at sp+48, length index
a4). SOLO=T (env) makes the emulator skip every other synth track's fire at 0x40094570, so
the audio is track T alone; the same on stock and on a build, so A/B stays fair.
Writes OUT_DIR/fires.json, OUT_DIR/audio.wav (stereo), and prints per snap segment the
steps track 0 fired (mod 16) with their notes.
"""
import glob, json, os, struct, sys, wave
here = os.path.dirname(os.path.abspath(__file__))
emu_root = os.path.join(here, '..', 'ref', 'digiemumac')
sys.path.insert(0, emu_root)
from emu import bootstrap as bs, device as devmod, fwcompare as fc
from emu.session import Session, run_script
from unicorn.m68k_const import (UC_M68K_REG_A7, UC_M68K_REG_D1, UC_M68K_REG_D3, UC_M68K_REG_D4,
                                UC_M68K_REG_D6, UC_M68K_REG_A2, UC_M68K_REG_A4)

PAST_TEST, TEST, EVENT, ENTRY = 0x40094574, 0x40094570, 0x400947ea, 0x400944fe
PATDATA_PP = 0x4138e214


def main():
    folder, out, scripts = sys.argv[1], sys.argv[2], sys.argv[3:]
    solo = os.environ.get('SOLO')
    os.makedirs(out, exist_ok=True)
    text = '\n'.join(open(p).read() for p in scripts)
    syx = glob.glob(os.path.join(folder, '*.syx'))[0]
    paths = bs.FirmwarePaths(folder, os.path.basename(syx), os.path.join(emu_root, 'devices'))
    os.environ.update(paths.env())
    dev, _ = devmod.identify(paths.syx)
    steps = fc.parse_script(text)
    s = Session(paths.gui, paths.syx, hle=False, ddr=dev.ddr_bytes or 128 << 20)
    uc = s.m.uc
    rd = lambda a, n: bytes(uc.mem_read(a, n))
    R = uc.reg_read
    passed, events = [], []

    def test(uc_, a, sz, d):
        if solo is not None and R(UC_M68K_REG_D4) != int(solo):
            uc_.reg_write(UC_M68K_REG_D1, 0)          # word & 3 := 0: skipped
    if solo is not None:
        s.at(TEST, test)

    def past(uc_, a, sz, d):
        passed.append((round(s.ms, 1), R(UC_M68K_REG_D4), R(UC_M68K_REG_D3)))
    s.at(PAST_TEST, past)

    def event(uc_, a, sz, d):
        sp, a2, n = R(UC_M68K_REG_A7), R(UC_M68K_REG_A2), R(UC_M68K_REG_D6)
        notes = list(rd(a2 + 0x18, max(0, min(n, 8))))  # event +0x18 (objdump prints indexed displacements in hex)
        vel = struct.unpack('>i', rd(sp + 48, 4))[0]
        ln = struct.unpack('>i', struct.pack('>I', R(UC_M68K_REG_A4)))[0]
        events.append((round(s.ms, 1), R(UC_M68K_REG_D4), R(UC_M68K_REG_D3), notes, vel, ln))
    s.at(EVENT, event)

    entries = []
    def entry(uc_, a, sz, d):
        sp = R(UC_M68K_REG_A7)
        t, _pt, _x, st = struct.unpack('>4I', rd(sp + 4, 16))
        entries.append((round(s.ms, 1), t, st))
    s.at(ENTRY, entry)

    reads = []
    if os.environ.get('WATCH'):                  # PCs reading track 0's step words (play start)
        import unicorn
        from unicorn.m68k_const import UC_M68K_REG_PC
        pt0 = struct.unpack('>I', rd(PATDATA_PP, 4))[0]
        def rw(uc_, acc, addr, size, value, ud):
            if len(reads) < 4000:
                reads.append((round(s.ms, 1), '%x' % R(UC_M68K_REG_PC), (addr - pt0) // 2))
        uc.hook_add(unicorn.UC_HOOK_MEM_READ, rw, begin=pt0, end=pt0 + 127)

    def track(t):
        pt = struct.unpack('>I', rd(PATDATA_PP, 4))[0]
        td = pt + 976 * t
        return {'words': ['%04x' % w for w in struct.unpack('>64H', rd(td, 128))],
                'note0': [rd(td + 0x1c0 + 8 * i, 1)[0] for i in range(64)],
                'vel': list(struct.unpack('>64b', rd(td + 0x80, 64))),
                'len': list(struct.unpack('>64b', rd(td + 0xc0, 64))),
                'cond': list(struct.unpack('>64b', rd(td + 0x140, 64))),
                'defaults': rd(td + 0x3c0, 3).hex(), 'length': struct.unpack('>h', rd(td + 0x3c5, 2))[0]}
    marks, state = [], {}
    for st in steps:
        if st[0] == 'snap':
            marks.append((st[1], s.ms)); state[st[1]] = track(0)
        else:
            run_script(s, [st])
        if s.halted:
            break
    pcm, rate = bytes(s.pcm), s.audio_cfg['rate'] if s.audio_cfg else 48000
    s.close()
    with wave.open(os.path.join(out, 'audio.wav'), 'wb') as w:
        w.setnchannels(2); w.setsampwidth(2); w.setframerate(rate); w.writeframes(pcm)
    json.dump({'marks': marks, 'track0': state, 'passed': passed, 'events': events, 'entries': entries, 'reads': reads, 'solo': solo},
              open(os.path.join(out, 'fires.json'), 'w'))
    print('halted:', s.halted, 'marks:', [(l, round(ms)) for l, ms in marks])
    bounds = [0.0] + [ms for _l, ms in marks] + [1e12]
    names = ['(start)'] + [l for l, _ms in marks]
    for i, name in enumerate(names):
        inseg = lambda ms: bounds[i] <= ms < bounds[i + 1]
        p = [(ms, t, st) for ms, t, st in passed if inseg(ms)]
        ev = [e for e in events if inseg(e[0]) and e[1] == 0]
        print('after %-10s passed per track %s' % (name, [sum(1 for x in p if x[1] == t) for t in range(4)]))
        print('   t0 steps %s' % [st for _m, t, st in p if t == 0])
        print('   t0 entries (ms, step) %s' % [(round(m_), st) for m_, t, st in entries if t == 0 and inseg(m_)][:40])
        print('   t0 events (step, notes, vel, len) %s' % [(e[2], e[3], e[4], e[5]) for e in ev])
    for name, v in state.items():
        print('%s: words %s' % (name, ' '.join(v['words'][:16])))
        print('   note0 %s\n   vel %s\n   len %s\n   cond %s\n   defaults %s length %d' % (
            v['note0'][:16], v['vel'][:16], v['len'][:16], v['cond'][:16], v['defaults'], v['length']))


if __name__ == '__main__':
    main()
