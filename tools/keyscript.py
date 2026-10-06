#!/usr/bin/env python3
"""Key scripts with engine settings, so every check runs on the release build.

A script is digiemu's key script (emu.fwcompare.parse_script) plus lines

    set T NAME V            live_set(T, LP_NAME, V)          e.g. set 0 DENS 80
    setpart T K NAME V      live_set_part(T, K, LPP_NAME, V) e.g. setpart 0 1 SRC 1
    poke T OFF VAL          byte VAL at track T's track_t + OFF (hex), e.g. poke 0 3ce 02
    include PATH            another script's lines here (PATH from the repo root)
    steps N                 while the sequencer plays: wait for N more steps of track 1, to the
                            middle of the next (tools that count steps: golden.py; others wait
                            N x 167 ms, the factory pattern's 90 BPM)

set/setpart are real calls on the emulated CPU: at the mod's next UI tick
(the tick's entry: le_tick in leuclid, pv_tick in pvbase) the tool pushes
the arguments and a return there, jumps to the setter and, back at the
tick, restores the stack. So the engine's derived state (parts, register,
quantizer, rebuilds) follows as for a knob. Names: src/live.h's enums,
without LP_ / LPP_ (leuclid: live_set, live_set_part); in the split mods
the same names go to the engine that has them (euc_set / tur_set with
src/euc.h's EP_ / src/tur.h's TP_ numbering, euc_set_part); a line for an
engine that is not installed (pvbase alone, or one of the two) is skipped.
Calls queued at one point run before the script goes on (~1 UI tick).
"""
import os, re, struct, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import snapcompare  # noqa: F401 (digiemu's path)
from emu import fwcompare as fc
from emu.session import run_script
from unicorn import UC_HOOK_CODE
from unicorn.m68k_const import UC_M68K_REG_A7, UC_M68K_REG_PC

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')
LIVE_H = os.path.join(ROOT, 'src', 'live.h')


def params():
    """-> {'LP': {name: value}, 'LPP', 'EP', 'EPP', 'TP': ...} from the headers' enums"""
    out = {}
    for h, enum, pre in (('live.h', 'live_param', 'LP'), ('live.h', 'live_part_param', 'LPP'),
                         ('euc.h', 'euc_param', 'EP'), ('euc.h', 'euc_part_param', 'EPP'),
                         ('tur.h', 'tur_param', 'TP')):
        text = open(os.path.join(ROOT, 'src', h)).read()
        body = re.search(r'enum %s \{(.*?)\};' % enum, text, re.S).group(1)
        body = re.sub(r'/\*.*?\*/', '', body, flags=re.S)
        names = [n.strip() for n in body.split(',') if n.strip()]
        out[pre] = {n[len(pre) + 1:]: i for i, n in enumerate(names)}
    return out


def expand(text, depth=0):
    """text with its include lines replaced by the files' (expanded) text"""
    out = []
    for line in text.splitlines():
        tok = line.split('#')[0].split()
        if tok and tok[0] == 'include' and depth < 8:
            out.append(expand(open(os.path.join(ROOT, tok[1])).read(), depth + 1))
        else:
            out.append(line)
    return '\n'.join(out)


def split(text):
    """-> [('keys', steps) | ('calls', [(fn, args)]) | ('poke', t, off, val)]"""
    p, out, cur = params(), [], []

    def flush():
        if cur:
            out.append(('keys', fc.parse_script('\n'.join(cur))))
            del cur[:]

    def call(fn, args):
        flush()
        if not out or out[-1][0] != 'calls':
            out.append(('calls', []))
        out[-1][1].append((fn, args))
    for line in expand(text).splitlines():
        tok = line.split('#')[0].split()
        if tok and tok[0] == 'set':     # resolved per build in Calls: ('set', ...) names the engine later
            call('set', [int(tok[1]), tok[2], int(tok[3])])
        elif tok and tok[0] == 'setpart':
            call('setpart', [int(tok[1]), int(tok[2]), tok[3], int(tok[4])])
        elif tok and tok[0] == 'steps':
            flush()
            out.append(('steps', int(tok[1])))
        elif tok and tok[0] == 'poke':
            flush()
            out.append(('poke', int(tok[1]), int(tok[2], 16), int(tok[3], 16)))
        else:
            cur.append(line)
    flush()
    return out


class Calls:
    """Calls into the mod at le_tick's entry (see the module's doc)."""

    def __init__(self, s, sym):
        self.s, self.sym, self.queue, self.sp0, self.done = s, sym, [], None, 0
        self.at = sym['le_tick'] if 'le_tick' in sym else sym['pv_tick']
        self.p = params()
        s.m.uc.hook_add(UC_HOOK_CODE, self.hook, begin=self.at, end=self.at)

    def resolve(self, fn, args):
        """('set'|'setpart', names) -> (the build's setter, numbers)"""
        p, sym = self.p, self.sym
        if fn == 'set':
            t, name, v = args
            if 'live_set' in sym:
                return 'live_set', [t, p['LP'][name], v]
            if name in p['EP']:
                return 'euc_set', [t, p['EP'][name], v]
            return 'tur_set', [t, p['TP'][name], v]
        t, k, name, v = args
        if 'live_set_part' in sym:
            return 'live_set_part', [t, k, p['LPP'][name], v]
        return 'euc_set_part', [t, k, p['EPP'][name], v]

    def hook(self, uc, addr, size, ud):
        if self.sp0 is not None:        # back from a call: its arguments off the stack
            uc.reg_write(UC_M68K_REG_A7, self.sp0)
            self.sp0 = None
            self.done += 1
        if not self.queue:
            return
        fn, args = self.resolve(*self.queue.pop(0))
        self.sp0 = uc.reg_read(UC_M68K_REG_A7)
        sp = self.sp0 - 4 - 4 * len(args)
        uc.mem_write(sp, struct.pack('>I', self.at) + b''.join(struct.pack('>i', a) for a in args))
        uc.reg_write(UC_M68K_REG_A7, sp)
        uc.reg_write(UC_M68K_REG_PC, self.sym[fn])

    def run(self, calls):
        calls = [c for c in calls if self.resolve(*c)[0] in self.sym]   # its engine installed
        want = self.done + len(calls)
        self.queue += calls
        for _ in range(200):            # a UI tick is a few ms
            if self.done >= want:
                return
            self.s.run_ms(5)
        raise RuntimeError('engine calls not run (le_tick never reached?)')


def run(s, sym, text, steps_fn=run_script, pat=None, wait_steps=None):
    """Run the script on session s (sym: the build's map). wait_steps(n): a steps line (default:
    n x 167 ms). steps_fn(s, steps) runs
    key steps (-> marks). pat: track_t base for poke (default: read 1.44's pointer).
    -> marks [(label, ms)]"""
    calls, marks = None, []
    for part in split(text):
        if part[0] == 'keys':
            marks += steps_fn(s, part[1]) or []
        elif part[0] == 'steps':
            (wait_steps or (lambda n: s.run_ms(167 * n)))(part[1])
        elif part[0] == 'calls':
            calls = calls or Calls(s, sym)
            calls.run(part[1])
        else:
            _, t, off, val = part
            base = pat if pat is not None else struct.unpack('>I', bytes(s.m.uc.mem_read(0x4138f214, 4)))[0]
            s.m.uc.mem_write(base + 976 * t + off, bytes([val]))
        if s.halted:
            break
    return marks
