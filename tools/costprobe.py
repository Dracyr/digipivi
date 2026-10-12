#!/usr/bin/env python3
"""Per-call cost of the mod's entry points, in executed code bytes (the mod's own code).

    DNOS=1.44 ref/digiemumac/.venv/bin/python tools/costprobe.py FOLDER SCRIPT [FN ...]

FN: symbols from the .syx.map.json (default: the --ceil file's, else pv_gate tur_tick
euc_tick seqp_enc).
A call runs from its entry to the first block of the mod's code seen with
the stack above the entry's (its return). Bytes of the blocks between,
callees in the mod included (firmware callees, e.g. a draw's text, are not),
interrupts not (code run at another interrupt mask than the entry's).
Prints per snap segment and FN: calls, mean and max bytes, and the rhythm
rebuilds (writes to euc_builds, if the build has it). --png DIR:
every snap as a panel PNG. --ceil FILE: lines `FN BYTES`; exit 1 when an
FN's max over the run is above its ceiling.
"""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import snapcompare as sc
import keyscript
from livecheck import symbols
from emu import fwcompare as fc, panel
from emu.session import run_script
from unicorn import UC_HOOK_BLOCK, UC_HOOK_CODE, UC_HOOK_MEM_WRITE
from unicorn.m68k_const import UC_M68K_REG_A7, UC_M68K_REG_SR

if __name__ == '__main__':
    png = ceil = None
    if '--png' in sys.argv:
        i = sys.argv.index('--png')
        png = sys.argv[i + 1]
        del sys.argv[i:i + 2]
    if '--ceil' in sys.argv:
        i = sys.argv.index('--ceil')
        ceil = {}
        for line in open(sys.argv[i + 1]):
            f = line.split('#')[0].split()
            if f:
                ceil[f[0]] = int(f[1])
        del sys.argv[i:i + 2]
    folder, script = sys.argv[1:3]
    names = sys.argv[3:] or (list(ceil) if ceil else ['sq_on_trig', 'tur_tick', 'euc_tick', 'seqp_enc'])
    sym = symbols(folder)
    lo, hi = sym['__run_start'], sym['__bss_end']
    s = sc.session(folder)
    uc = s.m.uc
    open_ = []                          # [name, entry sp, bytes, interrupt level]
    calls = []                          # (ms, name, bytes)
    builds = []                         # ms of each rhythm rebuild

    def level(uc_):
        return uc_.reg_read(UC_M68K_REG_SR) >> 8 & 7

    def entry(name):
        def f(uc_, addr, size, ud):
            open_.append([name, uc_.reg_read(UC_M68K_REG_A7), 0, level(uc_)])
        return f

    # An interrupt (the audio block's, a step fire) can run our code on the same stack, below
    # a UI call's: it is not that call's callee. Code runs at the interrupt mask its entry ran
    # at, so a block, or a nested entry's total, counts in the open call only at its level.
    def block(uc_, addr, size, ud):
        sp = uc_.reg_read(UC_M68K_REG_A7)
        while open_ and sp > open_[-1][1]:
            n, _, b, ipl = open_.pop()
            calls.append((s.ms, n, b))
            if open_ and open_[-1][3] == ipl:
                open_[-1][2] += b       # inclusive: a nested entry point counts in its caller
        if open_ and open_[-1][3] == level(uc_):
            open_[-1][2] += size

    for n in names:
        uc.hook_add(UC_HOOK_CODE, entry(n), begin=sym[n], end=sym[n])
    uc.hook_add(UC_HOOK_BLOCK, block, begin=lo, end=hi)
    if 'euc_builds' in sym:
        a = sym['euc_builds']
        uc.hook_add(UC_HOOK_MEM_WRITE, lambda *x: builds.append(s.ms), begin=a, end=a + 3)
    marks = keyscript.run(s, sym, open(script).read())
    if png:
        os.makedirs(png, exist_ok=True)
        for label, ms in marks:
            fb = s.screen_at(ms)
            if fb is not None:
                panel.write_png(fb, os.path.join(png, label + '.png'), 3)
    s.close()
    prev = 0.0
    for label, ms in marks + [('end', float('inf'))]:
        seg = [c for c in calls if prev <= c[0] < ms]
        prev_ms, prev = prev, ms
        row = []
        for n in names:
            b = [c[2] for c in seg if c[1] == n]
            if b:
                row.append('%s %d calls, mean %d, max %d' % (n, len(b), sum(b) // len(b), max(b)))
        nb = sum(1 for b in builds if prev_ms <= b < ms)
        print('%-14s %s; rhythm builds %s' % (label, '; '.join(row) or '-', nb if 'euc_builds' in sym else '?'))
    if ceil:
        over = 0
        for n, c in ceil.items():
            m = max((x[2] for x in calls if x[1] == n), default=None)
            if m is None or m > c:
                over = 1
            print('%-14s max %s of %d%s' % (n, m, c, '' if m is not None and m <= c else '  OVER' if m else '  NOT CALLED'))
        print('%s: %d entry points against their ceilings' % ('OVER' if over else 'OK', len(ceil)))
        sys.exit(over)
