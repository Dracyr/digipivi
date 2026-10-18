#!/usr/bin/env python3
"""pvremote in the emulator: the SysEx it sends against the panel bytes digiemu fed, mode by mode.

    DNOS=1.44 ref/digiemumac/.venv/bin/python tools/remotecheck.py FOLDER [--png DIR] [SCRIPT]

FOLDER: a settled fwcheck work folder of an image with pvremote (scripts/emu-boot.sh);
SCRIPT: tests/remote.keys (default). Records every panel message fed (Session._feed) with the
mode pvremote held as it was fed, and every SysEx the firmware's MIDI OUT driver is given
(DN_MIDI_SEND's entry). Then: nothing is sent while OFF; the SysEx, decoded
(tools/remote_sysex.py), are the messages fed from the first MIRROR one on until the chord
(turns summed alike on both sides), then the chord's keys going up; pvremote lost none.
"""
import os, struct, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import snapcompare as sc
import keyscript
import remote_sysex
from livecheck import symbols
from emu import fwcompare as fc, panel
from unicorn import UC_HOOK_CODE
from unicorn.m68k_const import UC_M68K_REG_A7

MIDI_SEND = 0x40002a3a                  # src/dn1_144.h DN_MIDI_SEND
OFF, MIRROR, REMOTE = range(3)
CHORD_UP = bytes([0x20, 0, 0x25, 0])   # MIDI, BANK up (src/remote.h): the chord's groups


def u32(s, a):
    return struct.unpack('>I', bytes(s.m.uc.mem_read(a, 4)))[0]


def messages(data):
    return [bytes(data[i:i + 2]) for i in range(0, len(data), 2)]


def normal(msgs):
    """Turns summed per encoder between buttons, in first-moved order (as rm_drain sends them)."""
    out, sums = [], {}

    def flush():
        out.extend(bytes([h, (v + 256) % 256]) for h, v in sums.items())
        sums.clear()
    for m in msgs:
        if m[0] >> 4 == 2:
            flush()
            out.append(m)
        else:
            sums[m[0]] = sums.get(m[0], 0) + (m[1] - 256 if m[1] > 127 else m[1])
    flush()
    return out


def main():
    args = sys.argv[1:]
    png = None
    if '--png' in args:
        i = args.index('--png')
        png = args[i + 1]
        del args[i:i + 2]
    folder = args[0]
    script = args[1] if len(args) > 1 else 'tests/remote.keys'
    sym = symbols(folder)
    mode_at = sym['pvremote:mode']
    ses = sc.session(folder)
    fed, sent = [], []
    feed = ses._feed

    def recording_feed(data, what):
        mode = u32(ses, mode_at)
        r = feed(data, what)
        fed.extend((mode, m) for m in messages(data))
        return r
    ses._feed = recording_feed          # innermost: keyscript's masked feeds wrap it
    seen = {'remote': False}

    def untaken(what):
        """REMOTE swallows every key and turn; after it, the chord's keys go up unseen."""
        mode = u32(ses, mode_at)
        seen['remote'] |= mode == REMOTE
        return mode == REMOTE or (seen['remote'] and what in ('release 2', 'release 5'))
    ses.untaken = untaken

    def on_send(uc, addr, size, ud):
        sp = uc.reg_read(UC_M68K_REG_A7)
        n, buf = struct.unpack('>iI', bytes(uc.mem_read(sp + 4, 8)))
        data = bytes(uc.mem_read(buf, n))
        if remote_sysex.is_remote(data):
            sent.append(data)
    ses.m.uc.hook_add(UC_HOOK_CODE, on_send, begin=MIDI_SEND, end=MIDI_SEND)

    r = fc.Run(ses, keyscript.run(ses, sym, open(script).read()))
    lost = u32(ses, sym['pvremote:rm_lost'])
    final = u32(ses, mode_at)
    ses.close()
    if png:
        os.makedirs(png, exist_ok=True)
        for label, _ in r.marks:
            if r.screens.get(label):
                panel.write_png(r.screens[label], os.path.join(png, label + '.png'), 3)

    fails = []
    # The mode is read as a message is fed, before the interrupt takes it; a pick (YES's press)
    # takes effect at the next message's header: YES going up. So what is sent runs from the
    # message before the first fed out of OFF to the chord's first key, then the chord going up.
    on = [i for i, (m, _) in enumerate(fed) if m != OFF]
    got = [m for s in sent for m in messages(remote_sysex.decode(s))]
    if not on:
        fails.append('pvremote never left OFF')
    else:
        start, end = on[0] - 1, on[-1]   # the chord's last key is not sent
        if fed[start][1] != bytes([0x23, 0]):
            fails.append('the message before MIRROR is %s, not YES going up' % fed[start][1].hex())
        want = normal([m for _, m in fed[start:end]] + messages(CHORD_UP))
        if normal(got) != want:
            fails.append('sent %s\n  want %s' % ([m.hex() for m in normal(got)], [m.hex() for m in want]))
    if lost:
        fails.append('%d messages lost' % lost)
    if final != OFF:
        fails.append('ends in mode %d, not OFF' % final)
    print('fed %d messages, %d of them out of OFF; %d SysEx, %d messages' %
          (len(fed), sum(m != OFF for m, _ in fed), len(sent), len(got)))
    for f in fails:
        print('FAIL', f)
    print('ok' if not fails else '%d failure(s)' % len(fails))
    sys.exit(1 if fails else 0)


if __name__ == '__main__':
    main()
