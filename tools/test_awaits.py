#!/usr/bin/env python3
"""Host tests of the key scripts' awaits (tools/awaits.py) on a scripted view.

    python3 tools/test_awaits.py
"""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import awaits as A


class View:
    """A session as the awaits see it: events (ms, kind, value) happen as time runs."""

    def __init__(self, events=(), mem=None):
        self.now, self.events = 0.0, sorted(events)
        self.frames, self.led_changes, self.fires, self.keys, self.ticks = [], [], [], [], 0
        self.mark, self.mem = None, dict(mem or {})

    def run(self, ms):
        end = self.now + ms
        while self.events and self.events[0][0] <= end:
            t, kind, v = self.events.pop(0)
            self.now = t
            if kind == 'frame':
                self.frames.append((t, v))
            elif kind == 'led':
                self.led_changes.append(t)
            elif kind == 'fire':
                self.fires.append((t,) + v)
            elif kind == 'key':
                self.keys.append((t,) + v)
            elif kind == 'tick':
                self.ticks += 1
            elif kind == 'mem':
                self.mem[v[0]] = v[1]
            elif kind == 'input' and self.mark is None:
                self.mark = (t, len(self.frames), len(self.led_changes), len(self.keys))
        self.now = end

    def take_mark(self):
        m, self.mark = self.mark, None
        return m

    def read(self, sym, off, size):
        return self.mem[sym].to_bytes(4, 'big', signed=self.mem[sym] < 0)[4 - size:]


def wait(line, view):
    return A.run(A.parse(line.split()), view, view.run)


def fails(line, view, says):
    try:
        wait(line, view)
    except A.AwaitError as e:
        assert says in str(e), e
        return
    raise AssertionError('%r did not fail' % line)


def test_parse():
    s = A.parse('await screen'.split())
    assert s == {'kind': 'screen', 'quiet': A.QUIET_MS, 'within': A.TIMEOUT_MS, 'text': 'await screen'}, s
    s = A.parse('await screen 1200 within 9000'.split())
    assert (s['quiet'], s['within']) == (1200, 9000)
    s = A.parse('await mem core:menu_open.b == 1'.split())
    assert (s['sym'], s['off'], s['size'], s['op'], s['value']) == ('core:menu_open', 0, 1, '==', 1), s
    s = A.parse('await mem euc_tracks+3c.w >= -2'.split())
    assert (s['sym'], s['off'], s['size'], s['value']) == ('euc_tracks', 0x3c, 2, -2), s
    s = A.parse('await fire 0 16'.split())
    assert (s['track'], s['step']) == (0, 16)
    assert A.parse('await fire 3'.split())['step'] is None
    assert A.parse('await ticks 2'.split())['n'] == 2
    assert A.parse('await hold'.split())['kind'] == 'hold'
    for bad in ('await', 'await soon', 'await mem x', 'await mem x =~ 1', 'await screen a',
                'await screen 1 2', 'await hold 3', 'await fire', 'await ticks'):
        try:
            A.parse(bad.split())
        except A.AwaitError:
            continue
        raise AssertionError('parsed %r' % bad)


def test_screen():
    # a key at 10 ms, a transition drawn 30..120 ms (frames 30 ms apart), then still
    v = View([(10, 'input', 0)] + [(t, 'frame', t) for t in (30, 60, 90, 120)])
    v.run(10)
    took = wait('await screen', v)
    assert v.now >= 120 + A.QUIET_MS and v.now < 120 + A.QUIET_MS + A.POLL_MS, v.now
    assert took < 400, took
    # no change since the input: a timeout that says so
    v = View([(10, 'input', 0)])
    v.run(10)
    fails('await screen within 300', v, 'no change since the input at 10 ms')
    # a frame before the input does not count; one after it does
    v = View([(5, 'frame', 1), (10, 'input', 0), (400, 'frame', 2)])
    v.run(10)
    wait('await screen', v)
    assert v.now >= 400 + A.QUIET_MS, v.now
    # a pause inside a transition longer than QUIET: a short window resolves early, a long one
    # waits it out (the stock title animation)
    ev = [(10, 'input', 0), (20, 'frame', 1), (1000, 'frame', 2), (1030, 'frame', 3)]
    v = View(ev)
    v.run(10)
    wait('await screen', v)
    assert v.now < 1000, v.now
    v = View(ev)
    v.run(10)
    wait('await screen 1200', v)
    assert v.now >= 1030 + 1200, v.now
    # a multi-detent turn that spans > QUIET: an intermediate frame does not let await return
    # before the final detent's frame after t0 has rendered and settled
    v = View([(10, 'input', 0), (50, 'frame', 1), (365, 'frame', 2)])
    v.run(350)
    wait('await screen', v)
    assert v.now >= 365 + A.QUIET_MS, v.now
    # never still: a timeout naming the changes
    v = View([(10, 'input', 0)] + [(t, 'frame', t) for t in range(20, 3000, 100)])
    v.run(10)
    fails('await screen 250 within 1000', v, 'never still 250 ms')


def test_marks():
    # the first input since the last await is the baseline: a FUNC + key combo
    v = View([(10, 'input', 0), (50, 'input', 0), (60, 'frame', 1), (110, 'input', 0)])
    v.run(120)
    a = A.Await(A.parse('await screen'.split()), v)
    assert a.base_ms == 10 and a.input
    # consumed: the next await starts from its own start
    a = A.Await(A.parse('await screen'.split()), v)
    assert not a.input and a.base_frames == 1


def test_leds_still():
    v = View([(10, 'input', 0), (40, 'led', 0), (140, 'led', 0)])
    v.run(10)
    wait('await leds', v)
    assert v.now >= 140 + A.QUIET_MS
    # still: from the input (a key that changes nothing still waits QUIET after it)
    v = View([(10, 'input', 0)])
    v.run(12)
    wait('await still', v)
    assert v.now >= 10 + A.QUIET_MS, v.now
    # still with no input: QUIET from its start (a frame drawn a tick after a state)
    v = View([(5, 'frame', 1), (1030, 'frame', 2)])
    v.run(1000)
    wait('await still', v)
    assert v.now >= 1030 + A.QUIET_MS, v.now
    # still: a change during it restarts the window
    v = View([(10, 'input', 0), (200, 'frame', 1), (300, 'led', 0)])
    v.run(10)
    wait('await still 250', v)
    assert v.now >= 300 + 250, v.now


def test_mem_fire_ticks():
    v = View([(300, 'mem', ('open_', 1))], {'open_': 0})
    wait('await mem open_ == 1', v)
    assert 300 <= v.now < 300 + A.POLL_MS + 1, v.now
    v = View([], {'x': -1})
    wait('await mem x.b == 255', v)             # == compares the raw bytes: -1 is 0xff
    wait('await mem x.b == -1', v)
    wait('await mem x.w < 0', v)                # ordered: signed
    wait('await mem x & 0x80', v)
    v = View([], {'sw_shown': 30})
    fails('await mem sw_shown == 0 within 100', v, 'sw_shown+0 = 30')
    v = View([(100, 'fire', (1, 4)), (200, 'fire', (0, 5)), (300, 'fire', (0, 6))])
    wait('await fire 0 6', v)
    assert v.now >= 300
    v = View([(100, 'fire', (1, 4))])
    fails('await fire 0 within 500', v, 'of tracks [1]')
    v = View([(10, 'input', 0), (12, 'key', (42, 1)), (410, 'key', (42, 9))])
    v.run(10)
    wait('await hold', v)
    assert 410 <= v.now < 410 + A.POLL_MS + 1, v.now
    v = View([(10, 'input', 0), (12, 'key', (42, 1)), (110, 'key', (42, 16))])
    v.run(10)
    fails('await hold within 300', v, '[(42, 1), (42, 16)]')
    v = View([(t, 'tick', 0) for t in (33, 66, 99)])
    wait('await ticks 2', v)
    assert 66 <= v.now < 99, v.now


def test_key_after_zero():
    k = A.key_after_zero
    assert k('tap YES') == 'tap YES 100 0'
    assert k('tap YES 50') == 'tap YES 50 0'
    assert k('tap YES 50 200') == 'tap YES 50 200'
    assert k('press T1') == 'press T1 0'
    assert k('release FUNC 300') == 'release FUNC 300'
    assert k('turn A +1') == 'turn A +1 0'
    assert k('turn A +1 60') == 'turn A +1 60'
    assert k('wait 300') == 'wait 300'
    assert k('snap x') == 'snap x'


if __name__ == '__main__':
    for name, f in sorted(globals().items()):
        if name.startswith('test_'):
            f()
    print('awaits: OK')
