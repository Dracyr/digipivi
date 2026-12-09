#!/usr/bin/env python3
"""pvpunch's effects in digiemu (DN mk1 1.44), fire by fire, against the engine (src/punch.c).

    DNOS=1.44 ref/digiemumac/.venv/bin/python tools/punchcheck.py FOLDER [SCENARIO ...] [--json DIR]

FOLDER: a settled fwcheck work folder of a build with pvpunch (the release, or pvpunch
alone). Per scenario a fresh session: MIDI track 5 (t 4) gets note trigs on steps 0 4 8 12
(notes 60 62 64 65, 16 steps) and MIDI channel 1 (the factory's MIDI tracks are off: no
note-ons); PLAY once seq-events has read that (two UI ticks); 12 steps later the scenario's
effects go on (punch_want, the track mask tracks 1 and 5, its settings: written as the UI
task would), off 21 steps after; STOP 9 steps after that (~2, 3.5, 1.5 s at the factory's
90 BPM; counted in steps, so every run's window holds the same steps).
Recorded per fire: the real step and the step read (both fires), whether the transport
plays, the synth event (notes, velocity, locks), the MIDI payload (notes, velocity) and the
MIDI engine's messages (0x400f3e70).

The model replays the recorded real steps through the host build of punch.c
(tools/test_punch.py), with punch_want changed when the run changed it and seq-events' part
in between (a generated trig plays the track's NOTE; a forced condition asks with
probability 100; velocity clamped). The run must match it: the step read at every fire of
every track; track 1's synth events (read step, notes, velocity, our locks); track 5's MIDI
payloads and the note-ons sent. Outside the window and on every other track the run must
equal the same build's run with no effect (a baseline per setup), timestamps aside.
Exit 1 on any difference. Ported from the punch-fx spike (pfxfx.py, pfxreport.py).
"""
import json, os, struct, sys
here = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, here)
import snapcompare as sc
import keyscript
import test_punch as T
from livecheck import symbols
from unicorn import UC_HOOK_CODE
from unicorn.m68k_const import (UC_M68K_REG_A7, UC_M68K_REG_D2, UC_M68K_REG_D3, UC_M68K_REG_D4,
                                UC_M68K_REG_D5, UC_M68K_REG_D0, UC_M68K_REG_A2, UC_M68K_REG_A5)

S_ENTRY, S_READ, S_EVENT = 0x4009451e, 0x4009453a, 0x4009482c     # synth fire: entry, past the step load, event built
M_ENTRY, M_READ, M_PAYLOAD = 0x400948c0, 0x400948dc, 0x40094bd8   # MIDI fire
MIDI_SEND, PATDATA_PP, TRANSPORT = 0x400f3e70, 0x4138f214, 0x4138f208
MIDI_EN, MIDI_CHAN = 0x419c5b10, 0x419c5b30 + 26   # MIDI track i: enable bit 0x419c5b10[186 + i], s8 channel
ON_STEPS, OFF_STEPS, STOP_STEPS = 12, 21, 9   # PLAY -> effects on -> off -> STOP
MASK = 0x11                             # the track mask in the runs: tracks 1 and 5
MIDI_T, MIDI_STEPS, MIDI_NOTES = 4, (0, 4, 8, 12), (60, 62, 64, 65)
DUB, DEV = 74, 23                       # the glue's slots (mods/pvpunch/glue.c)
CONF_AT = {'tracks': (0, '>B'), 'gate_pattern': (4, '>H')}   # struct punch_conf (src/punch.h)

(REPEAT, FRAGMENT, REVERSE, HALF, GATE, THIN, THICKEN, COND,
 OCT_UP, OCT_DOWN, CAMELOT, SCALE, HARMONIZE, VRAMP, DUBT, DEVICE) = range(16)
B = T.B
SCENARIOS = {
    'off': 0, 'repeat': B(REPEAT), 'fragment': B(FRAGMENT), 'reverse': B(REVERSE), 'half': B(HALF),
    'repeat+half': B(REPEAT, HALF), 'fragment+reverse': B(FRAGMENT, REVERSE),
    'gate': B(GATE), 'gate2': B(GATE), 'thin': B(THIN), 'thicken': B(THICKEN), 'thin+thicken': B(THIN, THICKEN),
    'cond': B(COND), 'octup': B(OCT_UP), 'octdown': B(OCT_DOWN), 'octboth': B(OCT_UP, OCT_DOWN),
    'camelot': B(CAMELOT), 'camelot-down': B(CAMELOT, OCT_DOWN), 'scale': B(SCALE),
    'harmonize': B(HARMONIZE), 'vramp': B(VRAMP), 'dub': B(DUBT), 'device': B(DEVICE),
}
CONF = {'gate2': {'gate_pattern': 0x0f0f}}   # gate's default 0x3333 keeps every stored trig here


def s8(b):
    return b - 256 if b > 127 else b


def setup(uc, pt, name):
    tr = pt + 976 * MIDI_T
    for st, n in zip(MIDI_STEPS, MIDI_NOTES):
        w = struct.unpack('>H', bytes(uc.mem_read(tr + 2 * st, 2)))[0]
        uc.mem_write(tr + 2 * st, struct.pack('>H', w | 1))
        uc.mem_write(tr + 0x1c0 + 8 * st, bytes([n, 0, 0, 0, 0, 0, 0, 0]))
    uc.mem_write(tr + 0x3c5, struct.pack('>h', 16))
    en = MIDI_EN + 4 * 186
    uc.mem_write(en, struct.pack('>I', struct.unpack('>I', bytes(uc.mem_read(en, 4)))[0] | 1))
    uc.mem_write(MIDI_CHAN, bytes([0]))
    if name == 'cond':                  # track 1: every trig fails its probability
        uc.mem_write(pt + 0x3c8, bytes([0]))


def run(folder, sym, name, want):
    """-> the run's record; want None: no effect (the baseline)"""
    s = sc.session(folder)
    uc = s.m.uc
    rd = lambda a, n: bytes(uc.mem_read(a, n))
    R = uc.reg_read
    u32 = lambda a: struct.unpack('>I', rd(a, 4))[0]
    fires, sev, mpay, msgs, wants, pend = [], [], [], [], [], {}

    def hook(addr, fn):
        uc.hook_add(UC_HOOK_CODE, lambda *a: fn(), begin=addr, end=addr)

    def entry(kind):
        def f():
            t, _pt, _x, st = struct.unpack('>4I', rd(R(UC_M68K_REG_A7) + 4, 16))
            pend[kind] = (t, st)
        return f

    def read(kind, reg):
        def f():
            t, st = pend.get(kind, (None, None))
            fires.append((s.ms, t, st, R(reg), u32(TRANSPORT) == 1))
        return f
    hook(S_ENTRY, entry('s')); hook(S_READ, read('s', UC_M68K_REG_D3))
    hook(M_ENTRY, entry('m')); hook(M_READ, read('m', UC_M68K_REG_D2))

    def locks(lst):
        if not 0x40000000 <= lst < 0x48000000:
            return []
        return [list(struct.unpack('>Hh', rd(lst + 0x14 + 8 * i, 4))) for i in range(min(u32(lst + 8), 79))]

    def synth_event():
        a2 = R(UC_M68K_REG_A2)
        sev.append((s.ms, R(UC_M68K_REG_D4), R(UC_M68K_REG_D3), list(rd(a2 + 0x18, min(u32(a2 + 0x14), 8))),
                    struct.unpack('>H', rd(a2 + 0x10, 2))[0] >> 8, locks(R(UC_M68K_REG_D5))))
    hook(S_EVENT, synth_event)

    def midi_payload():
        if R(UC_M68K_REG_D0):
            a5 = R(UC_M68K_REG_A5)
            mpay.append((s.ms, u32(a5 + 4) + 4, list(rd(a5 + 20, min(u32(a5 + 16), 8))), u32(a5 + 32)))
    hook(M_PAYLOAD, midi_payload)

    def midi_send():
        sp = R(UC_M68K_REG_A7)
        n, p = u32(sp + 4), u32(sp + 8)
        if 0 < n <= 8:
            msgs.append((s.ms, rd(p, n).hex()))
    hook(MIDI_SEND, midi_send)

    pt = u32(PATDATA_PP)
    setup(uc, pt, name)
    tracks = {}
    for t in (0, MIDI_T):
        tr = pt + 976 * t
        tracks[t] = {'words': list(struct.unpack('>64H', rd(tr, 128))), 'notes': list(rd(tr + 0x1c0, 512)),
                     'vel': list(rd(tr + 0x80, 64)), 'def': list(rd(tr + 0x3c0, 3)), 'root': rd(tr + 0x3cb, 1)[0],
                     'len': struct.unpack('>h', rd(tr + 0x3c5, 2))[0], 'cond': list(rd(tr + 0x140, 64)),
                     'prob': rd(tr + 0x3c8, 1)[0]}
    keyscript.run(s, sym, 'await ticks 2\ntap PLAY')     # seq-events has read the track's new data
    play = s.ms
    keyscript.run(s, sym, 'steps %d' % ON_STEPS)
    on = s.ms
    if want is not None:
        uc.mem_write(sym['punch_conf'] + CONF_AT['tracks'][0], bytes([MASK]))
        for k, v in CONF.get(name, {}).items():
            off, fmt = CONF_AT[k]
            uc.mem_write(sym['punch_conf'] + off, struct.pack(fmt, v))
        uc.mem_write(sym['punch_want'], struct.pack('>H', want))
        wants.append((s.ms, want))
    keyscript.run(s, sym, 'steps %d' % OFF_STEPS)
    off = s.ms
    if want is not None:
        uc.mem_write(sym['punch_want'], struct.pack('>H', 0))
        wants.append((s.ms, 0))
    keyscript.run(s, sym, 'steps %d' % STOP_STEPS)
    stop = s.ms         # STOP goes in now (keys need no after-time): its re-arm can come at this
                        # very ms, so the hooks keep times unrounded and the window ends before it
    keyscript.run(s, sym, 'tap STOP\nawait still')
    s.close()
    return {'fires': fires, 'synth': sev, 'midi': mpay, 'msgs': msgs, 'halted': s.halted, 'tracks': tracks,
            'per_track': rd(pt + 0x16111, 1)[0] == 1, 'master': struct.unpack('>h', rd(pt + 0x1610c, 2))[0],
            'wants': wants, 'play': play, 'on': on, 'off': off, 'stop': stop}


def model(g, rec, name):
    """-> per fire (ms, t, real, read, fires, notes, velocity, our locks)"""
    g.punch_init()
    g.punch_reset()
    g.conf.dub_slot, g.conf.dev_slot = DUB, DEV
    g.conf.tracks = MASK
    for k, v in CONF.get(name, {}).items():
        setattr(g.conf, k, v)
    trk = {int(k): v for k, v in rec['tracks'].items()}
    wants, out, want = list(rec['wants']), [], 0
    for ms, t, real, _got, playing in rec['fires']:
        while wants and wants[0][0] <= ms:
            want = wants.pop(0)[1]
        g.want.value = want
        tr = trk.get(t)
        if not playing:
            g.punch_stop()
            out.append((ms, t, real, real, None, None, None, None))
            continue
        length = tr['len'] if tr and rec['per_track'] else rec['master'] if not rec['per_track'] else 64
        read = g.punch_step(t, real, length if 1 <= length <= 64 else 64)
        if tr is None:                  # a track we keep no data of: its read only
            out.append((ms, t, real, read, None, None, None, None))
            continue
        word = tr['words'][read]
        w1 = g.punch_word(t, word, 1)
        fire = not (w1 & 4) and (w1 & 3) != 0
        if s8(tr['cond'][read]) != -1:
            fire = None                 # a trig condition decides (none in these runs)
        elif fire and tr['prob'] < 100 and g.punch_cond(t, -1) != 1:
            fire = False
        w2 = g.punch_word(t, word, 0)
        notes = None
        if fire and (w2 & 1):
            raw = bytes(tr['notes'][8 * read:8 * read + 8])
            if not (word & 1):          # generated: seq-events gives it the track's NOTE
                raw = bytes([tr['def'][0]] + [0] * 7)
            p = g.punch_notes(t, raw, tr['root'])
            b = [p[i] for i in range(8)] if p else [s8(x) for x in raw]
            notes = [] if b[0] < 0 else [n for n in [b[0]] + [b[0] + d for d in b[1:] if d != 0] if 0 <= n <= 127]
            if not notes:
                fire = False            # the fire drops a note trig with no note
        vel = s8(tr['vel'][read])
        vel = max(0, min(127, g.punch_velocity(t, tr['def'][1] if vel == -1 else vel)))
        ours = [[slot, g.punch_lock(t, slot, -1)] for slot in (DUB, DEV) if g.punch_lock(t, slot, -1) != -1]
        out.append((ms, t, real, read, fire, notes, vel, ours))
    return out


def first_diff(got, want):
    return next(((i, a, b) for i, (a, b) in enumerate(zip(got, want)) if a != b), (len(got), len(want)))


def check(g, name, mod, base):
    res = []
    m = model(g, mod, name)
    wrong = [(f[0], f[1], f[2], f[3], x[3]) for f, x in zip(mod['fires'], m) if f[3] != x[3]]
    res.append(('reads = model (%d fires)' % len(m), not wrong and len(m) == len(mod['fires']), wrong[:6]))
    exp = [[x[3], x[5], x[6], x[7]] for x in m if x[1] == 0 and x[4]]
    got = [[st, n, v, [p for p in lk if p[0] in (DUB, DEV)]] for ms, t, st, n, v, lk in mod['synth']
           if t == 0 and mod['play'] <= ms < mod['stop']]
    res.append(('synth T1 events = model (%d)' % len(exp), got == exp, first_diff(got, exp)))
    exp_m = [[x[5], x[6]] for x in m if x[1] == MIDI_T and x[4]]
    got_m = [[n, v] for ms, t, n, v in mod['midi'] if t == MIDI_T and mod['play'] <= ms < mod['stop']]
    res.append(('MIDI T5 payloads = model (%d)' % len(exp_m), got_m == exp_m, first_diff(got_m, exp_m)))
    on = [bytes.fromhex(h) for ms, h in mod['msgs'] if mod['play'] <= ms < mod['stop'] + 300]
    non = [b[1] for b in on if len(b) == 3 and b[0] & 0xf0 == 0x90 and b[2]]
    res.append(('MIDI note-ons sent = payload notes (%d)' % len(non), non == [n for a, _v in got_m for n in a],
                non[:12]))
    key = lambda f: (f[1], f[2], f[3])
    outside = lambda r: [key(f) for f in r['fires'] if not (r['on'] <= f[0] < r['off'] + 600) or f[1] not in (0, MIDI_T)]
    res.append(('outside the window, other tracks: reads as with no effect',
                outside(mod) == outside(base), (len(outside(mod)), len(outside(base)))))
    ev = lambda r: [e[1:5] for e in r['synth'] if e[1] != 0]
    res.append(('other synth tracks: events as with no effect (%d)' % len(ev(mod)), ev(mod) == ev(base), None))
    t1 = [x for x in m if x[1] == 0 and mod['on'] <= x[0] < mod['off']]
    summary = ' '.join(('%d' % x[2] if x[2] == x[3] else '%d>%d' % (x[2], x[3])) +
                       ('[%s]' % ','.join(map(str, x[5])) if x[5] else '') for x in t1[:16])
    return res, summary


def main():
    args = sys.argv[1:]
    jdir = None
    if '--json' in args:
        i = args.index('--json')
        jdir = args[i + 1]
        del args[i:i + 2]
        os.makedirs(jdir, exist_ok=True)
    folder, names = args[0], args[1:] or list(SCENARIOS)
    sym = symbols(folder)
    g = T.load()
    bases, bad, fires = {}, 0, 0
    for name in names:
        setup_kind = 'cond' if name == 'cond' else 'plain'
        if setup_kind not in bases:
            bases[setup_kind] = run(folder, sym, name, None)
        mod = run(folder, sym, name, SCENARIOS[name])
        if jdir:
            json.dump({'mod': mod, 'base': bases[setup_kind]}, open(os.path.join(jdir, name + '.json'), 'w'))
        res, summary = check(g, name, mod, bases[setup_kind])
        fails = [r for r in res if not r[1]]
        bad += bool(fails) or bool(mod['halted'])
        fires += len(mod['fires'])
        print('%-17s %s  T1: %s' % (name, 'ok' if not fails and not mod['halted'] else 'FAIL', summary))
        for label, ok, info in res:
            if not ok:
                print('    FAIL %s: %s' % (label, info))
        if mod['halted']:
            print('    halted: %s' % mod['halted'])
    print('%s: %d scenarios, %d fires against the model' % ('FAILED' if bad else 'OK', len(names), fires))
    sys.exit(1 if bad else 0)


if __name__ == '__main__':
    main()
