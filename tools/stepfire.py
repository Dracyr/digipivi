#!/usr/bin/env python3
"""Count audio-track step fires while a key script runs (Digitakt mk1 1.54 only).

    ref/digiemumac/.venv/bin/python tools/stepfire.py FOLDER OUT.json SCRIPT [SCRIPT2 ...]

Runs the concatenated SCRIPTs on one settled work folder with fwcheck's run settings, and
hooks the audio step fire 0x4006f4be just past its `step word & 1` test (0x4006f52e,
docs/findings/dt1-154-sequencer.md 2.4): every (ms, track, step) that got past it, i.e.
every step the sequencer would sound. Also dumps track 1's step words, trig conditions
and per-track length at each snap. Writes OUT.json and prints a per-snap-segment count for
track 1 (t = 0).
"""
import glob, json, os, struct, sys
here = os.path.dirname(os.path.abspath(__file__))
emu_root = os.path.join(here, '..', 'ref', 'digiemumac')
sys.path.insert(0, emu_root)
from emu import bootstrap as bs, device as devmod, fwcompare as fc
from emu.session import Session, run_script
from unicorn.m68k_const import UC_M68K_REG_A7

PAST_BIT0 = 0x4006f52e
SEQ_PTR = 0x4199ec38


def main():
    folder, out, scripts = sys.argv[1], sys.argv[2], sys.argv[3:]
    text = '\n'.join(open(p).read() for p in scripts)
    syx = glob.glob(os.path.join(folder, '*.syx'))[0]
    paths = bs.FirmwarePaths(folder, os.path.basename(syx), os.path.join(emu_root, 'devices'))
    os.environ.update(paths.env())
    dev, _ = devmod.identify(paths.syx)
    steps = fc.parse_script(text)
    s = Session(paths.gui, paths.syx, hle=False, ddr=dev.ddr_bytes or 128 << 20)
    uc = s.m.uc
    rd = lambda a, n: bytes(uc.mem_read(a, n))
    fires = []

    def past(uc_, a, sz, d):
        sp = uc_.reg_read(UC_M68K_REG_A7)
        t = struct.unpack('>I', rd(sp + 64, 4))[0]
        st = struct.unpack('>I', rd(sp + 76, 4))[0]
        fires.append((round(s.ms, 1), t, st))
    s.at(PAST_BIT0, past)

    def track1():
        seq = struct.unpack('>I', rd(SEQ_PTR, 4))[0]
        words = struct.unpack('>64H', rd(seq, 128))
        cond = struct.unpack('>64b', rd(seq + 0x200, 64))
        length = struct.unpack('>h', rd(seq + 0x388, 2))[0]
        return {'words': ['%04x' % w for w in words[:16]], 'cond': list(cond[:16]),
                'length': length, 'prob': rd(seq + 0x38c, 1)[0]}
    # run step by step so each snap gets the track-1 state at that moment
    marks, state = [], {}
    for st in steps:
        if st[0] == 'snap':
            marks.append((st[1], s.ms)); state[st[1]] = track1()
        else:
            run_script(s, [st])
        if s.halted:
            break
    s.close()
    json.dump({'marks': marks, 'track1': state, 'fires': fires}, open(out, 'w'))
    bounds = [0.0] + [ms for _l, ms in marks] + [1e12]
    names = ['(start)'] + [l for l, _ms in marks]
    print('halted:', s.halted)
    for i, name in enumerate(names):
        seg = [(ms, st) for ms, t, st in fires if t == 0 and bounds[i] <= ms < bounds[i + 1]]
        print('after %-14s t1 fires %3d  step-1 fires %2d  steps %s' % (
            name, len(seg), sum(1 for _m, st in seg if st == 0), sorted({st for _m, st in seg})))
    for name, v in state.items():
        print('%-14s %s len %d cond %s' % (name, ' '.join(v['words']), v['length'], v['cond']))


if __name__ == '__main__':
    main()
