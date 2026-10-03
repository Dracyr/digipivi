#!/usr/bin/env python3
"""Per-segment audio A/B of a tools/snapcompare.py output, aligned for play-start jitter.

    ref/digiemumac/.venv/bin/python tools/abaudio.py CMP_DIR NAME:T0:T1[:REF] ... [--png OUT.png]
        [--wav PREFIX:NAME:FROM:TO ...]

CMP_DIR holds stock.wav and custom.wav. Each NAME:T0:T1 is a segment in emulated ms
(e.g. one PLAY..STOP). The two builds latch PLAY on different audio blocks, so the same
hits land a few samples apart: the custom side is shifted by the lag (within +-10 ms) that
best matches the 100 ms window at REF (default T0+1200, which should be a hit both play).
Then emu.fwcompare.audio_diff (100 ms windows) runs on the aligned segment.

--png draws each segment's envelope, stock above custom, with a tick every 16th note.
--wav writes PREFIX-stock.wav / PREFIX-custom.wav: mono, FROM..TO ms into segment NAME
(aligned), 48 kHz 16-bit. Writes CMP_DIR/segments.json.
"""
import json, os, struct, sys, wave, zlib
here = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(here, '..', 'ref', 'digiemumac'))
from emu import fwcompare as fc

STEP_MS = 60000 / 98 / 4      # a 16th at the factory project's 98 BPM


def mono(path):
    with wave.open(path) as w:
        raw, rate = w.readframes(w.getnframes()), w.getframerate()
    return raw, struct.unpack('<%dh' % (len(raw) // 2), raw)[0::2], rate


def corr(x, y):
    den = (sum(p * p for p in x) * sum(q * q for q in y)) ** .5
    return sum(p * q for p, q in zip(x, y)) / den if den else 0.0


def png(path, rows, width=900, row_h=48, gap=10):
    """rows: [(samples, label_is_custom)]; a pure-Python greyscale PNG."""
    h = len(rows) * row_h + (len(rows) // 2) * gap
    img = [[255] * width for _ in range(h)]
    y0 = 0
    for k, (x, rate) in enumerate(rows):
        n = len(x)
        for col in range(width):
            seg = x[col * n // width:(col + 1) * n // width] or [0]
            hi, lo = max(seg), min(seg)
            mid = y0 + row_h // 2
            a = mid - int(hi / 32768 * row_h * 2.0)
            b = mid - int(lo / 32768 * row_h * 2.0)
            for yy in range(max(y0, min(a, b)), min(y0 + row_h, max(a, b) + 1)):
                img[yy][col] = 0
            img[mid][col] = min(img[mid][col], 200)
        step_px = STEP_MS / 1000 * rate * width / n
        s = 0
        while s * step_px < width:
            for yy in range(y0, y0 + (6 if s % 4 else 12)):
                img[yy][int(s * step_px)] = min(img[yy][int(s * step_px)], 120 if s % 16 else 0)
            s += 1
        y0 += row_h + (gap if k % 2 else 0)
    raw = b''.join(b'\x00' + bytes(r) for r in img)
    chunk = lambda t, d: struct.pack('>I', len(d)) + t + d + struct.pack('>I', zlib.crc32(t + d) & 0xffffffff)
    with open(path, 'wb') as fh:
        fh.write(b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', width, h, 8, 0, 0, 0, 0))
                 + chunk(b'IDAT', zlib.compress(raw, 9)) + chunk(b'IEND', b''))


def main():
    args = sys.argv[1:]
    d = args.pop(0)
    out_png = None; wavs = []; segs = []
    while args:
        a = args.pop(0)
        if a == '--png':
            out_png = args.pop(0)
        elif a == '--wav':
            wavs.append(args.pop(0).split(':'))
        else:
            segs.append(a.split(':'))
    A, a, rate = mono(os.path.join(d, 'stock.wav'))
    B, b, _ = mono(os.path.join(d, 'custom.wav'))
    report, rows, aligned = {}, [], {}
    for seg in segs:
        name, t0, t1 = seg[0], int(seg[1]), int(seg[2])
        ref = int(seg[3]) if len(seg) > 3 else t0 + 1200
        s0, n = int(ref * rate / 1000), int(0.1 * rate)
        x = a[s0:s0 + n]
        lag = max(range(-480, 481), key=lambda L: corr(x, b[s0 + L:s0 + L + n]))
        f0, f1 = int(t0 * rate / 1000), int(t1 * rate / 1000)
        rep = fc.audio_diff(A[f0 * 4:f1 * 4], B[(f0 + lag) * 4:(f1 + lag) * 4], rate)
        for w in rep.get('windows', []):
            w['at_ms'] += t0
            w['into_segment_ms'] = w['at_ms'] - t0
        if rep.get('first_difference_ms') is not None:
            rep['first_difference_ms'] += t0
        rep.update(segment_ms=[t0, t1], lag_samples=lag, lag_corr=round(corr(x, b[s0 + lag:s0 + lag + n]), 4))
        report[name] = rep
        aligned[name] = (a[f0:f1], b[f0 + lag:f1 + lag])
        rows += [(a[f0:f1], rate), (b[f0 + lag:f1 + lag], rate)]
        print('%s [%d, %d) ms, custom shifted %+d samples (corr %.4f): %s' % (
            name, t0, t1, lag, rep['lag_corr'],
            'identical' if rep['identical'] else '%d windows of 100 ms differ' % rep['windows_differing']))
        for w in rep.get('windows', []):
            print('   +%5d ms  rms stock %6.1f  custom %6.1f  diff %6.1f' % (
                w['into_segment_ms'], w['rms_stock'], w['rms_custom'], w['rms_difference']))
    json.dump(report, open(os.path.join(d, 'segments.json'), 'w'), indent=1)
    if out_png:
        png(out_png, rows)
    for prefix, name, fr, to in wavs:
        sa, sb = aligned[name]
        i0, i1 = int(int(fr) * rate / 1000), int(int(to) * rate / 1000)
        for side, v in (('stock', sa), ('custom', sb)):
            with wave.open('%s-%s.wav' % (prefix, side), 'wb') as w:
                w.setnchannels(1); w.setsampwidth(2); w.setframerate(rate)
                w.writeframes(struct.pack('<%dh' % len(v[i0:i1]), *v[i0:i1]))


if __name__ == '__main__':
    main()
