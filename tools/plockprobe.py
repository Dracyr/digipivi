#!/usr/bin/env python3
"""Per snap: track T's Euclid slots in the kit, the pattern's lock columns, and the engine's view.

    DNOS=1.44 ref/digiemumac/.venv/bin/python tools/plockprobe.py FOLDER SCRIPT [TRACK [PNGDIR]]

For leuclid 0.6 (core-dn1 2.2) builds on OS 1.44 (docs/findings/plocks.md). At
each `snap` it prints, for synth track TRACK (1-4, default 1):
  kit:    sound_struct + 0x14 + 2*slot for slots 26, 65, 0 (s16 8.8; the Sound is
          *(Project + 0x250 + 0x60 + 0x328*t + 0x10))
  locks:  every step s whose s16 at pattern_t + 0x1e80 + t*10319 + s*160 + slot*2
          is not -1, for those slots, plus any other locked slot on those steps
  words:  the steps with a stored note (bit 0) or lock trig (bit 1)
  engine: live_tracks[t] koff, the steps it holds locks for, targets, and the
          current mask (the symbol comes from FOLDER's .syx.map.json, or the
          out/ file of the same name)
"""
import glob, json, os, struct, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import snapcompare as sc
from emu import fwcompare as fc, panel
from emu.session import run_script

SLOTS = (26, 65, 0)
# struct live_track on the ColdFire (src/live.h; m68k gcc offsets)
LT_SIZE, LT_MASK, LT_PARITY, LT_KOFF, LT_LOCK, LT_TARGET = 0x28a, 0x19c, 0x1ac, 0x1bc, 0x1c2, 0x282   # 0.8: pitch_cfg has kmask


def symbols(folder):
    syx = glob.glob(os.path.join(folder, '*.syx'))[0]
    for p in (syx + '.map.json', os.path.join(os.path.dirname(__file__), '..', 'out', os.path.basename(syx) + '.map.json')):
        if os.path.exists(p):
            return {k: int(v, 16) for k, v in json.load(open(p)).items() if isinstance(v, str) and v.startswith('0x')}
    return {}


def dump(s, t, sym, label):
    rd = lambda a, n: bytes(s.m.uc.mem_read(a, n))
    u32 = lambda a: struct.unpack('>I', rd(a, 4))[0]
    proj, pat = u32(0x419f0de0), u32(0x4138f214)
    snd = u32(proj + 0x250 + 0x60 + 0x328 * t + 0x10)
    kit = [struct.unpack('>h', rd(snd + 0x14 + 2 * sl, 2))[0] for sl in SLOTS]
    base = pat + 0x1e80 + 10319 * t
    locks, other = {}, {}
    blk = rd(base, 64 * 160)
    for st in range(64):
        for sl in range(80):
            v = struct.unpack('>h', blk[st * 160 + 2 * sl:st * 160 + 2 * sl + 2])[0]
            if v != -1:
                (locks if sl in SLOTS else other).setdefault(st + 1, {})[sl] = v
    words = struct.unpack('>64H', rd(pat + 976 * t, 128))
    trig = [i + 1 for i, w in enumerate(words) if w & 1]
    ltrig = [i + 1 for i, w in enumerate(words) if w & 2]
    print('[%s] T%d kit slots 26/65/0 = %s (whole %s)' % (label, t + 1, kit, [v >> 8 for v in kit]))
    print('   locks on our slots (step: {slot: s16}):', locks or 'none')
    print('   other locks:', {k: v for k, v in list(other.items())[:8]} or 'none')
    print('   note trigs', trig, ' lock trigs', ltrig)
    if 'live_tracks' in sym:
        a = sym['live_tracks'] + LT_SIZE * t
        koff = struct.unpack('>3h', rd(a + LT_KOFF, 6))
        lk = rd(a + LT_LOCK, 192)
        elock = {st + 1: [struct.unpack('b', lk[k * 64 + st:k * 64 + st + 1])[0] for k in range(3)]
                 for st in range(64) if any(lk[k * 64 + st] != 0x80 for k in range(3))}
        par = u32(a + LT_PARITY) & 1
        m = (u32(a + LT_MASK + 8 * par + 4) << 32) | u32(a + LT_MASK + 8 * par)
        print('   engine: koff %s, locks %s, targets %s, mask %s' % (
            list(koff), elock or 'none', list(rd(a + LT_TARGET, 3)), [i + 1 for i in range(64) if m >> i & 1]))


if __name__ == '__main__':
    folder, script = sys.argv[1:3]
    t = int(sys.argv[3]) - 1 if len(sys.argv) > 3 else 0
    png = sys.argv[4] if len(sys.argv) > 4 else None
    sym = symbols(folder)
    s = sc.session(folder)
    if png:
        os.makedirs(png, exist_ok=True)
    for step in fc.parse_script(open(script).read()):
        run_script(s, [step])
        if step[0] == 'snap':
            dump(s, t, sym, step[1])
            fb = s.screen_at(s.ms)
            if png and fb:
                panel.write_png(fb, os.path.join(png, step[1] + '.png'), 3)
    s.close()
