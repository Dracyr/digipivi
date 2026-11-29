#!/usr/bin/env python3
"""Each mod's share of the main CPU, in core cycles, over a key script's snap segments.

    DNOS=1.44 ref/digiemumac/.venv/bin/python tools/loadprobe.py FOLDER SCRIPT [--json FILE]

Runs SCRIPT with digiemu's cycle clock (emu/cftiming.py: the MCF5441x manual's
instruction timings at 250 MHz, zero-wait memory), counts every block executed in
each mod's .run (core and ours, placed in link order from the .elemod files beside
the build), and charges each block the clock's static and stall cost. Prints per
segment and mod: cycles and their share of the segment's core cycles (250 MHz x
its emulated time), and the firmware's busy share. Branch resolution is charged by
the clock to the next block, which may be the firmware's: our share leans low by
that, a few cycles a call. --json FILE: the same figures.
"""
import json, os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import snapcompare as sc
import keyscript
from livecheck import symbols
from emu.session import run_script
from unicorn import UC_HOOK_BLOCK
import glob

MODS = ('core-4.0-pv1-os1.44', 'pvbase', 'pveuclid', 'pvperform', 'pvpunch', 'pvturing', 'seq-events')   # link order (build-release.sh)


def ranges(out, run):
    """[(name, lo, hi)] of each mod's .run from run (__run_start), placed as the linker does: in
    order, aligned."""
    at, r = run, []
    for n in MODS:
        f = glob.glob(os.path.join(out, n + '*.elemod'))
        if not f:
            continue
        m = json.load(open(sorted(f)[-1]))
        run = m['sections'].get('.run', {})
        a = run.get('align', 4)
        at = (at + a - 1) // a * a
        r.append((m['id'], at, at + run.get('len', 0)))
        at += run.get('len', 0)
    return r


if __name__ == '__main__':
    jpath = None
    if '--json' in sys.argv:
        i = sys.argv.index('--json')
        jpath = sys.argv[i + 1]
        del sys.argv[i:i + 2]
    folder, script = sys.argv[1:3]
    sym = symbols(folder)
    RUN = sym['__run_start']
    mods = ranges(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'out'), RUN)
    for name, lo, _ in mods:                       # the placement must agree with the link
        first = min((v for k, v in sym.items() if k.startswith(name + ':') and RUN <= v < sym['__bss_start']),
                    default=lo)
        assert name == 'core' or first == lo, (name, hex(first), hex(lo))
    s = sc.session(folder, timing={'accel': 'max'})
    clk = s.clock
    counts = {}

    def block(uc, addr, size, ud):
        counts[addr] = counts.get(addr, 0) + 1
    s.m.uc.hook_add(UC_HOOK_BLOCK, block, begin=RUN, end=mods[-1][2])
    seg = []                                        # (label, ms, cycles, idle, {addr: n})

    def mark(label):
        seg.append((label, s.ms, clk.cycles, clk.idle_cycles, dict(counts)))
    def steps_fn(s_, steps):                       # run_script, with the clock read at each snap
        marks, part = [], []
        for st in steps:
            part.append(st)
            if st[0] == 'snap':
                marks += run_script(s_, part)
                mark(st[1])
                part = []
        return marks + (run_script(s_, part) if part else [])
    mark('start')
    keyscript.run(s, sym, open(script).read(), steps_fn=steps_fn)
    mark('end')
    s.close()
    rows = []
    for (_, ms0, c0, i0, n0), (label, ms1, c1, i1, n1) in zip(seg, seg[1:]):
        avail = clk.fsys * (ms1 - ms0) / 1000.0
        per = {}
        for addr, n in n1.items():
            k = n - n0.get(addr, 0)
            b = clk.blocks.get(addr)
            if not k or b is None:
                continue
            name = next(nm for nm, lo, hi in mods if lo <= addr < hi)
            per[name] = per.get(name, 0) + k * (b.static + b.stalls)
        busy = (c1 - c0) - (i1 - i0)
        rows.append({'segment': label, 'ms': round(ms1 - ms0, 1), 'firmware_busy': round(busy / avail, 4),
                     'mods': {n: {'cycles': c, 'share': round(c / avail, 5)} for n, c in per.items()}})
        print('%-14s %6.0f ms  busy %4.1f%%  %s' % (label, ms1 - ms0, 100 * busy / avail, '  '.join(
            '%s %.2f%%' % (n, 100 * c / avail) for n, c in sorted(per.items()))))
    if jpath:
        json.dump({'build': os.path.basename(os.path.normpath(folder)), 'fsys_hz': clk.fsys, 'script': script,
                   'segments': rows}, open(jpath, 'w'), indent=1)
