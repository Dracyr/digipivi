#!/usr/bin/env python3
"""Drive src/live.c the way the firmware will, and compare every step with tools/live_ref.py.

    python3 tools/test_live.py

Per scenario: track and part parameters and forced steps set at random,
live_tick at every step (the UI task runs far more often than steps), the
gate's two reads per step, loop wraps, and knob turns in the middle of a loop.
Each scenario also has a stored trig pattern (the step words the gate reads),
which changes while playing (live recording), and a TRIG mode (LP_TRIG).
Also 0.8's seed (taken at the first ON) and NOTE (root/base), and lepd.c's
project data on the host (version 2; 0.6/0.7 blocks load as they played).
Also cross-compiles live.c + parts.c + gen.c for the ColdFire.
"""
import ctypes
import os
import random
import subprocess
import sys
import tempfile

here = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, here)
import live_ref as L  # noqa: E402

SRC = os.path.join(here, '..', 'src')
FILES = ('live.c', 'parts.c', 'pitch.c', 'gen.c')


def load():
    out = os.path.join(tempfile.mkdtemp(), 'live.so')
    subprocess.check_call(['gcc', '-O2', '-Wall', '-Werror', '-shared', '-fPIC', '-o', out] +
                          [os.path.join(SRC, f) for f in FILES])
    g = ctypes.CDLL(out)
    g.live_init.argtypes = []
    g.live_set.argtypes = [ctypes.c_int] * 3
    g.live_set.restype = ctypes.c_int
    g.live_set_part.argtypes = [ctypes.c_int] * 4
    g.live_set_part.restype = ctypes.c_int
    g.live_force.argtypes = [ctypes.c_int] * 4
    g.live_tick.argtypes = [ctypes.POINTER(ctypes.c_int)]
    g.live_tick.restype = ctypes.c_uint
    g.live_gate.argtypes = [ctypes.c_int] * 3 + [ctypes.c_uint]
    g.live_gate.restype = ctypes.c_int
    g.live_combine.argtypes = [ctypes.c_int] * 3
    g.live_combine.restype = ctypes.c_int
    g.live_set_note.argtypes = [ctypes.c_int] * 2
    g.live_set_kbd.argtypes = [ctypes.c_int] * 3
    g.live_get.argtypes = [ctypes.c_int] * 2
    g.live_get.restype = ctypes.c_int
    g.live_note.argtypes = [ctypes.c_int] * 2
    g.live_note.restype = ctypes.c_int
    g.live_set_target.argtypes = [ctypes.c_int] * 3
    g.live_set_target.restype = ctypes.c_int
    g.live_set_offset.argtypes = [ctypes.c_int] * 3
    g.live_set_offset.restype = ctypes.c_int
    g.live_set_lock.argtypes = [ctypes.c_int] * 4
    g.live_set_lock.restype = ctypes.c_int
    g.live_current_mask.argtypes = [ctypes.c_int]
    g.live_current_mask.restype = ctypes.c_ulonglong
    g.live_set_stored.argtypes = [ctypes.c_int, ctypes.c_ulonglong]
    g.live_set_write.argtypes = [ctypes.c_int, ctypes.c_int]
    g.live_snapshot.argtypes = [ctypes.c_int, ctypes.POINTER(ctypes.c_ulonglong), ctypes.POINTER(ctypes.c_byte)]
    g.live_part_rows.argtypes = [ctypes.c_int, ctypes.POINTER(ctypes.c_ulonglong)]
    g.live_display_mask.argtypes = [ctypes.c_int]
    g.live_display_mask.restype = ctypes.c_ulonglong
    g.live_hits.argtypes = [ctypes.c_int]
    g.live_hits.restype = ctypes.c_int
    g.live_part_counts.argtypes = [ctypes.c_int, ctypes.POINTER(ctypes.c_int), ctypes.POINTER(ctypes.c_int)]
    return g


PART_FIELDS = {L.EN: 'enabled', L.PDENS: 'density', L.PLEN: 'length', L.PCLU: 'clustering',
               L.PROT: 'rotation', L.LOGIC: 'logic', L.INV: 'invert', L.SRC: 'sr'}


def scenario(g, rnd, fails):
    t = rnd.randint(0, 7)
    track_len = rnd.choice([16, 16, 32, 64, rnd.randint(1, 64)])
    lens = (ctypes.c_int * 8)(*([16] * 8))
    lens[t] = track_len
    g.live_init()
    g.live_tick(lens)
    tr = L.Track(t)

    def setp(i, v):
        tr.p[i] = g.live_set(t, i, v)

    def setpart(k, i, v):
        kept = g.live_set_part(t, k, i, v)
        setattr(tr.parts[k], PART_FIELDS[i], bool(kept) if i in (L.EN, L.INV) else kept)

    def force(k, s, state):
        g.live_force(t, k, s, state)
        b = 1 << s
        tr.parts[k].force_on &= ~b
        tr.parts[k].force_off &= ~b
        if state == 1:
            tr.parts[k].force_on |= b
        elif state == 0:
            tr.parts[k].force_off |= b

    def random_pitch():
        if rnd.random() < 0.2:                # the track's NOTE (the glue reads it every tick)
            note = rnd.choice([60, 48, 36, rnd.randint(0, 127)])
            g.live_set_note(t, note)
            tr.set_note(note)
            return
        if rnd.random() < 0.2:                # the keyboard's SCALE and ROOT (likewise)
            ks, kr = rnd.randint(-1, 34), rnd.randint(0, 127)
            g.live_set_kbd(t, ks, kr)
            tr.set_kbd(ks, kr)
            return
        i = rnd.choice([L.P_MODE, L.P_SCALE, L.P_ROOT, L.P_BASE, L.P_MODAL, L.P_FIFTHS, L.P_RANGE, L.P_IBITS,
                        L.P_DELTA, L.P_RHO, L.P_WINDOW, L.P_ANCHOR])
        setp(i, {L.P_MODE: rnd.randint(0, 1), L.P_SCALE: rnd.randint(0, 8), L.P_ROOT: rnd.randint(0, 11),
                 L.P_BASE: rnd.choice([24, 36, 48, 60, 72]), L.P_MODAL: rnd.randint(0, 6),
                 L.P_FIFTHS: rnd.randint(-6, 6), L.P_RANGE: rnd.choice([12, 24, 36, 48, rnd.randint(1, 60)]),
                 L.P_IBITS: rnd.randint(1, 6), L.P_DELTA: rnd.randint(0, 16), L.P_RHO: rnd.randint(0, 16),
                 L.P_WINDOW: rnd.randint(0, 2), L.P_ANCHOR: rnd.choice([0, 0, 1, 2, 3, 5])}[i])
        if i == L.P_SCALE:
            tr.apply_key()

    def offset(k, v):
        tr.koff[k] = g.live_set_offset(t, k, v)

    def lock(k, s, v):
        tr.locks[k][s] = g.live_set_lock(t, k, s, v)

    def random_offsets():
        r = rnd.random()
        if r < 0.3:
            k = rnd.randint(0, L.KN - 1)
            f = rnd.choice([L.DENS, L.CLU, L.ROT, L.LISTEN] + [L.part_field(pt, q) for pt in range(4)
                                                      for q in (L.PDENS, L.PLEN, L.PCLU, L.PROT)])
            assert g.live_set_target(t, k, f) == f
            tr.target[k] = f
        elif r < 0.6:
            offset(rnd.randint(0, L.KN - 1), rnd.choice([0, rnd.randint(-127, 127), rnd.randint(-20, 20),
                                                         rnd.randint(0, 4)]))
        else:
            k = rnd.randint(0, L.KN - 1)
            v = rnd.choice([L.NOLOCK, 0, rnd.randint(-127, 127), rnd.randint(-16, 16), rnd.randint(0, 4)])
            lock(k, rnd.randint(0, track_len - 1), v)

    def random_knob():
        if rnd.random() < 0.3:
            random_offsets()
            return
        if rnd.random() < 0.25 and tr.p[L.PITCH]:
            random_pitch()
            return
        if rnd.random() < 0.4:
            i = rnd.choice([L.MODE, L.LISTEN, L.DENS, L.CLU, L.ROT, L.TRIG])
            setp(i, {L.MODE: rnd.randint(0, 1), L.LISTEN: rnd.randint(0, 3), L.DENS: rnd.randint(0, 256),
                     L.CLU: rnd.randint(0, 256), L.ROT: rnd.randint(-40, 40), L.TRIG: rnd.randint(-1, 4)}[i])
        else:
            i = rnd.choice(list(PART_FIELDS))
            setpart(rnd.randint(0, 3), i, {L.EN: rnd.randint(0, 1), L.PDENS: rnd.randint(-256, 256),
                                           L.PLEN: rnd.randint(-1280, 1280), L.PCLU: rnd.randint(-256, 256),
                                           L.PROT: rnd.randint(-40, 40), L.LOGIC: rnd.randint(0, 6),
                                           L.INV: rnd.randint(0, 1), L.SRC: rnd.randint(-1, 3)}[i])

    setp(L.ON, 1)
    if rnd.random() < 0.5:                    # 0.8's default is LOCKED: boolean half the time
        setp(L.MODE, 1)
    if rnd.random() < 0.8:
        setp(L.TRIG, rnd.randint(0, 3))
    # the stored note trigs (bit 0 of each step word; other bits are noise the gate must ignore)
    dens = rnd.choice([0.0, 0.1, 0.25, 0.5, 0.9])
    stored = [1 if rnd.random() < dens else 0 for _ in range(64)]
    noise = [rnd.randint(0, 0xffff) & ~1 for _ in range(64)]

    def push_stored():                        # the glue reads the step words every UI tick
        g.live_set_stored(t, sum(b << s for s, b in enumerate(stored)))
        tr.stored = list(stored)
    push_stored()
    if rnd.random() < 0.3:
        setp(L.LEN, rnd.randint(1, 64))
    for _ in range(rnd.randint(2, 14)):
        random_knob()
    for _ in range(rnd.randint(0, 4)):
        force(rnd.randint(0, 3), rnd.randint(0, 63), rnd.choice([1, 0, -1]))
    if rnd.random() < 0.6:
        for _ in range(rnd.randint(1, 12)):
            random_offsets()
    if rnd.random() < 0.6:
        setp(L.PITCH, rnd.choice([L.PITCH_TRIG, L.PITCH_REPL]))
        for _ in range(rnd.randint(0, 6)):
            random_pitch()
    if rnd.random() < 0.5:
        setp(L.SR_LEN, rnd.randint(1, 32))
        setp(L.SR_SEED, rnd.choice([rnd.randint(-40000, 40000), rnd.randint(1, 2 ** 31 - 1)]))
        setp(L.SR_PROB, rnd.choice([0, 64, 128, 200, 256]))
    g.live_tick(lens)

    # the page's part counts: each part's length and Euclid pulses
    wl, wp = tr.counts(track_len)
    cl, cp = (ctypes.c_int * 4)(), (ctypes.c_int * 4)()
    g.live_part_counts(t, cl, cp)
    if list(cl) != wl or list(cp) != wp:
        fails.append('track %d len %d p %s: part counts C %s %s, want %s %s'
                     % (t, track_len, tr.p, list(cl), list(cp), wl, wp))
        return
    sr, contour = L.new_sr(tr.p, t), (0, 0)  # the live register and contour at the loop's start
    change_at = (rnd.randint(0, 3), rnd.randint(0, track_len - 1)) if rnd.random() < 0.6 else None
    prob_at = (rnd.randint(0, 3), rnd.randint(0, track_len - 1)) if rnd.random() < 0.5 else None
    skip_ticks = track_len >= 8 and rnd.random() < 0.5
    # PROB's encoder held and let go (the write switch) at random steps
    writes = {(rnd.randint(0, 4), rnd.randint(0, track_len - 1)) for _ in range(rnd.choice([0, 0, 2, 4]))}
    snap_at = [rnd.randint(0, track_len - 1) for _ in range(5)]
    for loop in range(5):
        bits, notes, states, sr_end, c_end = tr.run(sr, contour, 0, track_len)
        lp = {'bits': bits, 'notes': notes, 'states': states, 'end': (sr_end, c_end),
              'want': tr.loop_pattern(bits, track_len)}

        def rerun(step):
            """A change between step - 1 and step: the steps played keep theirs; the rest runs
            on from the register and contour as of step - 1 (step 0: the loop's start)."""
            s0, c0 = lp['states'][step - 1] if step else (sr, contour)
            b2, n2, st2, s_end, c_e = tr.run(s0, c0, step, track_len)
            lp['bits'] = lp['bits'][:step] + b2[step:]
            lp['notes'] = lp['notes'][:step] + n2[step:]
            lp['states'] = lp['states'][:step] + st2[step:]
            lp['end'] = (s_end, c_e)
            lp['want'] = lp['want'][:step] + tr.loop_pattern(lp['bits'], track_len)[step:]

        for step in range(track_len):
            if prob_at == (loop, step):       # PROB turned while playing
                setp(L.SR_PROB, rnd.choice([0, 32, 128, 200, 256, rnd.randint(0, 256)]))
                g.live_tick(lens)
                rerun(step)
            if change_at == (loop, step):     # a knob turn between steps
                random_knob()
                g.live_tick(lens)
                rerun(step)
            if (loop, step) in writes:        # the write switch flips: 0s at the head from this step
                tr.write0 = not tr.write0
                g.live_set_write(t, int(tr.write0))
                g.live_tick(lens)
                rerun(step)
            if rnd.random() < 0.06:           # live recording: a trig added or cleared while playing
                s2 = rnd.choice([step, rnd.randint(0, track_len - 1)])
                stored[s2] ^= 1
                push_stored()                 # a TRK part hears it from this step on
                g.live_tick(lens)
                rerun(step)
            want = lp['want']
            word = stored[step] | noise[step]
            a = g.live_gate(t, step, 1, word)
            b = g.live_gate(t, step, 0, word)
            w = L.combine(tr.p[L.TRIG], want[step], stored[step])
            if a != w or b != a:
                fails.append('track %d len %d p %s loop %d step %d: C %d/%d, want %d (gen %d stored %d)'
                             % (t, track_len, tr.p, loop, step, a, b, w, want[step], stored[step]))
                return
            if step == 0:                     # the LEDs' view: the loop the gate is in
                lm = g.live_current_mask(t)
                wm = sum(1 << s for s in range(track_len) if want[s])
                if lm != wm:
                    fails.append('track %d len %d loop %d: current mask C %x, want %x'
                                 % (t, track_len, loop, lm, wm))
                    return
            if step == track_len - 1 > 0:     # the page's DENS and the LEDs: the next loop, as built now
                # (a 1-step track wraps at every step: the next loop is built at the UI tick)
                npat = tr.loop(*lp['end'], track_len)[0]
                nm = sum(1 << s for s in range(track_len) if npat[s])
                if g.live_hits(t) != sum(npat) or g.live_display_mask(t) != nm:
                    fails.append('track %d len %d loop %d: hits C %d display %x, the next loop has %d %x'
                                 % (t, track_len, loop, g.live_hits(t), g.live_display_mask(t), sum(npat), nm))
                    return
                rows = (ctypes.c_ulonglong * 4)()
                nr = g.live_part_rows(t, rows)
                if tr.p[L.MODE] == 1:         # BOOL: the page's rows, the next loop's
                    nbits = tr.run(*lp['end'], 0, track_len)[0]
                    wr = [sum(1 << s for s in range(track_len) if row[s]) for row in tr.plain_rows(nbits, track_len)]
                    if list(rows)[:nr] != wr or (all(x == L.NOLOCK for k in tr.locks for x in k) and wr[-1] != nm):
                        fails.append('track %d len %d loop %d: rows C %s, want %s'
                                     % (t, track_len, loop, [hex(x) for x in list(rows)[:nr]], [hex(x) for x in wr]))
                        return
                elif nr:
                    fails.append('track %d: %d rows in locked mode' % (t, nr))
                    return
            if step == snap_at[loop]:         # a freeze now: past steps as the next loop, the rest as this one
                nb, nn, _, _ = tr.loop(*lp['end'], track_len)
                sm, sn = ctypes.c_ulonglong(), (ctypes.c_byte * 64)()
                g.live_tick(lens)             # a key event comes after a UI tick: a wrap is built
                g.live_snapshot(t, ctypes.byref(sm), sn)
                wm = sum(1 << s for s in range(track_len) if (nb[s] if s <= step else want[s]))
                wn = [(nn[s] if s <= step else lp['notes'][s]) if tr.p[L.PITCH] else -1 for s in range(track_len)]
                if sm.value != wm or list(sn)[:track_len] != wn:
                    fails.append('track %d len %d loop %d step %d: snapshot C %x %s, want %x %s'
                                 % (t, track_len, loop, step, sm.value, list(sn)[:track_len], wm, wn))
                    return
            note = g.live_note(t, step)
            wn = lp['notes'][step] if tr.p[L.PITCH] else -1
            if note != wn:
                fails.append('track %d len %d p %s loop %d step %d: note C %d, want %d (change %s prob %s)'
                             % (t, track_len, tr.p, loop, step, note, wn, change_at, prob_at))
                return
            # the UI ticks at ~30 Hz: several steps may play between ticks (not near the loop's
            # end, where the next loop's buffer must be ready), so a change must catch up first
            if not (skip_ticks and step < track_len - 3 and rnd.random() < 0.5):
                g.live_tick(lens)
        sr, contour = lp['end']
    other = (t + 1) % 8
    if g.live_gate(other, 0, 1, 1) != -1:
        fails.append('ungated track %d did not return -1' % other)


def cross_size():
    cc = os.environ.get('ELEKLOADER_CROSS', 'm68k-linux-gnu-') + 'gcc'
    d = tempfile.mkdtemp()
    try:
        total = []
        und = set()
        defined = set()
        for f in FILES:
            o = os.path.join(d, f + '.o')
            subprocess.check_call([cc, '-mcpu=54455', '-O2', '-ffreestanding', '-fno-builtin', '-nostdlib',
                                   '-fno-pic', '-fno-pie', '-fomit-frame-pointer', '-Wall', '-Werror',
                                   '-c', '-o', o, os.path.join(SRC, f)])
            sz = subprocess.check_output([cc.replace('gcc', 'size'), o]).decode().splitlines()[1].split()
            total.append((f, int(sz[0]), int(sz[2])))
            nm = subprocess.check_output([cc.replace('gcc', 'nm'), o]).decode().split('\n')
            for line in nm:
                parts = line.split()
                if len(parts) == 2 and parts[0] == 'U':
                    und.add(parts[1])
                elif len(parts) == 3:
                    defined.add(parts[2])
        return 'ColdFire: %s; text %d, bss %d bytes; unresolved: %s' % (
            ', '.join('%s %d' % (f, t) for f, t, _ in total), sum(t for _, t, _ in total),
            sum(b for _, _, b in total), ', '.join(sorted(und - defined)) or 'none')
    except (OSError, subprocess.CalledProcessError) as e:
        return 'ColdFire build failed: %s' % e


def check_dirty(g, fails):
    """The glue writes every lock and offset every tick: only a change may rebuild."""
    lens = (ctypes.c_int * 8)(*([16] * 8))
    g.live_init()
    g.live_set(0, L.ON, 1)
    g.live_tick(lens)
    for k in range(L.KN):
        g.live_set_offset(0, k, 0)
        for st in range(64):
            g.live_set_lock(0, k, st, L.NOLOCK)
    if g.live_tick(lens):
        fails.append('unchanged offsets/locks marked the track dirty')
    g.live_set_lock(0, 0, 3, 5)
    if g.live_tick(lens) != 1:
        fails.append('a new lock did not rebuild')
    g.live_set_lock(0, 0, 3, 5)
    if g.live_tick(lens):
        fails.append('the same lock again rebuilt')
    if g.live_set_target(0, 0, L.P_BASE) != 0:
        fails.append('a pitch field was taken as a target')


def check_moves_parts(g, rnd, fails):
    """A DENS / CLU offset d is the main value moved by 2d: every part follows
    (part densities scale with the main one, clusterings add to it)."""
    lens = (ctypes.c_int * 8)(*([16] * 8))
    for _ in range(300):
        n = rnd.choice([8, 16, 24, 32, 64])
        lens[0] = n
        g.live_init()
        g.live_set(0, L.ON, 1)
        g.live_set(0, L.MODE, rnd.randint(0, 1))
        g.live_set(0, L.LISTEN, rnd.randint(0, 3))
        dens, clu = rnd.randint(20, 236), rnd.randint(20, 236)
        g.live_set(0, L.DENS, dens)
        g.live_set(0, L.CLU, clu)
        for k in range(4):
            g.live_set_part(0, k, L.PDENS, rnd.randint(-256, 256))
            g.live_set_part(0, k, L.PCLU, rnd.randint(-256, 256))
            g.live_set_part(0, k, L.LOGIC, rnd.randint(0, 6))
        which, d = rnd.choice([(L.DENS, 0), (L.CLU, 1)]), rnd.randint(-10, 10)
        g.live_set_offset(0, which[1], d)
        g.live_tick(lens)
        a = g.live_current_mask(0)
        g.live_set_offset(0, which[1], 0)
        g.live_set(0, which[0], (dens if which[0] == L.DENS else clu) + 2 * d)
        g.live_tick(lens)
        b = g.live_current_mask(0)
        if a != b:
            fails.append('offset %d on %d is not the main value moved: %x vs %x' % (d, which[0], a, b))
            return


def check_trig(g, rnd, fails):
    """LP_TRIG: each mode against bit operations on the generated mask, over
    evolving shift-register loops with locks and LISTEN; the register (so
    the masks and the notes) must not depend on the mode."""
    for trial in range(60):
        n = rnd.choice([16, 16, 32, 64, rnd.randint(2, 64)])
        lens = (ctypes.c_int * 8)(*([16] * 8))
        lens[0] = n
        stored0 = rnd.getrandbits(64) & rnd.getrandbits(64)
        lock_steps = [(rnd.randint(0, 2), rnd.randint(0, n - 1), rnd.randint(-30, 30)) for _ in range(rnd.randint(0, 5))]
        listen = rnd.randint(0, 3)
        seen = []
        for mode in range(4):
            g.live_init()
            g.live_set(0, L.MODE, 1)          # boolean: part 2 from the register
            g.live_set(0, L.ON, 1)
            g.live_set(0, L.LISTEN, listen)
            g.live_set_part(0, 1, L.SRC, 1)
            g.live_set(0, L.SR_PROB, 128)
            g.live_set(0, L.SR_SEED, 1000 + trial)
            g.live_set(0, L.PITCH, 1)
            for k, st, v in lock_steps:
                g.live_set_lock(0, k, st, v)
            if g.live_set(0, L.TRIG, mode) != mode:
                fails.append('TRIG %d not kept' % mode)
                return
            g.live_tick(lens)
            stored = stored0
            masks, notes = [], []
            for loop in range(6):
                for step in range(n):
                    if loop == 3 and step == n // 2:
                        stored ^= random.Random(trial).getrandbits(64)   # recorded mid-loop (same for every mode)
                    sb = (stored >> step) & 1
                    got = g.live_gate(0, step, 1, sb | 0xfffe)
                    if step == 0:                 # after the gate's first read: the loop it plays
                        masks.append(g.live_current_mask(0))
                    gb = (masks[-1] >> step) & 1
                    want = {L.REPL: gb, L.OR: gb | sb, L.AND: gb & sb, L.XOR: gb ^ sb}[mode]
                    if got != want or g.live_gate(0, step, 0, sb) != got:
                        fails.append('TRIG %s n %d loop %d step %d: C %d want %d'
                                     % (L.TRIG_NAMES[mode], n, loop, step, got, want))
                        return
                    if g.live_combine(0, gb, sb) != want:
                        fails.append('live_combine disagrees with the gate')
                        return
                    notes.append(g.live_note(0, step))
                    g.live_tick(lens)
            seen.append((masks, notes))
        if any(x != seen[0] for x in seen):
            fails.append('the register or notes depend on TRIG (trial %d)' % trial)
            return
    g.live_init()
    if g.live_get(0, L.TRIG) != L.REPL:
        fails.append('TRIG does not default to REPL')
    if g.live_set(0, L.TRIG, 9) != L.XOR or g.live_set(0, L.TRIG, -3) != L.REPL:
        fails.append('TRIG does not clamp to 0..3')
    if g.live_set_target(0, 0, L.TRIG_FIELD) != 0 or g.live_set_target(0, 0, L.TRIG) != 0:
        fails.append('TRIG was taken as a lock target')


ENTROPY = ctypes.CFUNCTYPE(ctypes.c_uint)


def check_trk(g, fails):
    """BOOL with part 1 on TRK, heard: the loop is the stored trigs; a stored change rebuilds
    (only when a TRK part plays: SPLT ignores it)."""
    lens = (ctypes.c_int * 8)(*([16] * 8))
    g.live_init()
    g.live_set(0, L.ON, 1)
    g.live_set(0, L.MODE, 1)
    g.live_set_part(0, 0, L.SRC, 2)
    g.live_set_stored(0, 0x8421)
    g.live_tick(lens)
    if g.live_current_mask(0) != 0x8421 or g.live_hits(0) != 4:
        fails.append('TRK: mask %x hits %d, want 8421 4' % (g.live_current_mask(0), g.live_hits(0)))
    g.live_set_stored(0, 0x0f0f)
    if not g.live_tick(lens) or g.live_current_mask(0) != 0x0f0f:
        fails.append('TRK: a stored change did not rebuild (%x)' % g.live_current_mask(0))
    g.live_set(0, L.MODE, 0)
    g.live_tick(lens)
    g.live_set_stored(0, 0xffff)
    if g.live_tick(lens):
        fails.append('TRK: SPLT rebuilt on a stored change')


def check_seed_note(g, fails):
    """0.8: the first ON of a track with no seed takes one from the entropy source (once);
    SEED set by hand re-seeds; NOTE sets root/base and only a change rebuilds."""
    lens = (ctypes.c_int * 8)(*([16] * 8))
    val = [123456789]
    cb = ENTROPY(lambda: val[0])
    g.live_set_entropy(cb)
    g.live_init()
    if g.live_get(1, L.SR_SEED) != 0 or g.live_get(1, L.MODE) != 0:
        fails.append('0.8 defaults: SEED %d MODE %d' % (g.live_get(1, L.SR_SEED), g.live_get(1, L.MODE)))
    g.live_set(1, L.ON, 1)
    want = L.entropy_seed(val[0])
    if g.live_get(1, L.SR_SEED) != want:
        fails.append('ON took seed %d, want %d' % (g.live_get(1, L.SR_SEED), want))
    val[0] = 42
    g.live_set(1, L.ON, 0)
    g.live_set(1, L.ON, 1)
    if g.live_get(1, L.SR_SEED) != want:
        fails.append('a second ON re-rolled the seed')
    # the register after the roll is the model's for that seed (pitch on: the notes say it)
    g.live_set(1, L.PITCH, 1)
    g.live_tick(lens)
    tr = L.Track(1)
    tr.p[L.ON] = tr.p[L.PITCH] = 1
    tr.p[L.SR_SEED] = want
    _, notes, _, _, _ = tr.run(L.new_sr(tr.p, 1), (0, 0), 0, 16)
    got = [(g.live_gate(1, st, 1, 0), g.live_note(1, st))[1] for st in range(16)]
    if got != notes:
        fails.append('notes after the seed roll: %s, model %s' % (got, notes))
    if g.live_set(1, L.SR_SEED, 0) != 1 or g.live_set(1, L.SR_SEED, 99999) != 32767:
        fails.append('SEED does not clamp to an s16 without 0')
    # NOTE: root and base, the notes move with it, only a change rebuilds
    g.live_set_entropy(ENTROPY(0))
    g.live_init()
    g.live_set(0, L.ON, 1)
    g.live_set(0, L.PITCH, 1)
    g.live_set(0, L.P_SCALE, 4)                 # our own scale: the root is the NOTE's
    g.live_tick(lens)
    for note in (60, 63, 47, 127, 0):
        g.live_set_note(0, note)
        if (g.live_get(0, L.P_ROOT), g.live_get(0, L.P_BASE)) != (note % 12, note - note % 12):
            fails.append('NOTE %d: root %d base %d' % (note, g.live_get(0, L.P_ROOT), g.live_get(0, L.P_BASE)))
        if note == 63:
            if not g.live_tick(lens):
                fails.append('a NOTE change did not rebuild')
            g.live_set_note(0, 63)
            if g.live_tick(lens):
                fails.append('the same NOTE again rebuilt')
    # the keyboard: SCAL KBD follows its scale and its ROOT's pitch class (octave from NOTE),
    # a chromatic keyboard too (0.9); our own scales: root from the NOTE
    g.live_set_note(0, 62)
    for ks, kr, scal, root in ((-1, 67, 8, 7), (2, 67, 8, 7), (2, 67, 4, 2), (11, 49, 8, 1), (-1, 49, 4, 2)):
        g.live_set(0, L.P_SCALE, scal)
        g.live_set_kbd(0, ks, kr)
        g.live_tick(lens)
        tr = L.Track(0)
        tr.p[L.ON] = tr.p[L.PITCH] = 1
        tr.p[L.P_SCALE] = scal
        tr.set_note(62)
        tr.set_kbd(ks, kr)
        if (g.live_get(0, L.P_ROOT), g.live_get(0, L.P_BASE), tr.p[L.P_ROOT]) != (root, 60, root):
            fails.append('kbd %d/%d scal %d: root %d base %d, want %d 60'
                         % (ks, kr, scal, g.live_get(0, L.P_ROOT), g.live_get(0, L.P_BASE), root))
    g.live_set_entropy(ENTROPY(0))


LEPD_STUB = r"""
#include "live.h"
void le_pd_defaults(void);
void le_init(void) { live_init(); le_pd_defaults(); }
void seqpage_open(int s) { (void)s; }
int seqpage_is_open(void) { return 0; }
"""


def check_lepd(fails):
    """lepd.c on the host. 0.8 and 0.9 write version 2 (sparse against their defaults), never LEN,
    ROOT or BASE; a rolled seed round-trips. A version-1 block (0.6/0.7) loads from 0.7's
    defaults: no MODE entry = BOOLEAN, no SEED entry = 1 + t, TRIG REPL; its LEN/ROOT/BASE
    entries are ignored. 0.6's reader (fields < 55) would skip TRIG."""
    d = tempfile.mkdtemp()
    stub = os.path.join(d, 'stub.c')
    open(stub, 'w').write(LEPD_STUB)
    out = os.path.join(d, 'lepd.so')
    mod = os.path.join(here, '..', 'mods', 'live-euclid')
    subprocess.check_call(['gcc', '-O2', '-Wall', '-Werror', '-shared', '-fPIC', '-I', SRC, '-I', mod, '-o', out,
                           stub, os.path.join(mod, 'lepd.c')] + [os.path.join(SRC, f) for f in FILES])
    h = ctypes.CDLL(out)
    h.live_get.restype = ctypes.c_int
    h.live_get_part.restype = ctypes.c_int
    h.live_current_mask.restype = ctypes.c_ulonglong
    h.live_current_mask.argtypes = [ctypes.c_int]
    data = (ctypes.c_ubyte * 128).in_dll(h, 'le_pd_data')
    val = [777777]
    cb = ENTROPY(lambda: val[0])
    h.live_set_entropy(cb)

    def entries():
        b = bytes(data)
        return b[0], [(b[2 + 3 * i], (b[3 + 3 * i] << 8 | b[4 + 3 * i])) for i in range(b[1])]

    def load(blk):
        for i in range(128):
            data[i] = blk[i] if i < len(blk) else 0
        h.le_pd_loaded(1)

    h.le_init()
    h.le_pd_tick()
    if entries() != (2, []):
        fails.append('lepd: a fresh engine packs %r' % (entries(),))
    h.live_set(2, L.TRIG, L.XOR)
    h.live_set(0, L.DENS, 96)
    h.live_set(1, L.ON, 1)                      # takes a seed
    h.live_set(3, L.MODE, 1)
    h.live_set(0, L.LEN, 16)                    # never saved (0.8)
    h.live_set_note(0, 63)                      # root/base: never saved
    seed = L.entropy_seed(val[0])
    h.le_pd_tick()
    ver, ent = entries()
    want = {(0 << 6 | L.DENS, 96), (1 << 6 | L.ON, 1), (1 << 6 | L.SR_SEED, seed),
            (3 << 6 | L.MODE, 1)}               # 0.9: TRIG (field 55) is never saved
    if ver != 2 or set(ent) != want:
        fails.append('lepd: block v%d %r, want v2 %r' % (ver, ent, sorted(want)))
    val[0] = 5                                  # a load must not roll again
    h.live_init()
    h.le_pd_loaded(1)
    if (h.live_get(2, L.TRIG) != L.REPL or h.live_get(0, L.DENS) != 96 or h.live_get(0, L.TRIG) != L.REPL
            or h.live_get(1, L.SR_SEED) != seed or h.live_get(1, L.ON) != 1 or h.live_get(3, L.MODE) != 1
            or h.live_get(0, L.MODE) != 0 or h.live_get(0, L.LEN) != 0 or h.live_get(2, L.SR_SEED) != 0):
        fails.append('lepd: a v2 round trip did not restore (seed %d)' % h.live_get(1, L.SR_SEED))
    # a 0.6 block: DENS t0 = 80, part 2 (index 1) density offset t1 = -40, SRC of part 2 on t3,
    # plus 0.7-era entries 0.8 ignores: LEN t0 = 8, ROOT t0 = 3, BASE t0 = 36
    blk = [1, 6, 0 << 6 | L.DENS, 0, 80, 1 << 6 | L.part_field(1, L.PDENS), 0xff, 0xd8,
           3 << 6 | L.part_field(1, L.SRC), 0, 1, 0 << 6 | L.LEN, 0, 8, 0 << 6 | L.P_ROOT, 0, 3,
           0 << 6 | L.P_BASE, 0, 36]
    load(blk)
    if (h.live_get(0, L.DENS) != 80 or h.live_get_part(1, 1, L.PDENS) != -40 or h.live_get_part(3, 1, L.SRC) != 1
            or any(h.live_get(t, L.TRIG) for t in range(4))):
        fails.append('lepd: a 0.6 block did not load as 0.6 meant it')
    if any(h.live_get(t, L.MODE) != 1 or h.live_get(t, L.SR_SEED) != 1 + t or h.live_get(t, L.P_SCALE) != 4
           for t in range(4)):
        fails.append('lepd: a v1 block without MODE/SEED/SCALE is not BOOLEAN / seed 1 + t / pentatonic')
    if h.live_get(0, L.LEN) != 0 or h.live_get(0, L.P_ROOT) != 0 or h.live_get(0, L.P_BASE) != 60:
        fails.append('lepd: v1 LEN/ROOT/BASE entries were applied')
    # a 0.7 block with TRIG XOR on t1: loads as REPL (0.9: a part source TRK instead)
    load([1, 1, 1 << 6 | L.TRIG_FIELD, 0, 3])
    if h.live_get(1, L.TRIG) != L.REPL:
        fails.append('lepd: a saved TRIG was applied')
    # a 0.7 block: track 1 ON with DENS 80, MODE locked on t2: plays as 0.7 played it (boolean, seed 1)
    load([1, 3, 0 << 6 | L.ON, 0, 1, 0 << 6 | L.DENS, 0, 80, 2 << 6 | L.MODE, 0, 0])
    if h.live_get(0, L.SR_SEED) != 1 or h.live_get(2, L.MODE) != 0 or h.live_get(1, L.MODE) != 1:
        fails.append('lepd: a 0.7 block with ON rolled a seed or lost MODE')
    lens = (ctypes.c_int * 8)(*([16] * 8))
    h.live_tick(lens)
    tr = L.Track(0, v07=True)
    tr.p[L.DENS] = 80
    wm = sum(1 << s for s, v in enumerate(tr.loop(L.new_sr(tr.p, 0), (0, 0), 16)[0]) if v)
    if h.live_current_mask(0) != wm:
        fails.append('lepd: a 0.7 block plays %x, 0.7 played %x' % (h.live_current_mask(0), wm))
    # 0.9: a saved track ROT moves into every part's ROT (no track ROT on the page), same pattern:
    # SPLT2 with ROT 3 and part 2 ROT -1 on t0; BOOL2 (part 2 XOR) with ROT -2 on t1
    blk = [2, 7, 0 << 6 | L.DENS, 0, 100, 0 << 6 | L.ROT, 0, 3, 0 << 6 | L.part_field(1, L.EN), 0, 1,
           0 << 6 | L.part_field(1, L.PROT), 0xff, 0xff, 1 << 6 | L.MODE, 0, 1, 1 << 6 | L.ROT, 0xff, 0xfe,
           1 << 6 | L.part_field(1, L.LOGIC), 0, 3]
    load(blk)
    h.live_tick(lens)
    for t, rot, prot in ((0, 3, [3, 2, 3, 3]), (1, -2, [-2, -2, -2, -2])):
        tr = L.Track(t)
        tr.p[L.DENS] = 100 if t == 0 else tr.p[L.DENS]
        tr.p[L.ROT] = rot
        if t == 0:
            tr.parts[1].enabled, tr.parts[1].rotation = True, -1
        else:
            tr.p[L.MODE], tr.parts[1].logic = 1, 3
        wm = sum(1 << s for s, v in enumerate(tr.loop(L.new_sr(tr.p, t), (0, 0), 16)[0]) if v)
        got = [h.live_get_part(t, k, L.PROT) for k in range(4)]
        if h.live_get(t, L.ROT) != 0 or got != prot or h.live_current_mask(t) != wm:
            fails.append('lepd: track %d ROT %d: ROT %d parts %s plays %x, want 0 %s %x'
                         % (t, rot, h.live_get(t, L.ROT), got, h.live_current_mask(t), prot, wm))
    # a v2 block without MODE: locked; an unknown version: the defaults
    load([2, 1, 0 << 6 | L.ON, 0, 1])
    if h.live_get(0, L.MODE) != 0 or h.live_get(0, L.ON) != 1 or h.live_get(0, L.P_SCALE) != 8:
        fails.append('lepd: a v2 block without MODE/SCALE is not LOCKED/KBD')
    load([3, 1, 0 << 6 | L.DENS, 0, 99])
    if h.live_get(0, L.DENS) != 64:
        fails.append('lepd: a v3 block was applied')
    h.live_set_entropy(ENTROPY(0))


def main():
    g = load()
    rnd = random.Random(int(os.environ.get('TEST_LIVE_SEED', '2')))
    fails = []
    check_dirty(g, fails)
    check_moves_parts(g, rnd, fails)
    check_trig(g, rnd, fails)
    check_trk(g, fails)
    check_seed_note(g, fails)
    check_lepd(fails)
    for _ in range(1500):
        scenario(g, rnd, fails)
        if len(fails) > 5:
            break
    for f in fails[:6]:
        print('FAIL', f)
    print('%s: %d failures in 1500 scenarios (5 loops each, every step, both gate reads)'
          % ('FAILED' if fails else 'OK', len(fails)))
    print(cross_size())
    return 1 if fails else 0


if __name__ == '__main__':
    sys.exit(main())
