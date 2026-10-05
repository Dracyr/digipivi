#!/usr/bin/env python3
"""Digitone mk1 OS 1.44: where per-pattern data can live in the saved project (docs/findings/dn1-pattern-storage.md).

    DNOS=1.44 ref/digiemumac/.venv/bin/python tools/storageprobe.py map   FOLDER
    DNOS=1.44 ref/digiemumac/.venv/bin/python tools/storageprobe.py carry FOLDER [--markers] [--out DIR]
    DNOS=1.44 ref/digiemumac/.venv/bin/python tools/storageprobe.py temp  FOLDER

FOLDER is a settled stock 1.44 fwcheck work folder (out/check-*/work/baseline/dn1-*/).

map:   calls the stock pattern and kit converters on a scratch buffer mapped at 0x70000000
       (save: storage filled with 0xa5, then 0x5a; load: a copy of the live mirror, reads
       hooked) and prints the storage bytes the save never writes and the load never reads.
carry: SETTINGS > PROJECT > SAVE PROJECT AS slot 2 (with --markers, a hook after the
       serializer fills every candidate area of every pattern and kit in the slot buffer,
       as a mod would), then LOAD PROJECT slot 2 on the stock OS, then 3 s of PLAY.
       Prints the converter calls, any stock access to the candidate areas of patterns 0-1
       in the mirror (read or write, by PC) and, with --out, saves project_t after the load
       (project.bin), the audio (play.raw) and the screens for comparing two runs.
temp:  saves the project to slot 2 (FUNC+YES needs a saved project), then FUNC+YES with a
       hook after the pattern save (0x400091a0, called from 0x400274fa) that writes a marker
       into the block's PatternSettings tail; zeroes that buffer's tail; FUNC+NO; reports
       whether the block the pattern load (0x40009022) reads back from the card has it.
"""
import hashlib, os, struct, sys
here = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, here)
import snapcompare as sc
from unicorn import UC_HOOK_CODE, UC_HOOK_MEM_READ, UC_HOOK_MEM_WRITE
from unicorn.m68k_const import UC_M68K_REG_A3, UC_M68K_REG_A7, UC_M68K_REG_D0, UC_M68K_REG_PC

PROJECT = 0x419f0de0            # Project* (its +0x10 = project_t, +0x20 = the storage mirror)
STORAGE_SIZE = 2782212          # projectStorage_v14_t
PAT_RAM, PAT_ST = 0x1611d, 0x4800        # pattern_t / patternStorage_v11_t
KIT_RAM, KIT_ST = 0x988, 0xa00           # kit RAM / kitStorage_v11_t
PAT_RAM0, KIT_RAM0 = 0x1c, 0xb08e9c      # in project_t
PAT_ST0, KIT_ST0 = 0x200, 0x240200       # in projectStorage_v14_t
PAT_SAVE, PAT_LOAD = 0x400091a0, 0x40009022     # (storage, pattern_t, 0) / (pattern_t, storage, index)
KIT_SAVE, KIT_LOAD = 0x400095f4, 0x400093d0     # (storage, kit, 0) / (kit, storage)
SERIALIZE, DESERIALIZE = 0x4000eb10, 0x4000e7f4
SLOT_SAVE_RET = 0x400277b8      # after SERIALIZE in the slot / working-copy save; a3 = the buffer

# candidate areas: (offset in the pattern or kit storage block, size)
PAT_CANDS = {'ps_tail': (0x4745, 187), 'lock79': (0x1e84 + 79 * 130 + 2, 128)}
KIT_CANDS = {'kit_tail': (0x90e, 242), **{'kit_hole%d' % i: (0x59e + 0xac * i, 78) for i in range(4)}}

SCR, SCR_SIZE = 0x70000000, 0x400000


def areas():
    """-> [(name, n, offset in projectStorage, size)] for all 128 patterns and kits."""
    out = []
    for n in range(128):
        for k, (o, sz) in PAT_CANDS.items():
            out.append((k, n, PAT_ST0 + PAT_ST * n + o, sz))
        for k, (o, sz) in KIT_CANDS.items():
            out.append((k, n, KIT_ST0 + KIT_ST * n + o, sz))
    return out


def marker(name, n, size):
    return (hashlib.sha256(('%s%d' % (name, n)).encode()).digest() * 16)[:size]


def ranges(xs):
    rs = []
    for x in sorted(xs):
        if rs and rs[-1][1] >= x - 1:
            rs[-1][1] = x
        else:
            rs.append([x, x])
    return ' '.join('%#x-%#x' % tuple(r) if r[0] != r[1] else '%#x' % r[0] for r in rs) or '-'


class Probe:
    def __init__(self, folder):
        self.s = sc.session(folder)
        self.uc = self.s.m.uc
        self.project = self.u32(PROJECT)
        self.ram = self.u32(self.project + 0x10)
        self.mirror = self.u32(self.project + 0x20)

    def rd(self, a, n):
        return bytes(self.uc.mem_read(a, n))

    def u32(self, a):
        return struct.unpack('>I', self.rd(a, 4))[0]

    def call(self, fn, *args):
        """Run a firmware routine (C conventions) to its return on a scratch stack."""
        uc = self.uc
        try:
            uc.mem_map(SCR, SCR_SIZE)
        except Exception:
            pass
        ret = SCR + SCR_SIZE - 0x10
        uc.mem_write(ret, b'\x4e\x71' * 4)
        ctx = uc.context_save()
        sp = SCR + SCR_SIZE - 0x1000
        for a in reversed((ret,) + args):
            sp -= 4
            uc.mem_write(sp, struct.pack('>I', a & 0xffffffff))
        uc.reg_write(UC_M68K_REG_A7, sp + 0)
        uc.emu_start(fn, ret, count=50_000_000)
        r = uc.reg_read(UC_M68K_REG_D0)
        uc.context_restore(ctx)
        return r

    def keys(self, *names, wait=600):
        for k in names:
            self.s.tap(self.s.code(k))
        self.s.run_ms(wait)

    def close(self):
        self.s.close()


def cmd_map(folder):
    p = Probe(folder)
    buf = SCR
    for what, fn, ram, size in (('pattern', PAT_SAVE, p.ram + PAT_RAM0, PAT_ST), ('kit', KIT_SAVE, p.ram + KIT_RAM0, KIT_ST)):
        written = set()
        for fill in (0xa5, 0x5a):
            try:
                p.uc.mem_map(SCR, SCR_SIZE)
            except Exception:
                pass
            p.uc.mem_write(buf, bytes([fill]) * size)
            p.call(fn, buf, ram, 0)
            b = p.rd(buf, size)
            written |= {i for i in range(size) if b[i] != fill}
        print('%s save %#x: storage bytes never written: %s' % (what, fn, ranges(set(range(size)) - written)))
    for what, fn, st, size, ramsize in (('pattern', PAT_LOAD, p.mirror + PAT_ST0, PAT_ST, PAT_RAM),
                                        ('kit', KIT_LOAD, p.mirror + KIT_ST0, KIT_ST, KIT_RAM)):
        p.uc.mem_write(buf, p.rd(st, size))
        read, written = set(), set()
        h = p.uc.hook_add(UC_HOOK_MEM_READ, lambda u, a, ad, sz, v, d: read.update(range(ad - buf, ad - buf + sz)),
                          begin=buf, end=buf + size - 1)
        dst = buf + 0x100000
        for fill in (0xa5, 0x5a):
            p.uc.mem_write(dst, bytes([fill]) * ramsize)
            p.call(fn, dst, buf, 0)
            b = p.rd(dst, ramsize)
            written |= {i for i in range(ramsize) if b[i] != fill}
        p.uc.hook_del(h)
        print('%s load %#x: storage bytes never read: %s' % (what, fn, ranges(set(range(size)) - read)))
        print('%s load %#x: RAM bytes never written: %s' % (what, fn, ranges(set(range(ramsize)) - written)))
    p.close()


def cmd_carry(folder, markers, out):
    p = Probe(folder)
    uc, s = p.uc, p.s
    log = []
    names = {SERIALIZE: 'SERIALIZE', DESERIALIZE: 'DESERIALIZE'}

    def calls(u, addr, size, ud):
        sp = u.reg_read(UC_M68K_REG_A7)
        args = struct.unpack('>4I', p.rd(sp, 16))
        log.append('%6.0f ms %-11s ret %#x args %s' % (s.ms, names[addr], args[0], ' '.join('%#x' % a for a in args[1:])))
    for a in names:
        uc.hook_add(UC_HOOK_CODE, calls, begin=a, end=a)

    def source(u, addr, size, ud):
        src = struct.unpack('>I', p.rd(u.reg_read(UC_M68K_REG_A7) + 8, 4))[0]
        found = sum(p.rd(src + off, sz) == marker(name, n, sz) for name, n, off, sz in areas())
        log.append('%6.0f ms the buffer DESERIALIZE reads holds %d of %d marker areas' % (s.ms, found, len(areas())))
    uc.hook_add(UC_HOOK_CODE, source, begin=DESERIALIZE, end=DESERIALIZE)
    if markers:
        def fill(u, addr, size, ud):
            dest = u.reg_read(UC_M68K_REG_A3)
            for name, n, off, sz in areas():
                u.mem_write(dest + off, marker(name, n, sz))
            log.append('%6.0f ms markers written into the buffer at %#x' % (s.ms, dest))
        uc.hook_add(UC_HOOK_CODE, fill, begin=SLOT_SAVE_RET, end=SLOT_SAVE_RET)
    access = {}

    def watch(u, kind, addr, size, value, name):
        k = ('W' if kind in (UC_HOOK_MEM_WRITE, 17) else 'R', u.reg_read(UC_M68K_REG_PC), name)
        access[k] = access.get(k, 0) + 1
    for name, n, off, sz in areas():
        if n < 2:
            uc.hook_add(UC_HOOK_MEM_READ | UC_HOOK_MEM_WRITE, watch, user_data='%s%d' % (name, n),
                        begin=p.mirror + off, end=p.mirror + off + sz - 1)
    shots = []
    p.keys('GLOBAL', 'YES', 'DOWN', 'YES', 'DOWN', 'YES')   # SAVE PROJECT AS, slot 002
    p.keys('YES', wait=3000); shots.append(('saved', s.frames[-1][1]))
    p.keys('NO', 'NO', 'NO')
    p.keys('GLOBAL', 'YES', 'UP', 'YES')                    # LOAD PROJECT, the list on 002
    p.keys('YES', wait=4000); shots.append(('loaded', s.frames[-1][1]))
    p.keys('NO', 'NO', 'NO')
    pcm0 = len(s.pcm)
    p.keys('PLAY', wait=3000); shots.append(('playing', s.frames[-1][1]))
    p.keys('STOP')
    pcm = bytes(s.pcm[pcm0:])
    v = struct.unpack('<%dh' % (len(pcm) // 2), pcm[:len(pcm) // 2 * 2])
    rms = (sum(x * x for x in v) / max(1, len(v))) ** 0.5
    print('\n'.join(log))
    print('stock accesses to the candidate areas of patterns/kits 0-1 in the mirror:',
          ', '.join('%s pc=%#x %s x%d' % (k + (c,)) for k, c in sorted(access.items())) or 'none')
    proj = p.rd(p.ram, KIT_RAM0 + 128 * KIT_RAM)
    print('project_t (patterns + kits) after the load: sha256 %s' % hashlib.sha256(proj).hexdigest()[:16])
    print('PLAY 3 s: %d samples, RMS %.0f, sha256 %s' % (len(v), rms, hashlib.sha256(pcm).hexdigest()[:16]))
    if out:
        from emu import panel
        os.makedirs(out, exist_ok=True)
        open(os.path.join(out, 'project.bin'), 'wb').write(proj)
        open(os.path.join(out, 'play.raw'), 'wb').write(pcm)
        for label, buf in shots:
            panel.write_png(buf, os.path.join(out, label + '.png'), 3)
    p.close()


def cmd_temp(folder):
    p = Probe(folder)
    uc, s = p.uc, p.s
    off, sz = PAT_CANDS['ps_tail']
    mk = marker('temp', 0, sz)
    state = {}

    def save_entry(u, addr, size, ud):
        state['dest'] = struct.unpack('>I', p.rd(u.reg_read(UC_M68K_REG_A7) + 4, 4))[0]

    def save_ret(u, addr, size, ud):
        if 'dest' not in state:
            return
        u.mem_write(state['dest'] + off, mk)
        print('%6.0f ms FUNC+YES: pattern block at %#x, marker written into its tail' % (s.ms, state['dest']))

    def load_entry(u, addr, size, ud):
        if not state.get('armed'):
            return
        src = struct.unpack('>I', p.rd(u.reg_read(UC_M68K_REG_A7) + 8, 4))[0]
        print('%6.0f ms pattern load from %#x: tail %s' % (s.ms, src, 'holds the marker' if p.rd(src + off, sz) == mk
                                                         else p.rd(src + off, 8).hex() + '...'))
    # hooks go in before the run: added later, Unicorn may not see them in translated code
    uc.hook_add(UC_HOOK_CODE, save_entry, begin=PAT_SAVE, end=PAT_SAVE)
    uc.hook_add(UC_HOOK_CODE, save_ret, begin=0x40027500, end=0x40027500)
    uc.hook_add(UC_HOOK_CODE, load_entry, begin=PAT_LOAD, end=PAT_LOAD)
    p.keys('GLOBAL', 'YES', 'DOWN', 'YES', 'DOWN', 'YES')
    p.keys('YES', wait=3000)
    p.keys('NO', 'NO', 'NO')
    state['armed'] = True
    s.press(s.code('FUNC')); s.run_ms(50); s.tap(s.code('YES')); s.release(s.code('FUNC')); s.run_ms(1500)
    if 'dest' in state:
        uc.mem_write(state['dest'] + off, bytes(sz))
        print('temp buffer tail zeroed before FUNC+NO')
    s.press(s.code('FUNC')); s.run_ms(50); s.tap(s.code('NO')); s.release(s.code('FUNC')); s.run_ms(1500)
    p.close()


if __name__ == '__main__':
    args = sys.argv[1:]
    if len(args) < 2 or args[0] not in ('map', 'carry', 'temp'):
        sys.exit(__doc__)
    if args[0] == 'map':
        cmd_map(args[1])
    elif args[0] == 'temp':
        cmd_temp(args[1])
    else:
        out = args[args.index('--out') + 1] if '--out' in args else None
        cmd_carry(args[1], '--markers' in args, out)
