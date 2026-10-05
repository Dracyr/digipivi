#!/usr/bin/env python3
"""Find code that crashes Unicorn's ARM64 JIT (digiemu on Apple Silicon) in m68k objects.

    PY tools/ucbug.py OBJDUMP FILE.o [...]     (PY: a Python with unicorn; exit 1 if any crashes)

Unicorn 2.1.4 (stock and digiemu's) dies with SIGILL translating a `subx` whose
borrow comes from a `subq`/`sub` on a register it knows is constant within the
translation block (docs/findings/seqpage09.md, "Emulator crash"). Minimal case:
    suba.l %a1,%a1; move.l %a1,%d5; clr.l %d6; subq.l #1,%d5; subx.l %d6,%d4
gcc emits it for `((u64)1 << n) - 1` (the low word a known 0). Real ColdFire
runs it fine. This scans each straight-line run (a translation block ends at a
branch, jump or return) for: a register made constant (clr, moveq, suba/sub
of itself, a move from a constant register), a subq/sub on it, then subx --
and runs each such run, from the block's start to the subx, in Unicorn in a
child process: only those that crash it are reported.
"""
import re, subprocess, sys

ZERO = re.compile(r'(clrl|moveq|subal|subl|eorl)\s+(.*)')


RUN = r'''
import sys
from unicorn import Uc, UC_ARCH_M68K, UC_MODE_BIG_ENDIAN
from unicorn.m68k_const import *
code = bytes.fromhex(sys.argv[1]) + bytes.fromhex('4e71')
uc = Uc(UC_ARCH_M68K, UC_MODE_BIG_ENDIAN); uc.ctl_set_cpu_model(UC_CPU_M68K_CFV4E)
uc.mem_map(0, 0x1000000)
uc.mem_write(0x800000, code)
for i, r in enumerate((UC_M68K_REG_A0, UC_M68K_REG_A1, UC_M68K_REG_A2, UC_M68K_REG_A3, UC_M68K_REG_A4,
                       UC_M68K_REG_A5, UC_M68K_REG_A6)):
    uc.reg_write(r, 0x100000 + 0x10000 * i)
uc.reg_write(UC_M68K_REG_A7, 0x700000)
for i, r in enumerate((UC_M68K_REG_D0, UC_M68K_REG_D1, UC_M68K_REG_D2, UC_M68K_REG_D3, UC_M68K_REG_D4,
                       UC_M68K_REG_D5, UC_M68K_REG_D6, UC_M68K_REG_D7)):
    uc.reg_write(r, 3 + i)
try:
    uc.emu_start(0x800000, 0x800000 + len(code))
except Exception:
    pass                                # a fault in the guest is not the JIT crash
'''


def crashes(code):
    r = subprocess.run([sys.executable, '-c', RUN, code.hex()], capture_output=True)
    return r.returncode < 0 or r.returncode >= 128


def scan(objdump, path):
    out = subprocess.run([objdump, '-d', path], capture_output=True, text=True, check=True).stdout
    hits, const, borrow, func = [], set(), None, '?'
    block = b''
    for line in out.splitlines():
        m = re.match(r'[0-9a-f]+ <(.*)>:', line)
        if m:
            func, const, borrow, block = m.group(1), set(), None, b''
            continue
        m = re.match(r'\s*([0-9a-f]+):\s+((?:[0-9a-f]{4} )+)\s*(\S+)\s*(\S*)', line)
        if not m:
            continue
        addr, hexw, mn, ops = m.groups()
        if re.match(r'(b[a-z]{2,3}[sw]?|bra|bsr|jmp|jsr|rts|rte|trap)', mn) and not mn.startswith(('bset', 'bclr', 'bchg', 'btst')):
            const, borrow, block = set(), None, b''     # the block ends
            continue
        block += bytes.fromhex(hexw.replace(' ', ''))
        regs = ops.split(',')
        dst = regs[-1] if regs else ''
        if mn == 'clrl' or (mn == 'moveq' and regs) or (mn in ('subal', 'subl', 'eorl') and len(regs) == 2 and regs[0] == regs[1]):
            const.add(dst)
        elif mn in ('movel', 'moveal') and len(regs) == 2 and re.fullmatch(r'%[ad]\d', regs[0]):
            (const.add if regs[0] in const else const.discard)(dst)
        elif mn in ('subql', 'subl', 'subil', 'addql', 'addl') and dst in const:
            borrow = dst
            const.discard(dst)
        elif mn.startswith(('subx', 'addx')) and borrow:
            if crashes(block):
                hits.append('%s: %s at %s: %s %s (borrow from constant %s) crashes Unicorn'
                            % (path.split('/')[-1], func, addr, mn, ops, borrow))
            borrow = None
        elif dst in const and re.fullmatch(r'%[ad]\d', dst):
            const.discard(dst)                  # any other write
    return hits


if __name__ == '__main__':
    objdump, paths = sys.argv[1], sys.argv[2:]
    hits = [h for p in paths for h in scan(objdump, p)]
    for h in hits:
        print(h)
    sys.exit(1 if hits else 0)
