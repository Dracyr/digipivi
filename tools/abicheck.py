#!/usr/bin/env python3
"""Every call of the mods' patch sites keeps what the firmware around it relies on.

    DNOS=1.44 ref/digiemumac/.venv/bin/python tools/abicheck.py FOLDER SCRIPT...

Runs each SCRIPT (a fresh session each) and, at each firmware site the mods patch (the .elemod files' `sites`: a jsr
over stock instructions), records D0-D7, A0-A6, SP, SR and the caller's 64 bytes above SP;
at the site's return it checks that only the site's own registers changed (SITES: what the
stock instructions write, or the free registers the stub's comment names, or a C call's
scratch), the condition codes aside (the next instruction sets them at every site, checked
2026-10-06 and 2026-10-07), that SP moved as the stock instructions move it (SP_DELTA: a
pop or a push; 0 elsewhere), that SR's system byte (S, the interrupt mask) and the caller's
stack (above both SPs) are as they were, and reports the deepest stack each site used (vs
tools/stackcheck.py's bound). Exit 1 on any difference or a site never called.
"""
import glob, json, os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import snapcompare as sc
import keyscript
from livecheck import symbols
from unicorn import UC_HOOK_CODE, UC_HOOK_BLOCK
import unicorn.m68k_const as K

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')
# site target -> registers it may change (seq-events' seq.s, core-dn1's leds.s and block.s, ours;
# a C call: d0-d1/a0-a1)
C_CALL = {'d0', 'd1', 'a0', 'a1'}
SITES = {'sq_site_sread': {'d3', 'd4'},          # over move.l 96(sp),d4; move.l 108(sp),d3
         'sq_site_mread': {'d2', 'd4'},          # over move.l 96(sp),d4; move.l 108(sp),d2
         'sq_site_gate': {'d0', 'd1'},           # over move.w (a3,d0.l*2),d0; and.l d0,d1
         'sq_site_word': {'d2'},                 # over add.l d3,d2; move.w (a3,d2.l*2),d2
         'sq_site_mgate': {'d0', 'd1'},          # over move.w (a2,d0.l*2),d0; and.l d0,d1
         'sq_site_mword': {'d0'},                # over add.l d2,d0; move.w (a2,d0.l*2),d0
         'sq_site_scond': {'d0'},                # over lea 16(sp),sp; tst.l d0 (d0 dead after)
         'sq_site_mcond': {'d0'},
         'sq_site_sprob': {'d1'},                # over mvs.b 968(a0),d1; move.l d1,-(sp)
         'sq_site_mprob': {'d0'},                # over mvs.b 968(a0),d0; move.l d0,-(sp)
         'sq_site_notes': {'d0', 'd1', 'a0', 'a1'},   # over lea (a3,d0.l),a1; clr.l d0; d1, a0 free
         'sq_site_mnotes': {'d0', 'd1', 'a0', 'a1', 'a4'},  # over lea (a2,d0.l),a4; clr.l d0; d1, a0, a1 free
         'sq_site_svel': {'d0', 'd1'},           # over move.l 48(sp),d0; moveq #1,d1
         'sq_site_mvel': {'d0', 'd1'},           # over move.l 52(sp),d1; move.l a3,d0
         'sq_site_slocks': {'d0'},               # over move.l #1500,d0
         'core_key_leds': C_CALL,                # core-dn1's, over jsr VIEWLEDS (a tail jump to it)
         'core_render_params': C_CALL,           # core-dn1's, over jsr CONTROLLERS (a tail jump to it)
         'euc_led_trig': C_CALL}                 # over jsr stepFlag
SP_DELTA = {'sq_site_scond': 16, 'sq_site_mcond': 16,     # lea 16(sp),sp
            'sq_site_sprob': -4, 'sq_site_mprob': -4}     # move.l dN,-(sp)
REGS = ['d%d' % i for i in range(8)] + ['a%d' % i for i in range(7)]
RID = {r: getattr(K, 'UC_M68K_REG_' + r.upper()) for r in REGS}
CALLER = 64


def sites():
    ver = json.load(open(os.path.join(ROOT, 'mods', 'dulcarnon', 'mod.json')))['version']
    out = []
    files = glob.glob(os.path.join(ROOT, 'out', 'pv*-%s.elemod' % ver)) + \
        glob.glob(os.path.join(ROOT, 'out', 'dulcarnon-%s.elemod' % ver)) + \
        glob.glob(os.path.join(ROOT, 'out', 'seq-events-*-os1.44.elemod'))
    for f in files + sorted(glob.glob(os.path.join(ROOT, 'out', 'core-*-os1.44.elemod')))[-1:]:  # the newest: the build's
        for st in json.load(open(f))['sites']:
            if f not in files and not st.get('relocs'):
                continue                # core's patches with no call
            tgt = st['relocs'][0][2].split(':', 1)[1]
            if f not in files and tgt not in SITES:
                continue                # core's other sites: elekloader's to check
            if tgt not in SITES:
                sys.exit('%s: a site with no rule in SITES (tools/abicheck.py)' % tgt)
            out.append((int(st['addr'], 16), st['len'], tgt))
    return out


if __name__ == '__main__':
    folder, scripts = sys.argv[1], sys.argv[2:]
    sym = symbols(folder)
    open_ = {}                      # (site, sp at the jsr) -> [site, regs, sr, caller bytes, min sp, caller at]
    calls, bad, deep = {}, [], {}
    active = []

    def enter(site):
        def f(uc_, addr, size, ud):
            sp = uc_.reg_read(K.UC_M68K_REG_A7)
            regs = {r: uc_.reg_read(RID[r]) for r in REGS}
            above = sp + max(0, SP_DELTA.get(site, 0))      # the caller's: above both SPs
            rec = [site, regs, uc_.reg_read(K.UC_M68K_REG_SR), bytes(uc_.mem_read(above, CALLER)), sp, above]
            open_[(site, sp)] = rec
            active.append(rec)
        return f

    def leave(site):
        def f(uc_, addr, size, ud):
            sp = uc_.reg_read(K.UC_M68K_REG_A7)
            rec = open_.pop((site, sp - SP_DELTA.get(site, 0)), None)
            if rec is None:
                return
            active.remove(rec)
            _, regs, sr, caller, low, above = rec
            calls[site] = calls.get(site, 0) + 1
            deep[site] = max(deep.get(site, 0), sp - SP_DELTA.get(site, 0) - low)
            if len(bad) < 20:
                for r in REGS:
                    v = uc_.reg_read(RID[r])
                    if r not in SITES[site] and v != regs[r]:
                        bad.append('%s: %s %08x -> %08x' % (site, r, regs[r], v))
                nsr = uc_.reg_read(K.UC_M68K_REG_SR)
                if (nsr ^ sr) & 0xff00:
                    bad.append('%s: SR %04x -> %04x' % (site, sr, nsr))
                if bytes(uc_.mem_read(above, CALLER)) != caller:
                    bad.append('%s: the caller\'s stack changed above %08x' % (site, above))
        return f

    def low(uc_, addr, size, ud):   # the deepest sp inside any open site (ours and what it calls)
        if active:
            sp = uc_.reg_read(K.UC_M68K_REG_A7)
            for rec in active:
                if sp < rec[4]:
                    rec[4] = sp
    for script in scripts:
        s = sc.session(folder)
        uc = s.m.uc
        open_.clear()
        del active[:]
        for addr, ln, tgt in sites():
            uc.hook_add(UC_HOOK_CODE, enter(tgt), begin=addr, end=addr)
            uc.hook_add(UC_HOOK_CODE, leave(tgt), begin=addr + ln, end=addr + ln)
        uc.hook_add(UC_HOOK_BLOCK, low, begin=sym['__run_start'], end=sym['__bss_start'])
        keyscript.run(s, sym, open(script).read())
        s.close()
    for addr, ln, tgt in sites():
        n = calls.get(tgt, 0)
        print('%-14s %6d calls, deepest stack %4d bytes' % (tgt, n, deep.get(tgt, 0)))
        if not n:
            bad.append('%s: never called' % tgt)
    for b in bad:
        print('  ' + b)
    print('%s: %d sites, %d calls' % ('FAILED' if bad else 'OK', len(SITES), sum(calls.values())))
    sys.exit(1 if bad else 0)
