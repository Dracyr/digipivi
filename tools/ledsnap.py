#!/usr/bin/env python3
"""Key LEDs per snap on a settled Digitone 1.43 folder: text, JSON and panel PNGs.

    ref/digiemumac/.venv/bin/python tools/ledsnap.py FOLDER SCRIPT OUT [--watch MS]

digiemu's Session has no LED attribute: the firmware's panel-MCU stream lands in
session.ev['uart_out']; emu/panelleds.py seeds the state from the firmware's
RAM shadows and decodes the stream. Per snap this prints the 16 trig keys and
the 4 page LEDs as palette indices (key: '#' red 3, '+' half red 4, 'W' white
20, 'Y' yellow 23, 'G' green 9, '.' dark 2), writes OUT/leds.json (every LED's
palette index per snap) and OUT/<snap>.png (the OLED over the trig keys and
page LEDs, each in its LED's colour). --watch MS also samples the trig keys
every MS during waits and prints each change (OUT/watch.json).
"""
import json, os, struct, sys, zlib
here = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, here)
import snapcompare as sc
import keyscript
from livecheck import symbols
from emu import fwcompare as fc, panel, panelleds

SYM = {3: '#', 4: '+', 20: 'W', 23: 'Y', 9: 'G', 2: '.', 21: 'w', 14: 'B'}
PAGE_LEDS = [45, 44, 43, 42]            # devices/digitone.toml page_leds, page 1 first
TRACK_LEDS = (46, 47, 48, 49)          # T1-T4 in the LED stream (DN_LED_SET ids 47-50)
MIDI_LED = 40                          # the MIDI key (DN_LED_SET id 41)


class Leds:
    def __init__(self, s):
        self.buf = s.ev['uart_out']
        self.st = panelleds.seed(lambda a, n: bytes(s.m.uc.mem_read(a, n)), os.environ.get('DNOS', '1.43'), 'Digitone')
        if self.st is None:
            sys.exit('no LED seed for this firmware')
        del self.buf[:]                 # the seed is the state the stream continues from

    def read(self):
        if self.buf:
            d = bytes(self.buf)
            del self.buf[:]
            self.st.feed(d)
        return [self.st.index(i) for i in range(self.st.leds)]


def keys_text(ix):
    trig = ''.join(SYM.get(ix[i], '?') for i in range(16))
    page = ''.join(SYM.get(ix[i], 'r' if ix[i] == 38 else 'd' if ix[i] == 39 else '?') for i in PAGE_LEDS)
    return '%s %s | %s  pages %s' % (trig[:8], trig[8:], ' '.join('%2s' % ix[i] for i in range(16)), page)


def png_rgb(px, w, h):
    raw = b''.join(b'\0' + bytes(px[y * w * 3:(y + 1) * w * 3]) for y in range(h))
    def chunk(t, d):
        return struct.pack('>I', len(d)) + t + d + struct.pack('>I', zlib.crc32(t + d) & 0xffffffff)
    return (b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 2, 0, 0, 0))
            + chunk(b'IDAT', zlib.compress(raw, 9)) + chunk(b'IEND', b''))


def render(fb, ix, pal, path):
    s, kw, kh, gap = 3, 40, 30, 8
    w = 128 * s + 2 * 16
    h = 64 * s + 16 + 2 * (kh + gap) + 24
    px = bytearray([24, 26, 30] * (w * h))
    def rect(x0, y0, x1, y1, c):
        for y in range(y0, y1):
            row = (y * w) * 3
            for x in range(x0, x1):
                px[row + 3 * x:row + 3 * x + 3] = bytes(c)
    rect(16, 8, 16 + 128 * s, 8 + 64 * s, (0, 0, 0))
    if fb is not None:
        for x, y in panel.lit(fb):
            rect(16 + x * s, 8 + y * s, 16 + (x + 1) * s, 8 + (y + 1) * s, (230, 230, 230))
    def colour(i):
        rgb = pal.get(ix[i]) if ix[i] is not None else None
        if rgb is None or max(rgb) < 3:
            return (60, 64, 72)
        return tuple(min(31, v) * 255 // 31 for v in rgb)
    y0 = 8 + 64 * s + 16
    for i in range(4):                  # page LEDs, small, top right of the keys
        rect(w - 16 - (4 - i) * 22, y0 - 12, w - 16 - (4 - i) * 22 + 16, y0 - 6, colour(PAGE_LEDS[i]))
    for i, led in enumerate((MIDI_LED,) + TRACK_LEDS):   # MIDI, then T1-T4, small, top left
        x = 16 + i * 22 + (6 if i else 0)
        rect(x, y0 - 12, x + 16, y0 - 6, colour(led))
    for k in range(16):
        x = 16 + (k % 8) * (kw + gap)
        y = y0 + (k // 8) * (kh + gap)
        rect(x, y, x + kw, y + kh, colour(k))
    with open(path, 'wb') as fh:
        fh.write(png_rgb(px, w, h))


def main():
    folder, script, out = sys.argv[1:4]
    watch = float(sys.argv[sys.argv.index('--watch') + 1]) if '--watch' in sys.argv else 0
    os.makedirs(out, exist_ok=True)
    s = sc.session(folder)
    sym = symbols(folder)
    L = keyscript.watch(s, sym).leds    # one reader of the LED stream: the awaits' too
    snaps, seen = [], []
    def wait(ms):
        if not watch:
            s.run_ms(ms)
            return
        end = s.ms + ms
        while s.ms < end - 1e-9 and not s.halted:
            s.run_ms(min(watch, end - s.ms))
            ix = L.read()
            if not seen or seen[-1][1] != ix[:16]:
                seen.append((round(s.ms), ix[:16]))
                print('   %7.0f ms  %s' % (s.ms, keys_text(ix).split(' |')[0]))
    def steps(s_, steps_):
        for step in steps_:
            if one(step):
                break
    def one(step):
        kind = step[0]
        if kind == 'wait':
            wait(step[1])
        elif kind == 'tap':
            s.press(s.code(step[1])); wait(step[2]); s.release(s.code(step[1])); wait(step[3])
        elif kind == 'press':
            s.press(s.code(step[1])); wait(step[2])
        elif kind == 'release':
            s.release(s.code(step[1])); wait(step[2])
        elif kind == 'turn':
            s.turn(s.encoder(step[1]), step[2], after_ms=step[3])
        elif kind == 'snap':
            ix = L.read()
            fb = s.frames[-1][1] if s.frames else None
            print('%-16s %7.0f ms  %s' % (step[1], s.ms, keys_text(ix)))
            snaps.append({'snap': step[1], 'ms': round(s.ms), 'leds': ix})
            render(fb, ix, L.st.palette, os.path.join(out, step[1] + '.png'))
        if s.halted:
            print('halted:', s.halted)
            return True
    keyscript.run(s, sym, open(script).read(), steps_fn=steps)
    json.dump({'palette': L.st.palette, 'snaps': snaps}, open(os.path.join(out, 'leds.json'), 'w'))
    if watch:
        json.dump(seen, open(os.path.join(out, 'watch.json'), 'w'))
    s.close()


if __name__ == '__main__':
    main()
