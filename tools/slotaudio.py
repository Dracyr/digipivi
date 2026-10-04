#!/usr/bin/env python3
"""Does the Digitone 1.44 engine use Sound parameter slot X? Poke it, play, compare the audio.

    DNOS=1.44 ref/digiemumac/.venv/bin/python tools/slotaudio.py FOLDER SLOTS VALUE [SCRIPT]

SLOTS: comma list (e.g. 0,26,41,65). Runs the settled FOLDER twice with the same
key script (default: wait 500, PLAY 4 s, STOP): once as is, once with each SLOT of
the four synth Sounds' kit data (sound_struct + 0x14 + 2*slot, s16 8.8; the Sound
is KitActive + 0x60 + 0x328*t) set to VALUE (8.8, e.g. 0x7f00) right after the
first wait. Prints whether the PCM is bit-identical, and shows that the value
reached the engine's per-voice arrays in SRAM (0x800046d4 + 316*voice + 4*slot,
copied by 0x4009bd88) and a control: the same poke on a used slot (66, AMP ATK)
changes the audio (docs/findings/plocks.md).
"""
import hashlib, os, struct, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import snapcompare as sc
from emu import fwcompare as fc
from emu.session import run_script

PROJECT_PP = 0x419f0de0


def run(folder, script, slots, value):
    s = sc.session(folder)
    rd = lambda a, n: bytes(s.m.uc.mem_read(a, n))
    steps = fc.parse_script(script)
    first, rest = steps[:1], steps[1:]
    run_script(s, first)
    if slots:
        proj = struct.unpack('>I', rd(PROJECT_PP, 4))[0]
        for t in range(4):
            p = struct.unpack('>I', rd(proj + 0x250 + 0x60 + 0x328 * t + 0x10, 4))[0]
            for sl in slots:
                s.m.uc.mem_write(p + 0x14 + 2 * sl, struct.pack('>h', value))
    run_script(s, rest)
    sram = {sl: [struct.unpack('>i', rd(0x800046d4 + 316 * v + 4 * sl, 4))[0] >> 16 for v in range(8)]
            for sl in (slots or [26])}
    pcm = bytes(s.pcm)
    s.close()
    return pcm, sram


if __name__ == '__main__':
    folder, slots, value = sys.argv[1], [int(x) for x in sys.argv[2].split(',')], int(sys.argv[3], 0)
    if value >= 0x8000:
        value -= 0x10000
    script = open(sys.argv[4]).read() if len(sys.argv) > 4 else 'wait 500\ntap PLAY\nwait 4000\ntap STOP\nwait 500\n'
    base, sb = run(folder, script, [], 0)
    test, st = run(folder, script, slots, value)
    ctrl, _ = run(folder, script, [66], value)
    v = fc._samples(base)
    rms = (sum(x * x for x in v) / max(1, len(v))) ** 0.5
    print('audio: %.2f s, RMS %.0f; sha256 stock-run %s' % (len(v) / 2 / 44100, rms, hashlib.sha256(base).hexdigest()[:16]))
    print('slots %s = %d: audio %s (sha256 %s)' % (slots, value, 'IDENTICAL' if test == base else 'DIFFERS',
                                                  hashlib.sha256(test).hexdigest()[:16]))
    print('  engine SRAM per voice after the run:', st)
    print('control slot 66 = %d: audio %s' % (value, 'IDENTICAL' if ctrl == base else 'DIFFERS'))
