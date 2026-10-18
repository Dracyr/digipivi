#!/usr/bin/env python3
"""Host tests of the remote (src/remote.c, pvremote): what reaches the stock parser and what
leaves as SysEx, in each mode.

    python3 tools/test_remote.py

Drives remote.c as the panel link's interrupt does (rm_rx a byte at a time), with a stock
parser that records what it is given, and decodes each drain with tools/remote_sysex.py.
Also cross-compiles remote.c for the ColdFire ($ELEKLOADER_CROSS) and prints its size.
"""
import ctypes, os, subprocess, sys, tempfile

here = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, here)
import remote_sysex  # noqa: E402

SRC = os.path.join(here, '..', 'src', 'remote.c')
OFF, MIRROR, REMOTE = range(3)
STOCK = ctypes.CFUNCTYPE(None, ctypes.c_int)
FUNC, UP, DOWN = (0, 2), (3, 5), (4, 4)  # [group, bit] (src/remote.h)

fails = []


def check(name, got, want):
    if got != want:
        fails.append(name)
        print('FAIL %s:\n  got  %s\n  want %s' % (name, got, want))
    else:
        print('ok   %s' % name)


class Remote:
    def __init__(self):
        out = os.path.join(tempfile.mkdtemp(), 'remote.so')
        subprocess.check_call([os.environ.get('CC', 'cc'), '-O2', '-Wall', '-Wextra', '-Werror', '-shared', '-fPIC',
                               '-o', out, SRC])
        self.g = g = ctypes.CDLL(out)
        for f, a, r in (('rm_init', [STOCK], None), ('rm_want', [ctypes.c_int], None), ('rm_mode', [], ctypes.c_int),
                        ('rm_rx', [ctypes.c_int], None), ('rm_sync', [ctypes.c_int], None),
                        ('rm_drain', [ctypes.c_char_p], ctypes.c_int)):
            getattr(g, f).argtypes = a
            getattr(g, f).restype = r
        self.cb = STOCK(lambda b: self.stock.append(b))  # kept: ctypes frees an unreferenced callback
        self.reset()

    def reset(self):
        self.stock = []
        self.g.rm_init(self.cb)

    def rx(self, data):
        for b in data:
            self.g.rm_rx(b)

    def drain(self):
        buf = ctypes.create_string_buffer(512)
        n = self.g.rm_drain(buf)
        return remote_sysex.decode(buf.raw[:n]) if n else None

    def take(self):
        s, self.stock = self.stock, []
        return bytes(s)

    def lost(self):
        return ctypes.c_uint.in_dll(self.g, 'rm_lost').value


def btn(group, mask):
    return bytes([0x20 | group, mask])


def enc(ch, delta):
    return bytes([0x30 | ch, delta & 0xff])


def press(*keys):
    """Each key's group's mask with every listed key of it down."""
    groups = {}
    for g, b in keys:
        groups[g] = groups.get(g, 0) | 1 << b
    return b''.join(btn(g, m) for g, m in sorted(groups.items()))


def modes(r):
    r.reset()
    data = btn(1, 0x10) + enc(2, 1) + bytes([0x50, 1, 2]) + bytes([0x70] + list(range(9))) + btn(1, 0)
    r.rx(data)
    check('OFF: every byte to the stock parser', r.take(), data)
    check('OFF: nothing to send', r.drain(), None)

    r.reset()
    r.g.rm_want(MIRROR)
    r.rx(data)
    check('MIRROR: every byte to the stock parser', r.take(), data)
    check('MIRROR: the input messages sent, tags 5 and 7 not', r.drain(), btn(1, 0x10) + enc(2, 1) + btn(1, 0))
    check('MIRROR: a drain empties the queue', r.drain(), None)

    r.reset()
    r.rx(btn(1, 0x10))                  # held when REMOTE is picked
    r.take()
    r.g.rm_want(REMOTE)
    r.rx(data[2:])
    check('REMOTE: the held key goes up for the stock parser, then only tags 5 and 7',
          r.take(), btn(1, 0) + data[4:-2])
    check('REMOTE: the input messages sent', r.drain(), enc(2, 1) + btn(1, 0))
    check('REMOTE: the mode', r.g.rm_mode(), REMOTE)


def chord(r):
    r.reset()
    r.g.rm_want(REMOTE)
    r.rx(press((2, 0)))                 # a trig key held through the chord
    r.rx(press(FUNC) + press(FUNC, UP)[2:] + press(DOWN))
    check('chord: the other held key down for the stock parser', r.take(), btn(2, 1))
    sent = r.drain()
    want = (press((2, 0)) + press(FUNC) + btn(3, 1 << 5) + btn(4, 1 << 4) +
            btn(0, 0) + btn(3, 0) + btn(4, 0))
    check('chord: the emulator hears it, then its keys go up', sent, want)
    check('chord: OFF', r.g.rm_mode(), OFF)
    r.rx(btn(0, 0) + btn(3, 0) + btn(4, 0))
    check('chord: its releases to the stock parser', r.take(), btn(0, 0) + btn(3, 0) + btn(4, 0))
    check('chord: OFF sends nothing', r.drain(), None)
    r.g.rm_want(REMOTE)                 # the same mode as the last request: still a request
    r.rx(enc(0, 1))
    check('chord: REMOTE picked again', (r.g.rm_mode(), r.take()), (REMOTE, btn(2, 0)))


def coalesce(r):
    r.reset()
    r.g.rm_want(MIRROR)
    r.rx(enc(3, 1) + enc(1, -1) + enc(3, 1) + enc(3, 1) + enc(1, -2))
    check('turns summed per encoder, in first-moved order', r.drain(), enc(3, 3) + enc(1, -3))
    r.rx(enc(3, 1) + btn(5, 1) + enc(3, 1) + bytes([0x40, 5]))
    check('a button sends the turns before it first', r.drain(),
          enc(3, 1) + btn(5, 1) + enc(3, 1) + bytes([0x40, 5]))
    r.rx(enc(0, 60) * 3)
    check('a sum past a byte goes in two', r.drain(), enc(0, 120) + enc(0, 60))


def high_bits(r):
    r.reset()
    r.g.rm_want(MIRROR)
    data = btn(1, 0xff) + btn(2, 0x80) + enc(0, -128) + btn(3, 0x7f) + btn(4, 0x81)
    r.rx(data)
    check('8-in-7: high bits survive, 10 bytes in two groups', r.drain(), data)


def sync(r):
    r.reset()
    r.g.rm_sync(2)                      # installed inside a tag-7 block, 2 bytes to come
    r.g.rm_want(REMOTE)
    r.rx(bytes([0x11, 0x22]) + btn(0, 4))
    check('sync: the block\'s rest passed, the next header framed', r.take(), bytes([0x11, 0x22]))
    check('sync: the next message queued', r.drain(), btn(0, 4))


def overflow(r):
    r.reset()
    r.g.rm_want(MIRROR)
    r.rx(btn(1, 1) * 130)               # 128 fit
    check('overflow: the excess counted', r.lost(), 2)
    check('overflow: the rest sent', r.drain(), btn(1, 1) * 128)


def cross_size():
    cc = os.environ.get('ELEKLOADER_CROSS', 'm68k-linux-gnu-') + 'gcc'
    o = os.path.join(tempfile.mkdtemp(), 'remote.o')
    try:
        subprocess.check_call([cc, '-mcpu=54455', '-Os', '-ffreestanding', '-fno-builtin', '-nostdlib', '-fno-pic',
                               '-fno-pie', '-fomit-frame-pointer', '-Wall', '-Wextra', '-Werror', '-c', '-o', o, SRC])
        sz = subprocess.check_output([cc.replace('gcc', 'size'), o]).decode().splitlines()[1].split()
        und = [ln.split()[1] for ln in subprocess.check_output([cc.replace('gcc', 'nm'), o]).decode().splitlines()
               if ln.split()[:1] == ['U']]
        if und:
            fails.append('remote.c calls outside itself: %s' % und)
        return 'ColdFire: remote.c text %s, bss %s bytes; unresolved: %s' % (sz[0], sz[2], und or 'none')
    except (OSError, subprocess.CalledProcessError) as e:
        return 'ColdFire cross-compile skipped (%s)' % e


def main():
    r = Remote()
    for t in (modes, chord, coalesce, high_bits, sync, overflow):
        t(r)
    print(cross_size())
    print('%d failure(s)' % len(fails))
    sys.exit(1 if fails else 0)


if __name__ == '__main__':
    main()
