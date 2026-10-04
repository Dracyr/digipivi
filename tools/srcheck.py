#!/usr/bin/env python3
"""Shift-register test on the emulator: does each loop fire what tools/live_ref.py predicts?

    DNOS=1.44 ref/digiemumac/.venv/bin/python tools/srcheck.py FOLDER SCRIPT [TRACK_LEN] [--pitch]

FOLDER is a settled live-euclid-srtest (or, with --pitch, live-euclid-pitchtest)
build: track 1 preset to boolean mode, part 2 heard, source = a 16-bit register
at seed 12345, probability 128, over the whole track (pitch: PTCH on,
pentatonic). Hooks the step-fire gate (1.44 0x40094594), splits track 1's
fires into loops (a wrap = a smaller step) and compares each loop with the
model. Step 0 of the first loop is prepared before the mod's masks exist and
is left out.

--pitch also captures the note each event plays (0x4009480a: notes at
a2+0x18) and, at that moment, the engine's quantizer (live_tracks[0].pq,
symbol from the .syx.map.json: scale, root, base, modal, fifths, range, ...,
kmask) and the track's NOTE and keyboard bytes (track_t + 0x3c0, 0x3cb,
0x3ce). A generated trig's note is checked against the model's note for
that loop under the quantizer read then (the register and contour carry
from loop to loop under the quantizer last seen in each loop), so NOTE,
FIFT, SCAL and keyboard changes in the script are modelled, and the engine's
root/base are checked against the NOTE/keyboard rule (live_ref.Track.apply_key).
Steps with a stored note trig keep their own notes and are left out.

The script may hold `poke T OFF VAL` lines (hex): write byte VAL at track
T's track_t + OFF (e.g. `poke 0 3ce 02`: keyboard SCALE PHRY), since the
emulator's KEYBOARD page does not take encoder turns.

With --png DIR every snap is written as a panel PNG.
"""
import glob, json, os, struct, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import snapcompare as sc
import live_ref as L
import pitch_ref as Q
from emu import fwcompare as fc, panel
from emu.session import run_script
from unicorn import UC_HOOK_CODE
from unicorn.m68k_const import UC_M68K_REG_D3, UC_M68K_REG_D4, UC_M68K_REG_A2

# DNOS=1.44: the step-fire code is 0x20 higher and RAM globals 0x1000 higher (dn1_144.h)
_D144 = os.environ.get('DNOS') == '1.44'
PASSED_143 = 0x40094574 + (0x20 if _D144 else 0)
EVENT_143 = 0x400947ea + (0x20 if _D144 else 0)          # the event is built: notes at a2 + 0x18
PATDATA_PP_143 = 0x4138e214 + (0x1000 if _D144 else 0)
LT_PQ = 216                                               # struct live_track: pq (m68k)


def symbols(folder):
    syx = glob.glob(os.path.join(folder, '*.syx'))[0]
    for p in (syx + '.map.json', os.path.join(os.path.dirname(__file__), '..', 'out', os.path.basename(syx) + '.map.json')):
        if os.path.exists(p):
            return {k: int(v, 16) for k, v in json.load(open(p)).items() if isinstance(v, str) and v.startswith('0x')}
    return {}


def preset(pitch):
    tr = L.Track(0)
    tr.p[L.ON] = 1
    tr.p[L.MODE] = 1
    tr.p[L.LISTEN] = 1
    tr.parts[1].sr = True
    tr.p[L.SR_LEN] = 16
    tr.p[L.SR_SEED] = 12345
    tr.p[L.SR_PROB] = 128
    tr.p[L.PITCH] = int(pitch)
    if pitch:
        tr.p[L.P_SCALE] = 4
    return tr


def expected(track_len, loops, pitch=False):
    """-> per loop the fired steps (and, pitch, the notes under the preset's quantizer)."""
    tr = preset(pitch)
    sr = L.new_sr(tr.p)
    contour = (0, 0)
    out, notes = [], []
    for _ in range(loops):
        pat = tr.loop_pattern(sr, track_len)
        out.append([i for i, v in enumerate(pat) if v])
        ns, sr, contour = tr.loop_notes(sr, contour, track_len)
        notes.append(ns)
    return (out, notes) if pitch else out


def qcfg_of(pq):
    """struct pitch_cfg bytes -> pitch_ref.Cfg"""
    v = struct.unpack('>14bH', pq)
    return Q.Cfg(scale=v[0], root=v[1], base=v[2], modal=v[3], fifths=v[4], range=v[5], mode=v[6], ibits=v[7],
                 delta=v[8], rho=v[9], window=v[10], anchor=v[11], invert=v[12], stretch=v[13], kmask=v[14])


def loop_notes(q, sr, contour, track_len):
    tr = preset(True)
    tr.qcfg = lambda: q
    return tr.loop_notes(sr, contour, track_len)


def parse(text):
    """-> [('keys', steps) | ('poke', t, off, val)]"""
    out, cur = [], []
    for line in text.splitlines():
        tok = line.split()
        if tok and tok[0] == 'poke':
            out.append(('keys', fc.parse_script('\n'.join(cur))))
            cur = []
            out.append(('poke', int(tok[1]), int(tok[2], 16), int(tok[3], 16)))
        else:
            cur.append(line)
    out.append(('keys', fc.parse_script('\n'.join(cur))))
    return out


PNG = None
if '--png' in sys.argv:                 # --png DIR: every snap as a panel PNG
    i = sys.argv.index('--png')
    PNG = sys.argv[i + 1]
    del sys.argv[i:i + 2]

if __name__ == '__main__':
    pitch = '--pitch' in sys.argv
    args = [a for a in sys.argv[1:] if a != '--pitch']
    folder, script = args[:2]
    track_len = int(args[2]) if len(args) > 2 else 64
    sym = symbols(folder)
    s = sc.session(folder)
    uc = s.m.uc
    rd = lambda a, n: bytes(uc.mem_read(a, n))
    pat = struct.unpack('>I', rd(PATDATA_PP_143, 4))[0]
    fires = []

    def hook(uc_, addr, size, ud):
        if uc_.reg_read(UC_M68K_REG_D4) & 0xff == 0:
            fires.append((round(s.ms), uc_.reg_read(UC_M68K_REG_D3) & 0xff))
    uc.hook_add(UC_HOOK_CODE, hook, begin=PASSED_143, end=PASSED_143)
    played = []                 # (fire index, first note, pq bytes, NOTE, kb root, kb scale)

    def ev_hook(uc_, addr, size, ud):
        if uc_.reg_read(UC_M68K_REG_D4) & 0xff == 0:
            a2 = uc_.reg_read(UC_M68K_REG_A2)
            pq = rd(sym['live_tracks'] + LT_PQ, 16) if 'live_tracks' in sym else None
            kb = rd(pat + 0x3c0, 16)
            played.append((len(fires) - 1, rd(a2 + 0x18, 1)[0], pq, kb[0], kb[0xb], struct.unpack('b', kb[0xe:0xf])[0]))
    uc.hook_add(UC_HOOK_CODE, ev_hook, begin=EVENT_143, end=EVENT_143)
    marks = []
    for part in parse(open(script).read()):
        if part[0] == 'keys':
            marks += run_script(s, part[1])
        else:
            _, t, off, val = part
            uc.mem_write(pat + 976 * t + off, bytes([val]))
            print('poke track %d +0x%x = 0x%02x at %.0f ms' % (t + 1, off, val, s.ms))
    stored = {i for i in range(64) if struct.unpack('>H', rd(pat + 2 * i, 2))[0] & 1}
    if PNG:
        os.makedirs(PNG, exist_ok=True)
        for label, ms in marks:
            fb = s.screen_at(ms)
            if fb is not None:
                panel.write_png(fb, os.path.join(PNG, label + '.png'), 3)
    s.close()
    loops, cur, last = [], [], -1
    for ms, step in fires:
        if step < last and cur:
            loops.append(cur)
            cur = []
        cur.append(step)
        last = step
    if cur:
        loops.append(cur)
    want = expected(track_len, len(loops))
    ok = True
    for i, (got, w) in enumerate(zip(loops, want)):
        g = sorted(set(got) - ({0} if i == 0 else set()))
        w2 = sorted(set(w) - ({0} if i == 0 else set()))
        complete = i < len(loops) - 1          # the last loop is cut by STOP
        if not complete:
            w2 = [x for x in w2 if x <= max(got)]
        match = g == w2
        ok &= match
        print('loop %d: %s  fired %s' % (i, 'MATCH' if match else 'DIFFERS', g))
        if not match:
            print('        model  %s' % w2)
    if pitch:
        loop_of, k, last = [], 0, -1
        for _, step in fires:
            if step < last:
                k += 1
            loop_of.append(k)
            last = step
        # the quantizer last seen in each loop carries the contour to the next one
        last_q = {}
        for idx, note, pq, *_ in played:
            if idx >= 0:
                last_q[loop_of[idx]] = pq
        tr0 = preset(True)
        starts = [(L.new_sr(tr0.p), (0, 0))]
        qprev = tr0.qcfg()
        for k in range(max(loop_of) + 1 if loop_of else 0):
            q = qcfg_of(last_q[k]) if k in last_q else qprev
            qprev = q
            _, sr2, c2 = loop_notes(q, starts[k][0], starts[k][1], track_len)
            starts.append((sr2, c2))
        good = bad = keybad = keychg = 0
        sample, seen_q, prev_in = [], [], None
        for idx, note, pq, nt, kroot, kscale in played:
            if idx < 0:
                continue
            k, step = loop_of[idx], fires[idx][1]
            q = qcfg_of(pq)
            tk = preset(True)
            tk.p[L.P_SCALE] = q.scale
            tk.set_note(nt)
            tk.set_kbd(kscale, kroot)
            now_in = (q.scale, nt, kroot, kscale)
            if (tk.p[L.P_ROOT], tk.p[L.P_BASE], tk.kmask()) != (q.root, q.base, q.kmask):
                # the engine follows NOTE/keyboard at its next UI tick: an event right
                # after the bytes changed may still carry the old key (counted apart)
                if prev_in is not None and now_in != prev_in:
                    keychg += 1
                else:
                    keybad += 1
            prev_in = now_in
            key = (q.scale, q.root, q.base, q.fifths, q.kmask, nt, kroot, kscale)
            if not seen_q or seen_q[-1][2:] != key:
                seen_q.append((k, step) + key)
            if step in stored or (k == 0 and step == 0):
                continue
            m = loop_notes(q, starts[k][0], starts[k][1], track_len)[0][step]
            if note == m:
                good += 1
            else:
                bad += 1
                if len(sample) < 12:
                    sample.append((k, step, note, m))
        print('quantizer seen (loop, step, scale, root, base, fifths, kmask, NOTE, kb root, kb scale):')
        for x in seen_q:
            print('   ', x)
        print('notes: %d generated trigs played the model note, %d did not; engine root/base/kmask off the '
              'NOTE/keyboard rule at %d events (+%d right after a NOTE/keyboard change, before the engine\'s '
              'next UI tick); stored-trig steps left out: %s' % (good, bad, keybad, keychg, sorted(stored)))
        if sample:
            print('  differ (loop, step, played, model): %s' % sample)
        ok &= bad == 0 and good > 0 and keybad == 0
    distinct = len({tuple(sorted(set(l) - {0})) for l in loops[1:-1]})
    print('%s: %d loops, %d distinct full-loop patterns' % ('OK' if ok else 'FAILED', len(loops), distinct))
    sys.exit(0 if ok else 1)
