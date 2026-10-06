#!/usr/bin/env python3
"""Run a key script on two fwcheck work folders (stock, custom) and write every snap as PNG.

    ref/digiemumac/.venv/bin/python tools/snapcompare.py STOCK_DIR CUSTOM_DIR SCRIPT OUT

STOCK_DIR/CUSTOM_DIR are out/check-*/work/{baseline,build}/<id>/ folders that fwcheck left;
each holds one .syx and snapshots/<name>/gui.snap (the settled first boot).
"""
import glob, json, math, os, struct, sys, wave
here = os.path.dirname(os.path.abspath(__file__))
emu_root = os.environ.get('DIGIEMU') or os.path.join(here, '..', 'ref', 'digiemumac')
sys.path.insert(0, emu_root)
from emu import bootstrap as bs, device as devmod, fwcompare as fc


def _fast_idle():
    """digiemu's Session builds with fast_idle=False: every pass of the firmware's
    idle spin is a Python call (~6M per emulated second, ~60% of a run). With it
    on, as digiemu's own window runs, an idle spin ends the step and is credited
    as spent: ~2.7x faster, the same fires and screens (docs/findings/split.md).
    DIGIEMU_EXACT=1 keeps digiemu's default."""
    from emu import session as sesmod
    if os.environ.get('DIGIEMU_EXACT') or getattr(sesmod.longrun.build, 'fast_idle', False):
        return
    build = sesmod.longrun.build

    def fast(*a, **k):
        k['fast_idle'] = True
        return build(*a, **k)
    fast.fast_idle = True
    sesmod.longrun.build = fast


def session(folder, timing=None):
    """-> a fresh Session on FOLDER's settled snapshot, with fwcheck's run settings
    (and fast_idle, _fast_idle). timing: emu.cftiming.CycleClock's options (the cycle clock)."""
    from emu.session import Session
    _fast_idle()
    syx = glob.glob(os.path.join(folder, '*.syx'))[0]
    paths = bs.FirmwarePaths(folder, os.path.basename(syx), os.path.join(emu_root, 'devices'))
    os.environ.update(paths.env())
    dev, _ = devmod.identify(paths.syx)
    return Session(paths.gui, paths.syx, hle=False, ddr=dev.ddr_bytes or 128 << 20, timing=timing)


def one(folder, text):
    syx = glob.glob(os.path.join(folder, '*.syx'))[0]
    paths = bs.FirmwarePaths(folder, os.path.basename(syx), os.path.join(emu_root, 'devices'))
    os.environ.update(paths.env())
    dev, _ = devmod.identify(paths.syx)
    steps = fc.parse_script(text)
    bad = fc.script_problems(steps, dev)
    if bad:
        sys.exit('the key script: ' + '; '.join(bad))
    # as fwcheck's run stage: the firmware's own instructions, the device's DDR size
    r, s = fc.run(paths.gui, paths.syx, steps, hle=False, ddr=dev.ddr_bytes or 128 << 20)
    s.close()
    return r


if __name__ == '__main__':
    stock, custom, script, out = sys.argv[1:5]
    text = open(script).read()
    runs = [one(stock, text), one(custom, text)]
    report = fc.compare(*runs, out=out)
    report['audio'] = fc.audio_diff(runs[0].pcm, runs[1].pcm, runs[0].rate)
    for name, r in zip(('stock', 'custom'), runs):
        with wave.open(os.path.join(out, name + '.wav'), 'wb') as w:
            w.setnchannels(2); w.setsampwidth(2); w.setframerate(r.rate); w.writeframes(r.pcm)
        v = fc._samples(r.pcm)
        win = r.rate  # 0.5 s of stereo samples
        levels = [round(math.sqrt(sum(x * x for x in v[i:i + win]) / max(1, len(v[i:i + win]))))
                  for i in range(0, len(v), win)]
        print('%-6s %.2f s audio, RMS per 0.5 s: %s' % (name, len(v) / 2 / r.rate, levels))
    json.dump(report, open(os.path.join(out, 'compare.json'), 'w'), indent=1, default=str)
    print('\n'.join(fc.summary(report)))
