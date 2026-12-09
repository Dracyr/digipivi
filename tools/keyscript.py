#!/usr/bin/env python3
"""Key scripts with engine settings, so every check runs on the release build.

A script is digiemu's key script (emu.fwcompare.parse_script) plus lines

    set T NAME V            euc_set or tur_set, whichever has NAME, e.g. set 0 DENS 80
    setpart T K NAME V      euc_set_part(T, K, EPP_NAME, V), e.g. setpart 0 1 SRC 1
    poke T OFF VAL          byte VAL at track T's track_t + OFF (hex), e.g. poke 0 3ce 02
    call FN ARG...          any function of the build with int arguments, as set (the
                            UI task, at the next tick), e.g. call perform_dest_set 0 0 0 55 40
    mem SYM OFF N V         V into the N bytes (1, 2, 4; big-endian) at the build's symbol SYM
                            + OFF, at once, e.g. mem perform_knob 0 1 100
    sound T SLOT V          the active kit's Sound T, its parameter SLOT (s16, 8.8), at once, as
                            stored (the next note loads it; the page shows it), e.g. sound 0 69 0x7f00
    include PATH            another script's lines here (PATH from the repo root); the Mod
                            Menu's chord, tests/_menu.keys or _menu-once.keys, is _menu-hold.keys in a
                            build where FUNC+TRIG twice opens nothing (menu_by_keys)
    steps N                 while the sequencer plays: wait for N more steps of track 1, to the
                            middle of the next
    await KIND ...          wait for what the firmware shows or holds: the screen or LEDs
                            changed and still, RAM at a symbol, a fire, UI ticks; a timeout
                            fails the run (tools/awaits.py has the language)

A key script waits on state, not time: an await after each input that
changes something, `steps N` while playing. A `wait` is left only where time
itself is the point (a hold the firmware times, a stretch of playing a check
measures) and says so in a comment.
Every key press and release is waited for at the UI's key dispatch (1.44
0x40019d9c, core-dn1's ev_key site), as a detent is (below): a key the
firmware never took fails the run, and an await after it starts from a key
the firmware has. So a key line's after-time defaults to 0 (digiemu's: 100
ms after a press or release, 300 after a tap, 150 after a turn); a tap still
holds its key 100 ms.

Input waits until the CPU would take it (masked_feeds): digiemu's panel
feed raises the UART's receive vector (154, level 3 in the INTC) at whatever
instruction is running, whatever the interrupt mask, so a feed landing in a critical section could leave the firmware's
receive ring inconsistent and every later input lost; the hardware cannot
interrupt there. Which instruction a feed meets moves with the code's
timing, so without this a build's speed decided whether a story's input
arrived.
A turn is delivered a detent at a time, outside the firmware's knob guard:
its encoder handler (1.44 0x400e8fc6) drops a knob's message, and clears
its count, while a 12-bit tick counter (0x4321ce74, ~16 ms a tick, so it
wraps every ~65 s) is within 39 ticks of the knob's timestamp
(0x41972cfc[knob]). The timestamps start at 0, so for ~640 ms after every
wrap all knob input is dropped, on the device too; which script step falls
there moved with the build's timing. So each detent waits for the guard
to pass, is fed, and is waited for at the UI's encoder dispatch; a detent
not delivered, or more than one arriving at once, fails the run
(docs/findings/quality.md). And a script starts with the counter just past
the guard (panel_clock_start), so no story meets a wrap, whatever the build.
set/setpart are real calls on the emulated CPU: at the mods' next UI tick
(seq-events' sq_tick entry, ev_tick order 10, before the engines) the tool pushes the arguments and a return there,
jumps to the setter and, back at the tick, restores the stack. So the
engine's derived state (parts, register, quantizer, rebuilds) follows as for
a knob. Names: src/euc.h's EP_ / EPP_ and src/tur.h's TP_ without the
prefix; a line for an engine that is not installed is skipped (call and mem: a symbol the
build does not have).
Calls queued at one point run before the script goes on (~1 UI tick).
"""
import os, re, struct, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import snapcompare  # noqa: F401 (digiemu's path)
import awaits
from emu import fwcompare as fc
from emu.session import run_script
from emu import panelin
from unicorn import UC_HOOK_CODE
from unicorn.m68k_const import (UC_M68K_REG_A7, UC_M68K_REG_D1, UC_M68K_REG_D3, UC_M68K_REG_D4, UC_M68K_REG_PC,
                                UC_M68K_REG_SR)

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')
LIVE_H = os.path.join(ROOT, 'tests', 'harness', 'live.h')


def params():
    """-> {'LP': {name: value}, 'LPP', 'EP', 'EPP', 'TP': ...} from the headers' enums"""
    out = {}
    for path, enum, pre in (('tests/harness/live.h', 'live_param', 'LP'),
                            ('tests/harness/live.h', 'live_part_param', 'LPP'),
                            ('src/rhythm/rhythm.h', 'euc_param', 'EP'),
                            ('src/rhythm/rhythm.h', 'euc_part_param', 'EPP'),
                            ('src/turing/turing.h', 'tur_param', 'TP')):
        text = open(os.path.join(ROOT, path)).read()
        body = re.search(r'enum %s \{(.*?)\};' % enum, text, re.S).group(1)
        body = re.sub(r'/\*.*?\*/', '', body, flags=re.S)
        names = [n.strip() for n in body.split(',') if n.strip()]
        out[pre] = {n[len(pre) + 1:]: i for i, n in enumerate(names)}
    return out


MENU_KEYS, MENU_HOLD = ('tests/_menu.keys', 'tests/_menu-once.keys'), 'tests/_menu-hold.keys'


def menu_by_keys(sym):
    """-> FUNC+TRIG twice opens the Mod Menu in this build: dulcarnon on core-dn1 5.4-pv1
    (core_menu_show); else a held track key does (core's own)"""
    return 'core:core_menu_show' in sym and any(k.endswith(':pv_sound_view') for k in sym)


def expand(text, depth=0, hold=False):
    """text with its include lines replaced by the files' (expanded) text; hold: the Mod
    Menu's chord (tests/_menu.keys, _menu-once.keys) is a held track key (_menu-hold.keys)"""
    out = []
    for line in text.splitlines():
        tok = line.split('#')[0].split()
        if tok and tok[0] == 'include' and depth < 8:
            path = MENU_HOLD if hold and tok[1] in MENU_KEYS else tok[1]
            out.append(expand(open(os.path.join(ROOT, path)).read(), depth + 1, hold))
        else:
            out.append(line)
    return '\n'.join(out)


def split(text, hold=False):
    """-> [('keys', steps) | ('calls', [(fn, args)]) | ('poke', t, off, val) | ('mem', sym, off, n, val)
    | ('steps', n) | ('await', spec)]"""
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
    for line in expand(text, hold=hold).splitlines():
        tok = line.split('#')[0].split()
        if tok and tok[0] == 'set':     # resolved per build in Calls: ('set', ...) names the engine later
            call('set', [int(tok[1]), tok[2], int(tok[3])])
        elif tok and tok[0] == 'setpart':
            call('setpart', [int(tok[1]), int(tok[2]), tok[3], int(tok[4])])
        elif tok and tok[0] == 'steps':
            flush()
            out.append(('steps', int(tok[1])))
        elif tok and tok[0] == 'await':
            flush()
            spec = awaits.parse(tok)
            n_await = sum(1 for x in out if x[0] == 'await') + 1
            spec['text'] = '%s (the script\'s await %d)' % (spec['text'], n_await)
            out.append(('await', spec))
        elif tok and tok[0] == 'poke':
            flush()
            out.append(('poke', int(tok[1]), int(tok[2], 16), int(tok[3], 16)))
        elif tok and tok[0] == 'call':
            call(tok[1], [int(a, 0) for a in tok[2:]])
        elif tok and tok[0] == 'mem':
            flush()
            out.append(('mem', tok[1], int(tok[2], 0), int(tok[3]), int(tok[4], 0)))
        elif tok and tok[0] == 'sound':
            flush()
            out.append(('sound', int(tok[1]), int(tok[2]), int(tok[3], 0)))
        else:
            cur.append(awaits.key_after_zero(line.split(' # ')[0].strip()) if tok else line)
    flush()
    return out


TICK = 'sq_tick'                        # the mods' first UI tick: seq-events', order 10


class Calls:
    """Calls into the mods at sq_tick's entry (see the module's doc)."""

    def __init__(self, s, sym):
        self.s, self.sym, self.queue, self.sp0, self.done = s, sym, [], None, 0
        self.at = sym[TICK]
        self.p = params()
        s.m.uc.hook_add(UC_HOOK_CODE, self.hook, begin=self.at, end=self.at)

    def resolve(self, fn, args):
        """('set'|'setpart', names) -> (the build's setter, numbers)"""
        p, sym = self.p, self.sym
        if fn == 'set':
            t, name, v = args
            if name in p['EP']:
                return 'euc_set', [t, p['EP'][name], v]
            return 'tur_set', [t, p['TP'][name], v]
        if fn == 'setpart':
            t, k, name, v = args
            return 'euc_set_part', [t, k, p['EPP'][name], v]
        return fn, args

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
        raise RuntimeError('engine calls not run (sq_tick never reached?)')


ENC_DISPATCH = 0x40019de4   # 1.44: the UI's encoder event (core-dn1's ev_enc site), once per event
KNOB_TICKS = 0x4321ce74     # 1.44: the knob guard's tick counter (12 bits)
KNOB_STAMPS = 0x41972cfc    # 1.44: each knob's timestamp, KNOBS u32
KNOBS = 9
KNOB_GUARD = 39             # ticks after a stamp the handler drops a knob's messages
KEY_STAMP = 0x4321cdd4      # 1.44: the last key press's tick, for the double press (flag 4)
PANEL_START = KNOB_GUARD + 1    # the tick count a script starts at: the next wrap ~65 s on
DETENT_COUNTS = 4           # digiemu's counts per detent (devices/digitone.toml encoder_counts)
DETENT_WAIT_MS = 500        # a detent's event: within a poll (~64 ms) in the suite, later under the
                            # load probe's cycle model (accel max); nothing is fed again meanwhile


UNMASK_STEP_MS = 0.01      # ~640 instructions at digiemu's 64 M/s; the mask is below 3 ~8% of the time
UNMASK_TRIES = 100000


def rx_level(s):
    """The interrupt level the firmware gave the panel UART's receive vector (MCF5441x INTC:
    sources 0-63 at vectors 64-127, ICRn at INTC0 + 0x40 + n; 64-127 in INTC1)."""
    src = panelin.RX_VECTOR - 64
    base, n = (0xFC048000, src) if src < 64 else (0xFC04C000, src - 64)
    return bytes(s.m.uc.mem_read(base + 0x40 + n, 1))[0] & 7


def masked_feeds(s):
    """Make session s feed input only when the CPU's interrupt mask is below the UART's level
    (see the module docstring): the CPU runs on in small slices until it is."""
    if getattr(s, 'masked_feeds', False):
        return
    feed = s._feed

    def unmasked_feed(data, what):
        level = rx_level(s)
        for _ in range(UNMASK_TRIES):
            if (s.m.uc.reg_read(UC_M68K_REG_SR) >> 8) & 7 < level or s.halted:
                return feed(data, what)
            s._chunk(UNMASK_STEP_MS)
        raise RuntimeError('%s at %d ms: the CPU never unmasked interrupts' % (what, s.ms))
    s._feed = unmasked_feed
    s.masked_feeds = True


def dispatches(s):
    """-> the list of (encoder, delta) the firmware dispatched on session s, kept by a hook"""
    if not hasattr(s, 'enc_events'):
        s.enc_events = []

        def hit(u, a, n, d):
            sp = u.reg_read(UC_M68K_REG_A7)
            ev = struct.unpack('>I', bytes(u.mem_read(sp + 4, 4)))[0]     # (brain, event)
            s.enc_events.append(struct.unpack('>ii', bytes(u.mem_read(ev + 12, 8))))
        s.m.uc.hook_add(UC_HOOK_CODE, hit, begin=ENC_DISPATCH, end=ENC_DISPATCH)
    return s.enc_events


def guarded(s):
    """-> the firmware's knob handler would drop a message now (any knob: see the docstring)"""
    m = s.m.uc
    now = struct.unpack('>I', bytes(m.mem_read(KNOB_TICKS, 4)))[0]
    stamps = struct.unpack('>%dI' % KNOBS, bytes(m.mem_read(KNOB_STAMPS, 4 * KNOBS)))
    return any((now - t) & 0xffffffff <= KNOB_GUARD for t in stamps)


def panel_clock_start(s):
    """Start the panel's tick counter at PANEL_START, the key and knob stamps shifted with it.
    It wraps every ~65 s and the knob stamps do not (see the module docstring): where a story
    met that moved with the settled snapshot, so with the build. Shifting the counter and every
    stamp by one amount keeps each interval the firmware measures; the device is in this state
    when it booted at another moment. The counter's readers [V]: the panel's tick (0x400e8944,
    the wrap at 0x400e8a2a), the key handler's double press (0x400e8ddc), the knob handler
    (0x400e8fb6, 0x400e8ffe): a static scan and a read hook agree."""
    m = s.m.uc
    now = struct.unpack('>I', bytes(m.mem_read(KNOB_TICKS, 4)))[0]
    delta = (PANEL_START - now) & 0xffffffff
    for addr, n in ((KNOB_TICKS, 1), (KEY_STAMP, 1), (KNOB_STAMPS, KNOBS)):
        words = struct.unpack('>%dI' % n, bytes(m.mem_read(addr, 4 * n)))
        m.mem_write(addr, struct.pack('>%dI' % n, *((v + delta) & 0xffffffff for v in words)))


def sound_menu_up(s):
    """-> stock's SOUND menu (FUNC+TRIG) is up: dulcarnon's own check (src/base/pv.h,
    pv_sound_menu_up), its values read from dulcarnon's pv_sound_view at s.pv_sound_view (Watch
    sets it from the map; None without dulcarnon)."""
    at = getattr(s, 'pv_sound_view', None)
    if at is None:
        return False
    uc = s.m.uc
    word = lambda a: struct.unpack('>I', bytes(uc.mem_read(a, 4)))[0]
    sentinel, vtable, bound = word(at), word(at + 4), word(at + 8)
    node = sentinel
    for _ in range(bound):
        node = word(node + 4)
        if node == sentinel:
            return False
        if word(word(node + 8) - 0x38) == vtable:
            return True
    return False


def untaken(s, what):
    """-> session s's untaken(what) says the UI is not to see this input (a mod swallowing it:
    tools/remotecheck.py): it is fed, but neither waited for nor checked. Stock's SOUND menu
    eats the TRIG key's release (docs/findings/menukey.md): when it is up at the press (e.g.
    stock's second FUNC+TRIG closing it with no Mod Menu entries) or after it (the first
    FUNC+TRIG opening it), that release is fed, not waited for."""
    f = getattr(s, 'untaken', None)
    if f and f(what):
        return True
    if what in ('release 20', 'release TRIG', 'release #20'):
        was_up = getattr(s, '_sound_up_at_trig', False)
        s._sound_up_at_trig = False
        return was_up or sound_menu_up(s)
    return False


def turn(s, encoder, detents, after_ms):
    """Deliver detents one at a time (see the module docstring), then run after_ms."""
    events, step, code = dispatches(s), 1 if detents > 0 else -1, s.encoder(encoder)
    for _ in range(abs(detents)):
        t0 = s.ms
        while guarded(s) and s.ms - t0 < 2000 and not s.halted:
            s.run_ms(5)                 # ~640 ms at most, after a counter wrap
        n0, t0 = len(events), s.ms
        s.turn(code, step, after_ms=0)
        if untaken(s, 'turn %s' % encoder):
            continue
        while len(events) == n0 and s.ms - t0 < DETENT_WAIT_MS and not s.halted:
            s.run_ms(5)
        got = sum(d for _, d in events[n0:])
        if not s.halted and got != step * DETENT_COUNTS:
            raise RuntimeError('turn %s at %d ms: the firmware dispatched %d counts for a detent in %d ms'
                               % (encoder, s.ms, got, s.ms - t0))
    s.run_ms(after_ms)


def keys(s, steps, steps_fn):
    """Run key steps, turns delivered (turn), the rest by steps_fn. -> marks"""
    marks, cur = [], []
    for st in steps:
        if st[0] == 'turn':
            if cur:
                marks += steps_fn(s, cur) or []
                cur = []
            turn(s, st[1], st[2], st[3])
        else:
            cur.append(st)
    if cur:
        marks += steps_fn(s, cur) or []
    return marks


KEY_SITE = 0x40019d9c       # 1.44: the UI's key event (core-dn1's ev_key site): (sp+4) the event,
                            # +12 the key, +16 its flags (1 down, 0x10 up, 8 a hold's repeat)
KEY_WAIT_MS = 500           # a key's dispatch: within a few ms of its feed in the suite
GATE, PASSED = 0x40094580, 0x40094594   # 1.44: a track's step evaluated; fired (tools/livecheck.py)
STEP_MS = 167               # the factory pattern's step at 90 BPM, before two steps were seen


class Watch:
    """What a script's awaits and steps observe on session s, from hooks that run from the
    script's start: the screen (s.frames), the key LEDs polled every chunk (ledsnap.Leds,
    also golden.py's), track 1's steps, the fires, the key dispatches, the mods' UI ticks, and
    the input before the next await (its mark). The view tools/awaits.py decides on."""

    def __init__(self, s, sym):
        from ledsnap import Leds
        self.s, self.sym = s, sym
        # untaken's SOUND-menu check; dulcarnon's
        s.pv_sound_view = next((v for k, v in sym.items() if k.endswith(':pv_sound_view')), None)
        self.leds = Leds(s)
        self.led_now, self.led_changes = self._led_state(), []
        self.steps_at, self.fires, self.keys, self.ticks = [], [], [], 0
        self.mark = None
        uc = s.m.uc

        def gate(u, a, n, d):
            if u.reg_read(UC_M68K_REG_D4) & 0xff == 0:
                self.steps_at.append(s.ms)

        def passed(u, a, n, d):
            if u.reg_read(UC_M68K_REG_D1) & 1:
                self.fires.append((s.ms, u.reg_read(UC_M68K_REG_D4) & 0xff, u.reg_read(UC_M68K_REG_D3) & 0xff))

        def key(u, a, n, d):
            ev = struct.unpack('>I', bytes(u.mem_read(u.reg_read(UC_M68K_REG_A7) + 4, 4)))[0]
            self.keys.append((s.ms,) + struct.unpack('>II', bytes(u.mem_read(ev + 12, 8))))

        def tick(u, a, n, d):
            self.ticks += 1
        uc.hook_add(UC_HOOK_CODE, gate, begin=GATE, end=GATE)
        uc.hook_add(UC_HOOK_CODE, passed, begin=PASSED, end=PASSED)
        uc.hook_add(UC_HOOK_CODE, key, begin=KEY_SITE, end=KEY_SITE)
        if TICK in sym:
            uc.hook_add(UC_HOOK_CODE, tick, begin=sym[TICK], end=sym[TICK])
        collect, feed = s._collect, s._feed

        def collect_leds():
            collect()
            now = self._led_state()
            if now != self.led_now:
                self.led_now = now
                self.led_changes.append(s.ms)

        def feed_taken(data, what):
            if self.mark is None:
                self.mark = (s.ms, len(s.frames), len(self.led_changes), len(self.keys))
            n0 = len(self.keys)
            if what in ('press 20', 'press TRIG', 'press #20'):
                s._sound_up_at_trig = sound_menu_up(s)
            feed(data, what)
            if not what.startswith(('press', 'release')) or untaken(s, what):
                return
            t0 = s.ms
            while not any(f & 8 == 0 for _, _, f in self.keys[n0:]):
                if s.ms - t0 >= KEY_WAIT_MS or s.halted:
                    raise RuntimeError('%s at %.0f ms: the UI never took it (no key event in %d ms)'
                                       % (what, t0, KEY_WAIT_MS))
                s.run_ms(1)
        s._collect, s._feed = collect_leds, feed_taken

    def _led_state(self):
        return tuple(v for i, v in enumerate(self.leds.read()) if i != LED_TEMPO)

    # the view tools/awaits.py reads
    @property
    def now(self):
        return self.s.ms

    @property
    def frames(self):
        return self.s.frames

    def take_mark(self):
        m, self.mark = self.mark, None
        return m

    def read(self, sym, off, size):
        if sym in FW_SYMS:
            return bytes(self.s.m.uc.mem_read(FW_SYMS[sym] + off, size))
        if sym not in self.sym:
            raise awaits.AwaitError('await mem: no symbol %r in the build\'s map' % sym)
        return bytes(self.s.m.uc.mem_read(self.sym[sym] + off, size))

    def playing(self):
        return self.read('fw:playing', 0, 4) == b'\0\0\0\1'

    def period(self):
        """playing: track 1's step length, else None (stopped, a re-arm evaluates step 0 too)"""
        at = self.steps_at
        if len(at) < 2 or self.s.ms - at[-1] > 400 or not self.playing():
            return None
        p = at[-1] - at[-2]
        return p if 20 < p < 400 else None

    def wait_steps(self, n):
        """steps N: N more steps of track 1, then to the middle of the next"""
        s, want = self.s, len(self.steps_at) + n
        t0 = s.ms
        while len(self.steps_at) < want:
            if s.ms - t0 > (n + 4) * 400 or s.halted:
                raise RuntimeError('steps %d at %.0f ms: the sequencer is not playing (%d steps in %.0f ms)'
                                   % (n, t0, len(self.steps_at) - want + n, s.ms - t0))
            s.run_ms(5)
        p = self.period() or STEP_MS
        s.run_ms(max(0.0, 0.5 * p - (s.ms - self.steps_at[-1])))

    def wait(self, spec):
        return awaits.run(spec, self, self.s.run_ms)


# 1.44 RAM an await can name (await mem fw:NAME ...), found by diffing RAM over a transition
PROJECT_PP, KIT_ACTIVE, SOUND0, SOUND_SIZE, OBJ_DATA, SOUND_PARAMS = 0x419f0de0, 0x250, 0x60, 0x328, 0x10, 0x14


def sound_params(s, t):
    """-> the address of the active kit's Sound t's 79 parameter words (1.44)"""
    u32 = lambda a: struct.unpack('>I', bytes(s.m.uc.mem_read(a, 4)))[0]
    return u32(u32(PROJECT_PP) + KIT_ACTIVE + SOUND0 + SOUND_SIZE * t + OBJ_DATA) + SOUND_PARAMS


FW_SYMS = {
    'fw:title': 0x41a5b6ee,     # u16: UI ticks (30/s) the stock header shows a track or page title
                                # (120 at a track key or a page's key), then animates back to the
                                # pattern name (~300 ms of frames) at 0 (docs/findings/quality.md)
    'fw:playing': 0x4138f208,   # u32: the transport, 1 while the sequencer plays
}
LED_TEMPO = 27              # blinks on the beat: not a change an await waits for (golden.py ignores it)


def watch(s, sym=None):
    """-> session s's Watch, made at the first call (pass the build's map then)"""
    if getattr(s, 'watch', None) is None:
        masked_feeds(s)
        s.watch = Watch(s, sym or {})
    return s.watch


def run(s, sym, text, steps_fn=run_script, pat=None, wait_steps=None):
    """Run the script on session s (sym: the build's map). steps_fn(s, steps) runs key steps
    (-> marks). wait_steps(n): a steps line (default: the Watch's, steps of track 1). pat:
    track_t base for poke (default: read 1.44's pointer). -> marks [(label, ms)]"""
    calls, marks = None, []
    panel_clock_start(s)
    w = watch(s, sym)
    for part in split(text, hold=not menu_by_keys(sym)):
        if part[0] == 'keys':
            marks += keys(s, part[1], steps_fn)
        elif part[0] == 'steps':
            (wait_steps or w.wait_steps)(part[1])
        elif part[0] == 'await':
            w.wait(part[1])
        elif part[0] == 'calls':
            calls = calls or Calls(s, sym)
            calls.run(part[1])
        elif part[0] == 'mem':
            _, name, off, n, val = part
            if name in sym:
                s.m.uc.mem_write(sym[name] + off, (val & ((1 << 8 * n) - 1)).to_bytes(n, 'big'))
        elif part[0] == 'sound':
            _, t, slot, val = part
            s.m.uc.mem_write(sound_params(s, t) + 2 * slot, struct.pack('>h', val))
        else:
            _, t, off, val = part
            base = pat if pat is not None else struct.unpack('>I', bytes(s.m.uc.mem_read(0x4138f214, 4)))[0]
            s.m.uc.mem_write(base + 976 * t + off, bytes([val]))
        if s.halted:
            break
    return marks
