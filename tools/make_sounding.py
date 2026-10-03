#!/usr/bin/env python3
"""Copy a settled fwcheck work folder, put our own test sample on its +Drive, and settle it again.

    ref/digiemumac/.venv/bin/python tools/make_sounding.py SRC_DIR OUT_DIR [--wav FILE]

SRC_DIR is an out/check-*/work/{baseline,build}/<id>/ folder fwcheck left (one .syx,
plusdrive.img, bootrom-handoff.bin, snapshots/<name>/gui.snap). OUT_DIR gets a sparse copy,
the sample in /incoming on the card (digiemu emu.samples, as the app's LOAD SAMPLES does),
and a fresh gui.snap from emu.bootstrap.first_run: the card changed, so it rebuilds from the
cold boot, which is where the firmware indexes the card. SRC_DIR is never written.

Without --wav it writes OUT_DIR/../burst220.wav: 150 ms of a 220 Hz sine, 48 kHz 16-bit mono,
a 1 ms attack and an exponential decay. Generated here; no third-party audio.
"""
import argparse, glob, math, os, shutil, struct, subprocess, sys, wave
here = os.path.dirname(os.path.abspath(__file__))
emu_root = os.path.join(here, '..', 'ref', 'digiemumac')
sys.path.insert(0, emu_root)
from emu import bootstrap as bs, device as devmod, samples


def burst(path, rate=48000, freq=220.0, ms=150, attack_ms=1.0, tau_ms=40.0, peak=0.8):
    n = rate * ms // 1000
    frames = bytearray()
    for i in range(n):
        t = i / rate
        env = min(1.0, t * 1000 / attack_ms) * math.exp(-t * 1000 / tau_ms)
        frames += struct.pack('<h', int(round(32767 * peak * env * math.sin(2 * math.pi * freq * t))))
    with wave.open(path, 'wb') as w:
        w.setnchannels(1); w.setsampwidth(2); w.setframerate(rate); w.writeframes(bytes(frames))
    return path


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('src'); ap.add_argument('out'); ap.add_argument('--wav')
    a = ap.parse_args()
    src, out = os.path.abspath(a.src), os.path.abspath(a.out)
    if os.path.exists(out):
        sys.exit('%s exists; remove it first' % out)
    wav = a.wav or burst(os.path.join(os.path.dirname(out), 'burst220.wav'))
    os.makedirs(os.path.dirname(out), exist_ok=True)
    # sparse copy (the card is ~950 MB, mostly holes); logs and the session are not needed
    subprocess.run(['cp', '-a', '--sparse=always', src, out], check=True)
    for f in glob.glob(os.path.join(out, 'snapshots', '*', 'resume.snap')):
        os.remove(f)
    syx = glob.glob(os.path.join(out, '*.syx'))[0]
    paths = bs.FirmwarePaths(out, os.path.basename(syx), os.path.join(emu_root, 'devices'))
    os.environ.update(paths.env())
    dev, _ = devmod.identify(paths.syx)
    p = samples.plan([wav], paths.card)
    if p.rejected:
        sys.exit('rejected: %s' % p.rejected)
    print('writing', [(s.name, s.rate, s.frames) for s in p.samples])
    print('written', samples.write(p))
    options = {'ddr': dev.ddr_bytes or 128 << 20}
    handoff = os.path.join(out, 'bootrom-handoff.bin')
    if os.path.exists(handoff):
        options['start_from'] = handoff      # as fwcheck's boot stage

    def progress(ev):
        if getattr(ev, 'kind', '') in ('start', 'done', 'note'):
            print('  [%s] %s' % (ev.step, ev.text), flush=True)
    gui = bs.first_run(paths, progress=progress, options=options)
    print('settled:', gui)


if __name__ == '__main__':
    main()
