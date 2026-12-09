#!/usr/bin/env python3
"""Awaits in key scripts: wait for what the firmware shows or holds, not for a guessed time.

    await screen [QUIET]        the screen changed since the input before this await, then held
                                still QUIET ms (default 250)
    await leds [QUIET]          the same for the key LEDs (TEMPO, blinking on the beat, left out)
    await still [QUIET]         neither screen nor LEDs changed for QUIET ms, from the input
                                before it or, with none, from its start (no change needed: a
                                key that shows nothing, a frame drawn after a state)
    await mem SYM[+OFF][.b|.w|.l] OP V
                                RAM at a symbol of the build's map (core:..., dulcarnon:... for a
                                static another mod also names) plus OFF (hex) holds OP V; OP is
                                == != < <= > >= or & (any bit of V set); .l (4 bytes) by default;
                                ordered comparisons are signed, e.g. await mem core:menu_open.b == 1
    await hold                  the UI took a held key's repeat (the firmware's hold, ~400 ms
                                after the press: what opens the Mod Menu on a held track key)
    await fire T [STEP]         track T (0-based, as set lines) fires, at STEP (0-based) if given
    await ticks N               N more UI ticks of the mods (seq-events' sq_tick)

Each takes `within MS` last, its timeout (default 5000 ms emulated): an await not met by then
fails the run, saying what it saw. "The input before this await" is the first key, turn or
release fed since the await before it (or the await's start, with none); so an await after a
FUNC + key combo sees everything the combo changed. After an await on state (mem, hold, fire,
ticks), wait for the screen with `await still`: its frame may land with the state or a tick
after it.

Why QUIET: the stock firmware draws a transition as frames 30-170 ms apart, so "still for
250 ms" is past one; a stock page's title animation starts on a firmware timer up to ~1 s
after the page shows (PTN, a page under GLOBAL): those wait with `await screen 1200`. Our mods
draw a change in one frame, and their state can be awaited exactly (await mem).

The session's side (hooks, polling every 5 ms of emulated time, digiemu's chunk) is
tools/keyscript.py's Watch; this module only parses and decides, so it is tested on the host
(tools/test_awaits.py).
"""
import operator

QUIET_MS = 250
TIMEOUT_MS = 5000
POLL_MS = 5                     # digiemu's input chunk (emu.session.CHUNK_MS): frames latch per chunk
SIZES = {'b': 1, 'w': 2, 'l': 4}
OPS = {'==': operator.eq, '!=': operator.ne, '<': operator.lt, '<=': operator.le,
       '>': operator.gt, '>=': operator.ge, '&': lambda a, b: (a & b) != 0}
KINDS = ('screen', 'leds', 'still', 'hold', 'mem', 'fire', 'ticks')


class AwaitError(RuntimeError):
    pass


def _int(text, what):
    try:
        return int(text, 0)
    except ValueError:
        raise AwaitError('await: %s %r is not a number' % (what, text)) from None


def parse(tok):
    """['await', kind, ...] (a script line's tokens) -> a spec dict"""
    tok = list(tok)
    spec = {'within': TIMEOUT_MS, 'text': ' '.join(tok)}
    if len(tok) >= 2 and tok[-2] == 'within':
        spec['within'] = _int(tok[-1], 'within')
        del tok[-2:]
    if len(tok) < 2 or tok[1] not in KINDS:
        raise AwaitError('await: one of %s, not %r' % (', '.join(KINDS), ' '.join(tok)))
    kind, args = tok[1], tok[2:]
    spec['kind'] = kind
    if kind in ('screen', 'leds', 'still'):
        if len(args) > 1:
            raise AwaitError('await %s [QUIET] [within MS]: %r' % (kind, ' '.join(tok)))
        spec['quiet'] = _int(args[0], 'quiet') if args else QUIET_MS
    elif kind == 'hold':
        if args:
            raise AwaitError('await hold [within MS]: %r' % ' '.join(tok))
    elif kind == 'mem':
        if len(args) != 3 or args[1] not in OPS:
            raise AwaitError('await mem SYM[+OFF][.b|.w|.l] OP V: %r' % ' '.join(tok))
        ref, size = args[0], 4
        if ref[-2:-1] == '.' and ref[-1] in SIZES:
            ref, size = ref[:-2], SIZES[ref[-1]]
        sym, _, off = ref.partition('+')
        spec.update(sym=sym, off=int(off, 16) if off else 0, size=size, op=args[1],
                    value=_int(args[2], 'value'))
    elif kind == 'fire':
        if not 1 <= len(args) <= 2:
            raise AwaitError('await fire T [STEP]: %r' % ' '.join(tok))
        spec.update(track=_int(args[0], 'track'), step=_int(args[1], 'step') if len(args) > 1 else None)
    else:
        if len(args) != 1:
            raise AwaitError('await ticks N: %r' % ' '.join(tok))
        spec['n'] = _int(args[0], 'ticks')
    return spec


def mem_value(raw, size, signed):
    """big-endian bytes -> int"""
    return int.from_bytes(raw[:size], 'big', signed=signed)


class Await:
    """One await on a view: .now (ms), .frames [(ms, ...)] (a new entry per changed screen),
    .led_changes [ms], .keys [(ms, key, flags)] (the UI's key events), .fires [(ms, track,
    step)], .ticks (count), .read(sym, off, size) -> bytes, and .take_mark() -> (ms, frames,
    led changes, keys) at the input before this await or None (consumed: the next await
    starts from its own start)."""

    def __init__(self, spec, view):
        self.spec, self.v = spec, view
        mark = view.take_mark()
        self.input = mark is not None
        self.t0 = view.now
        self.base_ms, self.base_frames, self.base_leds, self.base_keys = mark or (
            view.now, len(view.frames), len(view.led_changes), len(view.keys))
        self.base_fires, self.base_ticks = len(view.fires), view.ticks

    def done(self):
        s, v = self.spec, self.v
        k = s['kind']
        if k == 'screen':
            return len(v.frames) > self.base_frames and v.now - max(v.frames[-1][0], self.t0) >= s['quiet']
        if k == 'leds':
            return len(v.led_changes) > self.base_leds and v.now - max(v.led_changes[-1], self.t0) >= s['quiet']
        if k == 'still':
            times = [v.frames[-1][0]] if v.frames else []
            times += [v.led_changes[-1]] if v.led_changes else []
            return v.now - max(times + [self.base_ms, self.t0]) >= s['quiet']
        if k == 'hold':
            return any(f & 8 for _, _, f in v.keys[self.base_keys:])
        if k == 'mem':
            return OPS[s['op']](*self._mem())
        if k == 'fire':
            return any(t == s['track'] and (s['step'] is None or st == s['step'])
                       for _, t, st in v.fires[self.base_fires:])
        return v.ticks - self.base_ticks >= s['n']

    def _mem(self):
        s = self.spec
        signed = s['op'] in ('<', '<=', '>', '>=')
        got = mem_value(self.v.read(s['sym'], s['off'], s['size']), s['size'], signed)
        want = s['value'] if signed else s['value'] & ((1 << 8 * s['size']) - 1)
        return got, want

    def seen(self):
        """-> what the view shows now, for a timeout's message"""
        s, v = self.spec, self.v
        k = s['kind']
        since = 'since the input at %.0f ms' % self.base_ms if self.input else 'since %.0f ms' % self.base_ms
        if k in ('screen', 'leds'):
            ch = v.frames[self.base_frames:] if k == 'screen' else v.led_changes[self.base_leds:]
            if not ch:
                return 'no change %s' % since
            last = ch[-1][0] if k == 'screen' else ch[-1]
            return '%d changes %s, the last at %.0f ms: never still %d ms' % (len(ch), since, last, s['quiet'])
        if k == 'still':
            return 'never still %d ms (last screen change %s, LEDs %s)' % (
                s['quiet'], '%.0f ms' % v.frames[-1][0] if v.frames else 'none',
                '%.0f ms' % v.led_changes[-1] if v.led_changes else 'none')
        if k == 'hold':
            return 'key events %s: %s' % (since, [(key, f) for _, key, f in v.keys[self.base_keys:]])
        if k == 'mem':
            got, want = self._mem()
            return '%s+%x = %d (0x%x), wanted %s %d' % (s['sym'], s['off'], got, got & 0xffffffff, s['op'], want)
        if k == 'fire':
            f = v.fires[self.base_fires:]
            return '%d fires %s, of tracks %s' % (len(f), since, sorted({t for _, t, _ in f}))
        return '%d ticks %s' % (v.ticks - self.base_ticks, since)


def run(spec, view, step):
    """Wait on view until spec is met, calling step(POLL_MS) to run the emulator; raise
    AwaitError on timeout. -> the ms it took"""
    a = Await(spec, view)
    while not a.done():
        if view.now - a.t0 >= spec['within']:
            raise AwaitError('%s (from %.0f ms): not met in %d ms: %s'
                             % (spec['text'], a.t0, spec['within'], a.seen()))
        step(POLL_MS)
    return view.now - a.t0


def key_after_zero(line):
    """A key line (tap, press, release, turn) -> the line with its after-time 0 when it gives
    none (keys are taken at the UI's dispatch; awaits wait for what they do); other lines
    unchanged."""
    body, sep, comment = line.partition(' # ')
    tok = body.split()
    if not tok:
        return line
    need = {'tap': 3, 'press': 2, 'release': 2, 'turn': 3}.get(tok[0].lower())
    if need is None or len(tok) > need:
        return line
    if tok[0].lower() == 'tap' and len(tok) == 2:
        tok.append('100')                   # digiemu's default hold
    tok.append('0')
    return ' '.join(tok) + (sep + comment if sep else '')
