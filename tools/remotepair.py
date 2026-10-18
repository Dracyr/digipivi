#!/usr/bin/env python3
"""Two units, pvremote's whole path: A (a key script) the real one, B the emulator its MIDI
OUT plays.

    DNOS=1.44 ref/digiemumac/.venv/bin/python tools/remotepair.py FOLDER [--png DIR] [SCRIPT]

FOLDER: a settled work folder of an image with pvremote (EMU_SET=remote); both units start
from its snapshot. A runs SCRIPT (tests/remote-pair.keys) with digiemu's MIDI OUT model on
UART9 (emu/midi.py MidiOut: the firmware's driver, ring and DMA as on the unit), keeping what
it sends and when. B starts in MIRROR (pvremote's request word set) and is fed each
panel-remote SysEx A sent, decoded (tools/remote_sysex.py, as the window's
midi.panel_remote on ref/digiemumac's panel-remote branch), at the same emulated time. Then, at each of A's snaps, B's screen just before its next input: the same
as A's below the header while A mirrors; in REMOTE, A's box stays while B moves; after the chord, A as REMOTE
found it. --png: both units' screens, A-LABEL.png and B-LABEL.png.
"""
import os, struct, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import snapcompare as sc
import keyscript
import remote_sysex
from livecheck import symbols
from emu import fwcompare as fc, midi, panel

OFF, MIRROR, REMOTE = range(3)
MIRRORED = ('mirror', 'amp', 'amp-a', 'fltr', 'fltr-2', 'level', 't2')
REMOTE_SNAPS = ('remote-syn1', 'remote-b')
HEADER = 10                             # the stock header's rows: its title and pattern name
                                        # run on timers of their own (B never had the Mod Menu)


def body(buf):
    """-> the pixels lit below the header"""
    return buf and frozenset((x, y) for x, y in panel.lit(buf) if y >= HEADER)


def u32(s, a):
    return struct.unpack('>I', bytes(s.m.uc.mem_read(a, 4)))[0]


def sysexes(chunks):
    """(ms, bytes) as the driver sent them -> (ms, one SysEx), the ms its last byte left at"""
    out, cur = [], None
    for ms, data in chunks:
        for b in data:
            if b == 0xF0:
                cur = bytearray([b])
            elif cur is not None:
                cur.append(b)
                if b == 0xF7:
                    out.append((ms, bytes(cur)))
                    cur = None
    return out


def unit_a(folder, sym, script):
    s = sc.session(folder)
    sent = []
    mo = midi.MidiOut(lambda data: sent.append((s.ms, bytes(data))))
    mo.install(s.m)
    mo.attach(s.m, s.ips)
    s.sources = tuple(s.sources) + (mo,)
    mode_at, seen = sym['pvremote:mode'], {'remote': False}

    def untaken(what):
        """REMOTE, or asked for (taken at this input's header), swallows it; after the
        chord, its keys go up unseen."""
        mode = u32(s, mode_at)
        asked = u32(s, sym['pvremote:want']) & 15 == REMOTE and mode != OFF
        seen['remote'] |= mode == REMOTE
        return mode == REMOTE or asked or (seen['remote'] and what in ('release 1', 'release 15', 'release 16'))
    s.untaken = untaken
    t0 = s.ms
    r = fc.Run(s, keyscript.run(s, sym, open(script).read()))
    end = s.ms
    s.close()
    return r, t0, end, sysexes(sent)


def unit_b(folder, sym, t0, end, feeds, marks):
    s = sc.session(folder)
    keyscript.masked_feeds(s)
    s.m.uc.mem_write(sym['pvremote:want'], struct.pack('>I', 1 << 4 | MIRROR))
    shift = s.ms - t0
    fed = []
    for ms, msg in feeds:
        s.run_ms(max(0, ms + shift - s.ms))
        raw = remote_sysex.decode(msg) if remote_sysex.is_remote(msg) else None
        if raw:
            fed.append(s.ms)
            s._feed(raw, 'remote %s' % raw.hex())
    s.run_ms(max(0, end + shift - s.ms) + 300)
    screens = {}
    for label, ms in marks:
        # A's session time moves a chunk at a time: an input sent just after a snap carries
        # the snap's time, so B's screen for it is the one before the first input at or after
        nxt = next((f for f in fed if f >= ms + shift), s.ms)
        screens[label] = s.screen_at(nxt - 1)
    s.close()
    return screens, len(fed)


def main():
    args = sys.argv[1:]
    png = None
    if '--png' in args:
        i = args.index('--png')
        png = args[i + 1]
        del args[i:i + 2]
    folder = args[0]
    script = args[1] if len(args) > 1 else 'tests/remote-pair.keys'
    sym = symbols(folder)
    a, t0, end, feeds = unit_a(folder, sym, script)
    b, nfed = unit_b(folder, sym, t0, end, feeds, a.marks)
    if png:
        os.makedirs(png, exist_ok=True)
        for label, _ in a.marks:
            for unit, screens in (('A', a.screens), ('B', b)):
                if screens.get(label):
                    panel.write_png(screens[label], os.path.join(png, '%s-%s.png' % (unit, label)), 3)
    fails = []
    a_body = {label: body(buf) for label, buf in a.screens.items()}
    b_body = {label: body(buf) for label, buf in b.items()}
    for label in MIRRORED:
        if a_body.get(label) != b_body.get(label):
            fails.append('%s: B differs from A' % label)
    if len({a_body.get(label) for label in REMOTE_SNAPS}) != 1:
        fails.append('REMOTE: A\'s screen moved')
    if len({b_body.get(label) for label in ('t2',) + REMOTE_SNAPS}) != 3:
        fails.append('REMOTE: B did not follow SYN1 and B turned')
    if a_body.get('back') != a_body.get('t2'):
        fails.append('back: A is not as REMOTE found it')
    print('A sent %d panel-remote SysEx; B was fed %d' % (len(feeds), nfed))
    for f in fails:
        print('FAIL', f)
    print('ok' if not fails else '%d failure(s)' % len(fails))
    sys.exit(1 if fails else 0)


if __name__ == '__main__':
    main()
