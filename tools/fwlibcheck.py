#!/usr/bin/env python3
"""Call the stock OS 1.44's library routines (src/fwlib144.h) on Unicorn's ColdFire, the stock
image loaded at 0x40000400, and compare each with Python: the second check behind their [V]
(docs/findings/fwlib.md; 1.43's: docs/findings/dn143.md). Needs only the extracted image, no boot:
    ref/digiemumac/.venv/bin/python tools/fwlibcheck.py out/ghidra-img/section_3_MAIN_OS.bin [1.43]
"""
import sys, struct, random, zlib
from unicorn import Uc, UC_ARCH_M68K, UC_MODE_BIG_ENDIAN
from unicorn.m68k_const import *
img = open(sys.argv[1], 'rb').read()
# 1.44, 1.43
ADDRS = {
    '__ashldi3': (0x4013726c, 0x40136ff8),
    '__lshrdi3': (0x4013721c, 0x40136fa8),
    '__ashrdi3': (0x401372bc, 0x40137048),
    'memcpy':    (0x400fbad8, 0x400fb864),
    'memset':    (0x400fbb20, 0x400fb8ac),
    'strcmp':    (0x4013cdb8, 0x4013cb44),
    'strncmp':   (0x4013d270, 0x4013cffc),
    'strchr':    (0x4013cc4c, 0x4013c9d8),
    'memchr':    (0x4013c238, 0x4013bfc4),
    'strncpy':   (0x4013d360, 0x4013d0ec),
    'crc32':     (0x40103b00, 0x4010388c),
}
A = {k: v[1 if sys.argv[2:] == ['1.43'] else 0] for k, v in ADDRS.items()}
uc = Uc(UC_ARCH_M68K, UC_MODE_BIG_ENDIAN); uc.ctl_set_cpu_model(UC_CPU_M68K_CFV4E)
uc.mem_map(0x40000000, 0x400000); uc.mem_write(0x40000400, img)
uc.mem_map(0x50000000, 0x100000)                     # buffers, stack, return
BUF, BUF2, STK, RET = 0x50000000, 0x50040000, 0x500f0000, 0x500ff000
uc.mem_write(RET, b'\x4e\x71')
M = (1 << 64) - 1
def call(fn, *args):
    sp = STK - 4 - 4 * len(args)
    uc.mem_write(sp, struct.pack('>I%dI' % len(args), RET, *[a & 0xffffffff for a in args]))
    uc.reg_write(UC_M68K_REG_A7, sp)
    uc.emu_start(fn, RET, count=10_000_000)
    return uc.reg_read(UC_M68K_REG_D0), uc.reg_read(UC_M68K_REG_D1)
s32 = lambda v: v - (1 << 32) if v >> 31 else v
r = random.Random(7); res = {}
def check(name, ok):
    res.setdefault(name, [0, 0]); res[name][0] += 1; res[name][1] += 0 if ok else 1
vals = [0, 1, M, 1 << 63, 0x0123456789abcdef, 0x80000001] + [r.getrandbits(64) for _ in range(30)]
for a in vals:
    for n in range(64):
        hi, lo = a >> 32, a & 0xffffffff
        d0, d1 = call(A['__ashldi3'], hi, lo, n); check('__ashldi3', (d0 << 32 | d1) == (a << n) & M)
        d0, d1 = call(A['__lshrdi3'], hi, lo, n); check('__lshrdi3', (d0 << 32 | d1) == a >> n)
        sa = a - (1 << 64) if a >> 63 else a
        d0, d1 = call(A['__ashrdi3'], hi, lo, n); check('__ashrdi3', (d0 << 32 | d1) == (sa >> n) & M)
for _ in range(800):
    n = r.randint(0, 200); so, do = r.randint(0, 7), r.randint(0, 7)
    src = bytes(r.getrandbits(8) for _ in range(n)); uc.mem_write(BUF + so, src); uc.mem_write(BUF2, b'\xaa' * 256)
    d0, _ = call(A['memcpy'], BUF2 + do, BUF + so, n)
    check('memcpy', bytes(uc.mem_read(BUF2, 256)) == b'\xaa' * do + src + b'\xaa' * (256 - do - n) and d0 == BUF2 + do)
    c = r.getrandbits(8); uc.mem_write(BUF2, b'\x55' * 256)
    d0, _ = call(A['memset'], BUF2 + do, c, n)
    check('memset', bytes(uc.mem_read(BUF2, 256)) == b'\x55' * do + bytes([c]) * n + b'\x55' * (256 - do - n) and d0 == BUF2 + do)
def cstr(addr, s):
    uc.mem_write(addr, s + b'\0')
alpha = b'abcdefghij'
for _ in range(1500):
    a = bytes(r.choice(alpha) for _ in range(r.randint(0, 20))); b = a[:r.randint(0, len(a))] + bytes(r.choice(alpha) for _ in range(r.randint(0, 5)))
    ao, bo = r.randint(0, 3), r.randint(0, 3)
    cstr(BUF + ao, a); cstr(BUF2 + bo, b)
    want = (a > b) - (a < b)
    d0, _ = call(A['strcmp'], BUF + ao, BUF2 + bo); got = s32(d0); check('strcmp', (got > 0) - (got < 0) == want)
    n = r.randint(0, 25); wa, wb = a[:n], b[:n]
    d0, _ = call(A['strncmp'], BUF + ao, BUF2 + bo, n); got = s32(d0); check('strncmp', (got > 0) - (got < 0) == (wa > wb) - (wa < wb))
    ch = r.choice(alpha + b'xyz')
    d0, _ = call(A['strchr'], BUF + ao, ch); i = a.find(bytes([ch])); check('strchr', d0 == (BUF + ao + i if i >= 0 else 0))
    m = r.randint(0, len(a) + 1); i = (a + b'\0')[:m].find(bytes([ch]))
    d0, _ = call(A['memchr'], BUF + ao, ch, m); check('memchr', d0 == (BUF + ao + i if i >= 0 else 0))
    n = r.randint(0, 30); uc.mem_write(BUF2, b'\xee' * 64)
    call(A['strncpy'], BUF2 + bo, BUF + ao, n)
    want = (a + b'\0' * n)[:n]; check('strncpy', bytes(uc.mem_read(BUF2 + bo, n)) == want)
for _ in range(300):
    data = bytes(r.getrandbits(8) for _ in range(r.randint(0, 300))); uc.mem_write(BUF, data)
    d0, _ = call(A['crc32'], 0, BUF, len(data)); check('crc32', d0 == zlib.crc32(data))
for k, (n, bad) in res.items():
    print('%-10s %6d calls  %s' % (k, n, 'OK' if not bad else '%d MISMATCHES' % bad))
