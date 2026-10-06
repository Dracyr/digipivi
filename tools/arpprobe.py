#!/usr/bin/env python3
"""Note events of one track over a key script: which notes play, and when.

    DNOS=1.44 ref/digiemumac/.venv/bin/python tools/arpprobe.py FOLDER SCRIPT [TRACK] [--png DIR]

Hooks the step-fire gate's fired test (1.44 0x40094594: the steps that fire)
and the note-event build (0x4009480a: a2 + 0x18 = the event's first note)
for the track, and watches that note byte of every event seen: the
arpeggiator does not build events of its own, it rewrites the note of the
track's event at each of its steps (0x4009e846; 0x4009e780 on a new
cycle). Prints per snap segment the fires (F<step>), the events (n<notes>)
and the arp's notes (a<note>), with their times.
"""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import snapcompare as sc
import keyscript
from livecheck import symbols
from emu import fwcompare as fc, panel
from emu.session import run_script
from unicorn import UC_HOOK_CODE, UC_HOOK_MEM_WRITE
from unicorn.m68k_const import UC_M68K_REG_D1, UC_M68K_REG_D3, UC_M68K_REG_D4, UC_M68K_REG_A2, UC_M68K_REG_PC

PASSED, EVENT = 0x40094594, 0x4009480a    # OS 1.44
ARP_WRITES = (0x4009e846, 0x4009e780)      # the arp's note writes into an event

PNG = None
if '--png' in sys.argv:
    i = sys.argv.index('--png')
    PNG = sys.argv[i + 1]
    del sys.argv[i:i + 2]

if __name__ == '__main__':
    folder, script = sys.argv[1:3]
    track = int(sys.argv[3]) - 1 if len(sys.argv) > 3 else 0
    s = sc.session(folder)
    uc = s.m.uc
    log = []        # (ms, 'fire'/'note'/'arp', step or notes or note)
    events = set()  # the track's events (their addresses)

    def passed(uc_, a, n, u):
        if uc_.reg_read(UC_M68K_REG_D4) & 0xff == track and uc_.reg_read(UC_M68K_REG_D1) & 1:
            log.append((s.ms, 'fire', (uc_.reg_read(UC_M68K_REG_D3) & 0xff) + 1))

    def event(uc_, a, n, u):
        if uc_.reg_read(UC_M68K_REG_D4) & 0xff == track:
            a2 = uc_.reg_read(UC_M68K_REG_A2)
            events.add(a2)
            ev = bytes(uc_.mem_read(a2 + 0x18, 8))     # the note, then chord notes (0 = none)
            extra = [x for x in ev[1:] if x]
            log.append((s.ms, 'note', '%d%s' % (ev[0], '+%s' % extra if extra else '')))

    def write(uc_, access, addr, size, value, u):
        if size == 1 and addr - 0x18 in events and uc_.reg_read(UC_M68K_REG_PC) in ARP_WRITES:
            log.append((s.ms, 'arp', value & 0xff))
    uc.hook_add(UC_HOOK_CODE, passed, begin=PASSED, end=PASSED)
    uc.hook_add(UC_HOOK_CODE, event, begin=EVENT, end=EVENT)
    uc.hook_add(UC_HOOK_MEM_WRITE, write, begin=0x40000000, end=0x48000000)
    sym = symbols(folder)
    marks = keyscript.run(s, sym, open(script).read())
    if PNG:
        os.makedirs(PNG, exist_ok=True)
        for label, ms in marks:
            fb = s.screen_at(ms)
            if fb is not None:
                panel.write_png(fb, os.path.join(PNG, label + '.png'), 3)
    s.close()
    prev = 0
    for label, ms in marks:
        seg = [e for e in log if prev <= e[0] < ms]
        prev = ms
        n = {k: sum(1 for e in seg if e[1] == k) for k in ('fire', 'note', 'arp')}
        print('%-12s %6.0f ms: %d fires, %d note events, %d arp notes %s' % (
            label, ms, n['fire'], n['note'], n['arp'], sorted({e[2] for e in seg if e[1] == 'arp'})))
        print('   ' + ' '.join('%.0f:%s%s' % (e[0], e[1][0].upper() if e[1] == 'fire' else e[1][0], e[2])
                               for e in seg)[:900])
