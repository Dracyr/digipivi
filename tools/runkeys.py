#!/usr/bin/env python3
"""Run a key script on one settled work folder: every snap as PNG, the audio as WAV, RMS levels.

    ref/digiemumac/.venv/bin/python tools/runkeys.py FOLDER OUT SCRIPT [SCRIPT2 ...]

Several SCRIPTs are concatenated (e.g. tests/sounding-setup.keys tests/x.keys);
set/setpart/poke lines as tools/keyscript.py.
Prints the RMS per 0.25 s and, per snap, the emulated time it was taken at.
"""
import json, math, os, sys, wave
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import snapcompare as sc
import keyscript
from livecheck import symbols
from emu import fwcompare as fc, panel


def levels(pcm, rate, win_s=0.25):
    v = fc._samples(pcm)
    win = int(2 * rate * win_s)
    return [round(math.sqrt(sum(x * x for x in v[i:i + win]) / max(1, len(v[i:i + win]))))
            for i in range(0, len(v), win)]


if __name__ == '__main__':
    folder, out, scripts = sys.argv[1], sys.argv[2], sys.argv[3:]
    text = '\n'.join(open(s).read() for s in scripts)
    ses = sc.session(folder)
    r = fc.Run(ses, keyscript.run(ses, symbols(folder), text))
    ses.close()
    os.makedirs(out, exist_ok=True)
    for label, ms in r.marks:
        if r.screens.get(label):
            panel.write_png(r.screens[label], os.path.join(out, label + '.png'), 3)
    with wave.open(os.path.join(out, 'audio.wav'), 'wb') as w:
        w.setnchannels(2); w.setsampwidth(2); w.setframerate(r.rate); w.writeframes(r.pcm)
    lv = levels(r.pcm, r.rate)
    print('marks:', [(l, round(ms)) for l, ms in r.marks])
    print('halted:', r.halted)
    print('RMS per 0.25 s:', lv)
    json.dump({'marks': r.marks, 'rms_250ms': lv, 'rate': r.rate}, open(os.path.join(out, 'run.json'), 'w'))
