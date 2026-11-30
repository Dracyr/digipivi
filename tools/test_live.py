#!/usr/bin/env python3
"""Drive src/live.c the way the firmware will, and compare every step with tools/live_ref.py.

    python3 tools/test_live.py

Per scenario: track and part parameters and forced steps set at random,
live_tick at every step (the UI task runs far more often than steps), the
gate's two reads per step, loop wraps, and knob turns in the middle of a loop.
Each scenario also has a stored trig pattern (the step words the gate reads),
which changes while playing (live recording): parts with source TRK play it.
Also the seed (taken at the first ON), NOTE (the octave) and the keyboard (the key),
the master length (WALK's anchor) and a stop,
and the split mods' project blocks on the host (pveuclid, pvturing glue).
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

ROOT = os.path.join(here, '..')
SRC = os.path.join(ROOT, 'src')
ENGINE_FILES = (
    'src/rhythm/rhythm.c', 'src/rhythm/parts.c', 'src/rhythm/pattern.c',
    'src/turing/turing.c', 'src/turing/lookahead.c', 'src/turing/pitch.c', 'src/turing/shiftreg.c',
    'tests/harness/clock.c',
)
FILES = ('tests/harness/live.c',) + ENGINE_FILES


def load():
    out = os.path.join(tempfile.mkdtemp(), 'live.so')
    subprocess.check_call([os.environ.get('CC', 'cc'), '-O2', '-Wall', '-Werror', '-shared', '-fPIC',
                           '-I', SRC, '-o', out] +
                          [os.path.join(ROOT, f) for f in FILES])
    g = ctypes.CDLL(out)
    g.live_init.argtypes = []
    g.live_set.argtypes = [ctypes.c_int] * 3
    g.live_set.restype = ctypes.c_int
    g.live_set_part.argtypes = [ctypes.c_int] * 4
    g.live_set_part.restype = ctypes.c_int
    g.live_force.argtypes = [ctypes.c_int] * 4
    g.live_tick.argtypes = [ctypes.POINTER(ctypes.c_int), ctypes.c_int]
    g.live_tick.restype = ctypes.c_uint
    g.live_gate.argtypes = [ctypes.c_int] * 3
    g.live_gate.restype = ctypes.c_int
    g.live_set_note.argtypes = [ctypes.c_int] * 2
    g.live_set_kbd.argtypes = [ctypes.c_int] * 3
    g.live_get.argtypes = [ctypes.c_int] * 2
    g.live_get.restype = ctypes.c_int
    g.live_note.argtypes = [ctypes.c_int] * 2
    g.live_note.restype = ctypes.c_int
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
    g.live_dens_step.argtypes = [ctypes.c_int] * 3
    g.live_dens_step.restype = ctypes.c_int
    g.live_len_step.argtypes = [ctypes.c_int] * 3
    g.live_len_step.restype = ctypes.c_int
    return g


PART_FIELDS = {L.EN: 'enabled', L.PDENS: 'density', L.PLEN: 'length', L.PCLU: 'clustering',
               L.PROT: 'rotation', L.LOGIC: 'logic', L.INV: 'invert', L.SRC: 'sr'}


def scenario(g, rnd, fails):
    t = rnd.randint(0, 3)
    track_len = rnd.choice([16, 16, 32, 64, rnd.randint(1, 64)])
    lens = (ctypes.c_int * 8)(*([16] * 8))
    lens[t] = track_len
    master = rnd.choice([track_len, track_len, 0, 64, rnd.randint(1, 1024)])   # normal, INF, per-track
    g.live_init()
    g.live_tick(lens, master)
    tr = L.Track(t)
    tr.anchor = L.anchor_loops(master, track_len)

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
        i = rnd.choice([L.PITCH, L.P_RANGE, L.P_DELTA, L.P_RHO, L.P_WINDOW])
        setp(i, {L.PITCH: rnd.randint(0, 4), L.P_RANGE: rnd.choice([12, 24, -12, -7, 0, 7, rnd.randint(-60, 60)]),
                 L.P_DELTA: rnd.randint(0, 16), L.P_RHO: rnd.randint(0, 16), L.P_WINDOW: rnd.randint(0, 2)}[i])

    def random_knob():
        if rnd.random() < 0.25:              # pitch off too: the loops still count
            random_pitch()
            return
        if rnd.random() < 0.4:
            i = rnd.choice([L.MODE, L.LISTEN, L.DENS, L.CLU, L.ROT])
            setp(i, {L.MODE: rnd.randint(0, 1), L.LISTEN: rnd.randint(0, 3), L.DENS: rnd.randint(0, 256),
                     L.CLU: rnd.randint(0, 256), L.ROT: rnd.randint(-40, 40)}[i])
        else:
            i = rnd.choice(list(PART_FIELDS))
            setpart(rnd.randint(0, 3), i, {L.EN: rnd.randint(0, 1), L.PDENS: rnd.randint(-256, 256),
                                           L.PLEN: rnd.randint(-1280, 1280), L.PCLU: rnd.randint(-256, 256),
                                           L.PROT: rnd.randint(-40, 40), L.LOGIC: rnd.randint(0, 6),
                                           L.INV: rnd.randint(0, 1), L.SRC: rnd.randint(-1, 3)}[i])

    setp(L.ON, 1)
    if rnd.random() < 0.5:                    # 0.8's default is LOCKED: boolean half the time
        setp(L.MODE, 1)
    # the stored note trigs (bit 0 of each step word), for parts with source TRK
    dens = rnd.choice([0.0, 0.1, 0.25, 0.5, 0.9])
    stored = [1 if rnd.random() < dens else 0 for _ in range(64)]

    def push_stored():                        # the glue reads the step words every UI tick
        g.live_set_stored(t, sum(b << s for s, b in enumerate(stored)))
        tr.stored = list(stored)
    push_stored()
    for _ in range(rnd.randint(2, 14)):
        random_knob()
    for _ in range(rnd.randint(0, 4)):
        force(rnd.randint(0, 3), rnd.randint(0, 63), rnd.choice([1, 0, -1]))
    if tr.p[L.MODE] == 1 and rnd.random() < 0.5:   # a live chain: an SR part the track hears through
        setp(L.LISTEN, rnd.randint(0, 3))
        setpart(rnd.randint(0, tr.p[L.LISTEN]), L.SRC, 1)
        for k in range(1, 4):
            setpart(k, L.LOGIC, rnd.randint(0, 6))
            if rnd.random() < 0.3:
                setpart(k, L.INV, 1)
    if rnd.random() < 0.6:
        setp(L.PITCH, rnd.randint(L.PITCH_ABS, L.PITCH_WALK_ALL))
        for _ in range(rnd.randint(0, 6)):
            random_pitch()
    if rnd.random() < 0.5:
        setp(L.SR_LEN, rnd.randint(1, 32))
        setp(L.SR_SEED, rnd.choice([rnd.randint(-40000, 40000), rnd.randint(1, 2 ** 31 - 1)]))
        setp(L.SR_PROB, rnd.choice([0, 64, 128, 200, 256]))
    g.live_tick(lens, master)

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
    stop_at = (rnd.randint(1, 4), rnd.randint(0, track_len - 1)) if rnd.random() < 0.3 else None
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
                g.live_tick(lens, master)
                rerun(step)
            if change_at == (loop, step):     # a knob turn between steps
                random_knob()
                g.live_tick(lens, master)
                rerun(step)
            if stop_at == (loop, step) and tr.anchor > 1:  # STOP: the next loop start anchors;
                g.live_stop()                 # step 0 played last: it runs again, anchored
                g.live_tick(lens, master)
                if step > 1:
                    s1, (p1, _) = lp['states'][step - 1]
                    lp['states'][step - 1] = (s1, (p1, 0))
                    rerun(step)
                else:
                    contour = (contour[0], 0)
                    rerun(0)
            if (loop, step) in writes:        # the write switch flips: 0s at the head from this step
                tr.write0 = not tr.write0
                g.live_set_write(t, int(tr.write0))
                g.live_tick(lens, master)
                rerun(step)
            if rnd.random() < 0.06:           # live recording: a trig added or cleared while playing
                s2 = rnd.choice([step, rnd.randint(0, track_len - 1)])
                stored[s2] ^= 1
                push_stored()                 # a TRK part hears it from this step on
                g.live_tick(lens, master)
                rerun(step)
            want = lp['want']
            a = g.live_gate(t, step, 1)
            b = g.live_gate(t, step, 0)
            if a != want[step] or b != a:
                fails.append('track %d len %d p %s loop %d step %d: C %d/%d, want %d'
                             % (t, track_len, tr.p, loop, step, a, b, want[step]))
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
                    if list(rows)[:nr] != wr or wr[-1] != nm:
                        fails.append('track %d len %d loop %d: rows C %s, want %s'
                                     % (t, track_len, loop, [hex(x) for x in list(rows)[:nr]], [hex(x) for x in wr]))
                        return
                elif nr:
                    fails.append('track %d: %d rows in locked mode' % (t, nr))
                    return
            if step == snap_at[loop]:         # a freeze now: past steps as the next loop, the rest as this one
                nb, nn, _, _ = tr.loop(*lp['end'], track_len)
                sm, sn = ctypes.c_ulonglong(), (ctypes.c_byte * 64)()
                g.live_tick(lens, master)             # a key event comes after a UI tick: a wrap is built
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
                g.live_tick(lens, master)
        sr, contour = lp['end']
    other = (t + 1) % 8
    if g.live_gate(other, 0, 1) != -1:
        fails.append('ungated track %d did not return -1' % other)


def cross_size():
    cc = os.environ.get('ELEKLOADER_CROSS', 'm68k-linux-gnu-') + 'gcc'
    d = tempfile.mkdtemp()
    try:
        total = []
        und = set()
        defined = set()
        for f in FILES:
            o = os.path.join(d, os.path.basename(f) + '.o')
            subprocess.check_call([cc, '-mcpu=54455', '-O2', '-ffreestanding', '-fno-builtin', '-nostdlib',
                                   '-fno-pic', '-fno-pie', '-fomit-frame-pointer', '-Wall', '-Werror',
                                   '-I', SRC, '-c', '-o', o, os.path.join(ROOT, f)])
            sz = subprocess.check_output([cc.replace('gcc', 'size'), o]).decode().splitlines()[1].split()
            total.append((os.path.basename(f), int(sz[0]), int(sz[2])))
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


ENTROPY = ctypes.CFUNCTYPE(ctypes.c_uint)


def check_no_rhythm_rebuild(g, fails):
    """A loop wrap builds nothing. The register's settings (PROB, SEED, LEN, KILL, pitch)
    rebuild a track whose pattern hears the register once each (its masks follow the
    register's buffers), and never one that does not; a rhythm setting does once."""
    lens = (ctypes.c_int * 8)(*([16] * 8))
    builds = ctypes.c_uint.in_dll(g, 'euc_builds')
    regs = (lambda: g.live_set(0, L.SR_PROB, 100), lambda: g.live_set(0, L.SR_SEED, 77),
            lambda: g.live_set(0, L.SR_LEN, 8), lambda: g.live_set_write(0, 1),
            lambda: g.live_set(0, L.PITCH, 1), lambda: g.live_set_note(0, 50))
    for hears in (0, 1):
        g.live_init()
        g.live_set(0, L.ON, 1)
        g.live_set(0, L.MODE, 1)
        g.live_set_part(0, 0, L.SRC, hears)     # SR: the pattern hears the register
        g.live_tick(lens, 16)
        b0 = builds.value
        for st in list(range(16)) + [0, 1]:     # a whole loop and a wrap, playing
            g.live_gate(0, st, 1)
            g.live_tick(lens, 16)
        wrap = builds.value - b0
        if hears:
            b0 = builds.value                   # the register rebuilds at the wrap: so does the track
        elif wrap:
            fails.append('a loop wrap rebuilt a plain rhythm %d times' % wrap)
        for how in regs:
            b1 = builds.value
            how()
            g.live_tick(lens, 16)
            if builds.value - b1 != hears:
                fails.append('a register change rebuilt a rhythm %s the register %d times'
                             % ('hearing' if hears else 'not hearing', builds.value - b1))
        b1 = builds.value
        g.live_set(0, L.DENS, 100)
        g.live_tick(lens, 16)
        if builds.value != b1 + 1:
            fails.append('a DENS change did not rebuild the rhythm once')


def check_trk(g, fails):
    """BOOL with part 1 on TRK, heard: the loop is the stored trigs; a stored change rebuilds
    (only when a TRK part plays: SPLT ignores it)."""
    lens = (ctypes.c_int * 8)(*([16] * 8))
    g.live_init()
    g.live_set(0, L.ON, 1)
    g.live_set(0, L.MODE, 1)
    g.live_set_part(0, 0, L.SRC, 2)
    g.live_set_stored(0, 0x8421)
    g.live_tick(lens, 16)
    if g.live_current_mask(0) != 0x8421 or g.live_hits(0) != 4:
        fails.append('TRK: mask %x hits %d, want 8421 4' % (g.live_current_mask(0), g.live_hits(0)))
    g.live_set_stored(0, 0x0f0f)
    if not g.live_tick(lens, 16) or g.live_current_mask(0) != 0x0f0f:
        fails.append('TRK: a stored change did not rebuild (%x)' % g.live_current_mask(0))
    g.live_set(0, L.MODE, 0)
    g.live_tick(lens, 16)
    g.live_set_stored(0, 0xffff)
    if g.live_tick(lens, 16):
        fails.append('TRK: SPLT rebuilt on a stored change')


def check_dens_step(g, fails):
    """DENS turns a Euclid pulse per step at any length: SPLT1's main DENS (hits), SPLT2's
    part 2 offset (its pulses); 4 steps (pushed) 4 pulses; no turn past the ends."""
    cl, cp = (ctypes.c_int * 4)(), (ctypes.c_int * 4)()
    for n in (5, 16, 23, 32, 48, 64):
        lens = (ctypes.c_int * 8)(*([16] * 8))
        lens[0] = n
        for k, split in ((-1, 0), (1, 1)):
            g.live_init()
            g.live_set(0, L.ON, 1)
            for i in range(4):
                g.live_set_part(0, i, L.EN, int(i <= split))
            g.live_set(0, L.DENS, 0 if k < 0 else 128)
            if k >= 0:
                g.live_set_part(0, k, L.PDENS, -256)
            g.live_tick(lens, 16)

            def count():
                g.live_tick(lens, 16)
                if k < 0:
                    return g.live_hits(0)
                g.live_part_counts(0, cl, cp)
                return cp[k]

            m = n if k < 0 else (g.live_part_counts(0, cl, cp), cl[k])[1]
            seen, want = [count()], [0]
            for d in [1] * (m + 2) + [-1] * (m + 2) + [4] * (m // 4 + 2):
                g.live_dens_step(0, k, d)
                seen.append(count())
                want.append(max(0, min(m, want[-1] + d)))
            if seen != want:
                fails.append('DENS step len %d part %d: %s' % (n, k, seen))


def check_len_step(g, fails):
    """LEN turns part k's length to the next one it can have per step (SPLT2-4, loops 5-64):
    not every length is reachable (whole steps from weights), so the lengths seen over every
    weight; from the shortest through each in turn to the longest, then back; no turn past
    the ends."""
    cl, cp = (ctypes.c_int * 4)(), (ctypes.c_int * 4)()
    for n in (5, 16, 23, 64):
        lens = (ctypes.c_int * 8)(*([16] * 8))
        lens[0] = n
        for split in (1, 3):
            for k in range(split + 1):
                g.live_init()
                g.live_set(0, L.ON, 1)
                for i in range(4):
                    g.live_set_part(0, i, L.EN, int(i <= split))

                def length(w=None):
                    if w is not None:
                        g.live_set_part(0, k, L.PLEN, w)
                    g.live_tick(lens, 16)
                    g.live_part_counts(0, cl, cp)
                    return cl[k]
                reach = sorted({length(w) for w in range(-1280, 1281)})
                length(-1280)
                seen, want = [length()], [0]
                for d in [1] * (len(reach) + 1) + [-1] * (len(reach) + 1):
                    g.live_len_step(0, k, d)
                    seen.append(length())
                    want.append(max(0, min(len(reach) - 1, want[-1] + d)))
                want = [reach[i] for i in want]
                if seen != want:
                    fails.append('LEN step loop %d SPLT%d part %d: %s, want %s' % (n, split + 1, k, seen, want))


def check_stop_restart(g, fails):
    """LEN and SEED turned during step 0, then STOP (step 0 runs again, anchored): kept."""
    lens = (ctypes.c_int * 8)(*([16] * 8))
    g.live_init()
    g.live_set(0, L.ON, 1)
    g.live_set(0, L.PITCH, L.PITCH_WALK)
    for step in list(range(16)) + [0]:
        g.live_tick(lens, 32)
        g.live_gate(0, step, 1)
    g.live_tick(lens, 32)
    g.live_set(0, L.SR_LEN, 7)
    g.live_set(0, L.SR_SEED, 777)
    g.live_stop()
    g.live_tick(lens, 32)
    if (g.live_get(0, L.SR_LEN), g.live_get(0, L.SR_SEED)) != (7, 777):
        fails.append('stop in step 0: LEN/SEED %d/%d, want 7/777'
                     % (g.live_get(0, L.SR_LEN), g.live_get(0, L.SR_SEED)))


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
    if g.live_get(1, L.PITCH) != 0 or [g.live_get_part(1, k, L.EN) for k in range(4)] != [1, 0, 0, 0]:
        fails.append('0.12 defaults: PTCH %d, parts enabled %s (want OFF, SPLT1)'
                     % (g.live_get(1, L.PITCH), [g.live_get_part(1, k, L.EN) for k in range(4)]))
    # WALK with a locked register comes back as the pattern restarts: on a 16-step track
    # the melody repeats every 64 steps under a 64-step master (per-track mode), and
    # drifts under INF; the notes stay in the keyboard's key (G minor pentatonic) (the
    # model, which the scenarios hold the C to)
    for master, want_period in ((64, True), (0, False)):
        tr = L.Track(1)
        tr.p[L.ON] = 1
        tr.p[L.PITCH] = L.PITCH_WALK
        tr.p[L.SR_SEED] = 77
        tr.p[L.P_RANGE], tr.p[L.P_WINDOW] = 24, 0     # two octaves, WRAP: the walk drifts
        tr.anchor = L.anchor_loops(master, 16)
        tr.set_kbd(7, 67)
        sr, c, notes = L.new_sr(tr.p, 1), (0, 0), []
        for _ in range(8):
            _, n, sr, c = tr.loop(sr, c, 16)
            notes += n
        if (notes[:64] == notes[64:]) != want_period or notes[:16] == notes[16:32]:
            fails.append('locked WALK, master %d: 64-step period %s' % (master, notes[:64] == notes[64:]))
        if any((x - 67) % 12 not in (0, 3, 5, 7, 10) for x in notes):
            fails.append('a PNMI keyboard: notes off G minor pentatonic: %s' % notes[:16])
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
    g.live_tick(lens, 16)
    tr = L.Track(1)
    tr.p[L.ON] = tr.p[L.PITCH] = 1
    tr.p[L.SR_SEED] = want
    _, notes, _, _, _ = tr.run(L.new_sr(tr.p, 1), (0, 0), 0, 16)
    got = [(g.live_gate(1, st, 1), g.live_note(1, st))[1] for st in range(16)]
    if got != notes:
        fails.append('notes after the seed roll: %s, model %s' % (got, notes))
    if g.live_set(1, L.SR_SEED, 0) != 1 or g.live_set(1, L.SR_SEED, 99999) != 32767:
        fails.append('SEED does not clamp to an s16 without 0')
    # NOTE (the octave) and the keyboard (the key, chromatic too): the notes are the
    # model's; only a change rebuilds
    g.live_set_entropy(ENTROPY(0))
    for note, ks, kr in ((75, -1, 60), (47, 2, 67), (62, 11, 49), (0, -1, 49), (127, 7, 61)):
        g.live_init()
        g.live_set(0, L.ON, 1)
        g.live_set(0, L.PITCH, L.PITCH_ABS)
        g.live_tick(lens, 16)
        g.live_set_note(0, note)
        g.live_set_kbd(0, ks, kr)
        if not g.live_tick(lens, 16):
            fails.append('a NOTE or keyboard change did not rebuild')
        g.live_set_note(0, note)
        g.live_set_kbd(0, ks, kr)
        if g.live_tick(lens, 16):
            fails.append('the same NOTE and keyboard again rebuilt')
        tr = L.Track(0)
        tr.p[L.ON] = 1
        tr.p[L.PITCH] = L.PITCH_ABS
        tr.set_note(note)
        tr.set_kbd(ks, kr)
        _, want, _, _, _ = tr.run(L.new_sr(tr.p, 0), (0, 0), 0, 16)
        got = [(g.live_gate(0, st, 1), g.live_note(0, st))[1] for st in range(16)]
        if got != want:
            fails.append('NOTE %d kbd %d/%d: notes %s, model %s' % (note, ks, kr, got, want))


PD_STUB = r"""
#include "base/pv.h"
extern const struct pv_register tur_register;
struct sq_clock sq_clock[SQ_TRACKS];
uint8_t *volatile fw_pattern, *volatile fw_project;
int pv_playing(void) { return 0; }
int pv_stopped(void) { return 1; }
int32_t sq_track_info(int32_t t, struct sq_track *out, uint32_t size) { (void)t; (void)out; (void)size; return -1; }
uint64_t sq_stored(int32_t t) { (void)t; return 0; }
void sq_rearm(uint32_t tracks) { (void)tracks; }
const struct pv_register *const pv_register[2] = { &tur_register, 0 };
extern const struct pv_rhythm euc_rhythm;
const struct pv_rhythm *const pv_rhythm[2] = { &euc_rhythm, 0 };
int seqpage_open_calls;
void seqpage_open(int k) { (void)k; seqpage_open_calls++; }
void pv_redraw(void) {}
"""


def check_pd_split(fails):
    """The split mods' project blocks (pveuclid 'PVEU', pvturing 'PVTU'; src/pdblock.h) on the
    host: versions 2 and 3, sparse, never EP_LEN; a seed rolled at ON is in pvturing's block;
    a round trip restores both; a version 1 'PVEU' (0.11) loads onto 0.11's defaults (SPLT4);
    another version is not read (an older 'PVTU' neither)."""
    import re
    P = {}
    for hdr, enum, pre in (('rhythm/rhythm.h', 'euc_param', 'EP'),
                           ('rhythm/rhythm.h', 'euc_part_param', 'EPP'),
                           ('turing/turing.h', 'tur_param', 'TP')):
        body = re.search(r'enum %s \{(.*?)\};' % enum, open(os.path.join(SRC, hdr)).read(), re.S).group(1)
        names = [n.strip() for n in re.sub(r'/\*.*?\*/', '', body, flags=re.S).split(',') if n.strip()]
        P[pre] = {n[len(pre) + 1:]: i for i, n in enumerate(names) if not n.endswith('_COUNT')}
    d = tempfile.mkdtemp()
    stub = os.path.join(d, 'stub.c')
    open(stub, 'w').write(PD_STUB)
    out = os.path.join(d, 'pd.so')
    mods = os.path.join(here, '..', 'mods')
    defs = ['-D%s=0x40000000' % n for n in ('LEDMGR_AT',)]
    # the glue's firmware pointers are 32-bit casts: fine on the ColdFire, not compiled for a 64-bit host
    defs += ['-Wno-unknown-warning-option', '-Wno-pointer-to-int-cast', '-Wno-int-to-pointer-cast',
             '-Wno-void-pointer-to-int-cast', '-Wno-int-to-void-pointer-cast']
    sdk = os.path.join(here, '..', 'ref', 'elekloader', 'elekloader', 'sdk', 'include')   # core3.h
    subprocess.check_call([os.environ.get('CC', 'cc'), '-O2', '-Wall', '-Werror', '-shared', '-fPIC', '-I', SRC, '-I', sdk, '-o', out] + defs +
                          [stub, os.path.join(mods, 'pveuclid', 'glue.c'), os.path.join(mods, 'pvturing', 'glue.c')] +
                          [os.path.join(ROOT, f) for f in ENGINE_FILES])
    h = ctypes.CDLL(out)
    for f in ('euc_get', 'euc_get_part', 'tur_get'):
        getattr(h, f).restype = ctypes.c_int
    eu = (ctypes.c_ubyte * 124).in_dll(h, 'euc_pd_data')
    tu = (ctypes.c_ubyte * 76).in_dll(h, 'tur_pd_data')
    val = [777777]
    cb = ENTROPY(lambda: val[0])
    EP, EPP, TP = P['EP'], P['EPP'], P['TP']

    def loaded(found):
        h.tur_pd_loaded(found)          # core's order: the register's block first
        h.tur_set_entropy(cb)
        h.euc_pd_loaded(found)

    def ticks():
        h.tur_ev_tick(None)
        h.euc_ev_tick(None)

    def entries(b):
        raw = bytes(b)
        used = int.from_bytes(raw[:4], sys.byteorder)
        p = raw[4:]
        n = p[1]
        off = 2 + 3 * n
        np = p[off] if off < used - 4 else 0
        end = 4 + off + (1 + 3 * np if np else 0)
        want_used = (end + 3) & ~3
        if used != want_used:
            fails.append('pd split: variable length word %d, want %d (n=%d np=%d)' % (used, want_used, n, np))
        g = set((p[2 + 3 * i], (p[3 + 3 * i] << 8 | p[4 + 3 * i])) for i in range(n))
        pat = set((p[off + 1 + 3 * i], (p[off + 2 + 3 * i] << 8 | p[off + 3 + 3 * i])) for i in range(np))
        return p[0], g, pat

    loaded(0)
    ticks()
    if entries(eu) != (2, set(), set()) or entries(tu) != (3, set(), set()):
        fails.append('pd split: fresh engines pack %r %r' % (entries(eu), entries(tu)))
    if int.from_bytes(bytes(eu)[:4], sys.byteorder) != 8 or int.from_bytes(bytes(tu)[:4], sys.byteorder) != 8:
        fails.append('pd split: fresh variable lengths not 8')
    h.euc_set(0, EP['DENS'], 96)
    h.euc_set(1, EP['ON'], 1)                   # takes a seed (through pv_register's use)
    h.euc_set(3, EP['MODE'], 1)
    h.euc_set_part(2, 1, EPP['DENS'], -40)
    h.euc_set(0, EP['LEN'], 16)                 # never saved
    h.tur_set(0, TP['P_RANGE'], 36)
    h.tur_set(2, TP['PITCH'], 2)
    h.tur_set_note(0, 63)                       # the track's: never saved
    seed = L.entropy_seed(val[0])
    ticks()
    pf = EP['ROT'] + 1 + 1 * len(EPP) + EPP['DENS']
    want_e = {(0 << 6 | EP['DENS'], 96), (3 << 6 | EP['MODE'], 1), (2 << 6 | pf, 0xffd8)}
    want_ep = {(0, 1 << 1)}
    want_t = {(1 << 6 | TP['SR_SEED'], seed), (0 << 6 | TP['P_RANGE'], 36)}
    want_tp = {(0, 2 << (3 * 2))}
    if entries(eu) != (2, want_e, want_ep) or entries(tu) != (3, want_t, want_tp):
        fails.append('pd split: blocks %r %r, want (%r,%r) (%r,%r)'
                     % (entries(eu), entries(tu), want_e, want_ep, want_t, want_tp))
    # Simulate core-dn1's CORE_PROJDATA_VARIABLE: only the first used bytes survive save/load!
    used_e = int.from_bytes(bytes(eu)[:4], sys.byteorder)
    used_t = int.from_bytes(bytes(tu)[:4], sys.byteorder)
    saved_e, saved_t = bytes(eu)[:used_e], bytes(tu)[:used_t]
    val[0] = 5                                  # a load must not keep a new roll
    loaded(0)
    for i in range(len(eu)):
        eu[i] = saved_e[i] if i < len(saved_e) else 0
    for i in range(len(tu)):
        tu[i] = saved_t[i] if i < len(saved_t) else 0
    loaded(1)
    if (h.euc_get(0, EP['DENS']) != 96 or h.euc_get(1, EP['ON']) != 1 or h.euc_get(3, EP['MODE']) != 1
            or h.euc_get_part(2, 1, EPP['DENS']) != -40 or h.euc_get(0, EP['LEN']) != 0
            or h.tur_get(1, TP['SR_SEED']) != seed or h.tur_get(0, TP['P_RANGE']) != 36
            or h.tur_get(2, TP['PITCH']) != 2 or h.tur_get(2, TP['SR_SEED']) != 0):
        fails.append('pd split: a round trip did not restore (seed %d)' % h.tur_get(1, TP['SR_SEED']))
    # Legacy fixed-size blocks (saved before 4.2 variable prefix): v1 and v2 PVEU still load!
    loaded(0)
    for i in range(len(eu)):
        eu[i] = 0
    eu[0], eu[1], eu[2], eu[3], eu[4] = 1, 1, EP['DENS'], 0, 99
    loaded(1)
    if ([h.euc_get_part(t, k, EPP['EN']) for t in range(4) for k in range(4)] != [1] * 16
            or h.euc_get(0, EP['DENS']) != 99):
        fails.append('pd split: a v1 block: EN %s DENS %d (want SPLT4, 99)'
                     % ([h.euc_get_part(t, k, EPP['EN']) for t in range(4) for k in range(4)],
                        h.euc_get(0, EP['DENS'])))
    loaded(0)
    for i in range(len(eu)):
        eu[i] = 0
    eu[0], eu[1], eu[2], eu[3], eu[4] = 2, 1, EP['DENS'], 0, 88
    loaded(1)
    if h.euc_get(0, EP['DENS']) != 88:
        fails.append('pd split: a legacy fixed v2 PVEU block did not load (got %d)' % h.euc_get(0, EP['DENS']))
    for v in (1, 2):                            # 0.11's and 0.12's 'PVTU': not read
        for i in range(len(tu)):
            tu[i] = 0
        tu[0], tu[1], tu[2], tu[3], tu[4] = v, 1, 2 << 6 | TP['P_RANGE'], 0, 48
        loaded(1)
        if h.tur_get(2, TP['P_RANGE']) != 12:
            fails.append('pd split: a v%d PVTU block was applied' % v)
    for v in (0, 3, 4):                         # not ours: the defaults
        for i in range(len(eu)):
            eu[i] = 0
        eu[0], eu[1], eu[2], eu[3], eu[4] = v, 1, EP['DENS'], 0, 99
        loaded(1)
        if h.euc_get(0, EP['DENS']) != 64:
            fails.append('pd split: a v%d block was applied' % v)
    h.tur_set_entropy(ENTROPY(0))


def main():
    g = load()
    rnd = random.Random(int(os.environ.get('TEST_LIVE_SEED', '2')))
    fails = []
    check_no_rhythm_rebuild(g, fails)
    check_trk(g, fails)
    check_dens_step(g, fails)
    check_len_step(g, fails)
    check_seed_note(g, fails)
    check_stop_restart(g, fails)
    check_pd_split(fails)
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
