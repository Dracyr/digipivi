#!/usr/bin/env python3
"""pvperform's scenes and macros in digiemu (DN mk1 1.44), audio block by audio block, against
the engine (src/perform.c).

    DNOS=1.44 ref/digiemumac/.venv/bin/python tools/performcheck.py FOLDER SCRIPT [--png DIR]
        [--every N] [--kit-back] [--expect-writes]

FOLDER: a settled fwcheck work folder of a build with pvperform (the release, or pvbase +
pvperform). SCRIPT: a key script (tools/keyscript.py). Every Nth audio block (default 15,
~100 a second) the tool takes, at the entry of perform_block (pvbase's ev_render_params), the
block's words as the firmware smoothed them (8 voices and the FX record, 79 each), the voice
-> track table, and the fader, the knobs and the glide state in RAM; and at the controller
stage the site's tail jump enters (0x4009c078), the words as pvperform left them; and which
voices sound (the glue's rule, worked out here from the amp envelopes and the started masks:
a voice that does not keeps the firmware's words, so the model skips it too). The
settings the list is compiled from (the locks, the macros' destinations, A, B, the ranges)
are taken when perform_compile flips the list the interrupt reads. The model is the host
build of perform.c (tools/test_perform.py) set to the same settings, compiled, and applied
to the same words: every word of the block, and the glide state after it, must match. At
every snap (the UI task between actions) the settings must be the ones last compiled: a
change the glue did not compile would play stale values.

A skipped voice must not be heard: its peak after the amp envelope, in this interrupt's mix
and the two that use the block's words (the filter and the envelope run a block behind, the
second CPU's render two), stays below -90 dB of full scale.
So the check holds the mod's integration to the engine: the words pvbase passes, the voice
-> track table, the FX record's place, a compiled list in step with the settings (a stale
one plays other values), and no other code touching the words between. Per snap it prints
the page's state, track 1's first voice's words where something is locked or routed, and
the count of blocks so far that changed a word; --watch T:SLOT adds that word of track T's
voices (T 4: the FX) in the last block checked, as the firmware made it and as left (e.g.
0:74, track 1's delay send). --expect-writes: fail if no block changed
a word. --kit-back: fail unless the four Sounds' and the FX's kit words at the end are
those at the start (RECORD puts every tweak back; the engine never writes the kit).
--png DIR: every snap as a panel PNG. Exit 1 on any difference.
Ported from the scenes spike's scncheck.py (which printed; this compares).
"""
import ctypes, json, os, struct, sys
here = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, here)
import snapcompare as sc
import keyscript
import test_perform as T
from livecheck import symbols
from ledsnap import Leds, render
from unicorn import UC_HOOK_CODE, UC_HOOK_MEM_WRITE
from unicorn.m68k_const import UC_M68K_REG_A7

CONTROLLERS = 0x4009c078                # the controller stage (src/dn1_144.h DN_AUDIO_CONTROLLERS)
AFTER_AMP = 0x4009e11c                  # the ISR past the voices' amp envelopes (0x40096a8c)
AMP_ENV, AMP_SILENT = 0x4138f2f0, 0x10000   # src/dn1_144.h DN_AMP_ENV, DN_AMP_SILENT
STARTED_LAST = 0x80001f70               # DN_VOICE_STARTED_LAST
VOICE_TRACK = 0x80003f8c     # src/dn1_144.h DN_VOICE_TRACK: s32[8], the track each voice plays
VOICE_OUT = 0x80004110                  # each voice's 32 samples (s32), 128 bytes a voice
HEARD = 1 << 16                         # a skipped voice's peak after its envelope must stay below (-90 dB)
BLOCK_VOICE0 = 9                        # blk80 + 2 * (9 + 79 v + s)
NWORDS = T.SLOTS * (T.VOICES + 1)
PROJECT_PP, KITACTIVE, SOUND0, SOUND_SIZE, OBJ_DATA, SOUND_PARAMS = 0x419f0de0, 0x250, 0x60, 0x328, 0x10, 0x14
ENGINE_KIT, KIT_FX = 0x80003f54, 0x530


def main():
    argv = sys.argv[1:]
    opt = {}
    for flag, n in (('--png', 1), ('--every', 1), ('--kit-back', 0), ('--expect-writes', 0), ('--watch', 1)):
        if flag in argv:
            i = argv.index(flag)
            opt[flag] = argv[i + 1] if n else True
            del argv[i:i + 1 + n]
    folder, script = argv[:2]
    every = int(opt.get('--every', 15))
    watch = tuple(int(x) for x in opt['--watch'].split(':')) if '--watch' in opt else None
    png = opt.get('--png')
    if png:
        os.makedirs(png, exist_ok=True)
    sym = symbols(folder)
    g = T.load()
    s = sc.session(folder)
    uc = s.m.uc
    rd = lambda a, n: bytes(uc.mem_read(a, n))
    u32 = lambda a: struct.unpack('>I', rd(a, 4))[0]
    leds = Leds(s) if png else None
    st = {'blocks': 0, 'checked': 0, 'writes': 0, 'bad': [], 'pending': None, 'skipped': 0, 'quiet': []}

    COMPILED = (('perform_locks', T.LOCKS * 6), ('perform_dests', T.MACROS * T.DESTS * 4),
                ('perform_a1', 1), ('perform_b1', 1), ('perform_low', 2 * 2 * T.SLOTS),
                ('perform_high', 2 * 2 * T.SLOTS))
    LIVE = (('perform_fader', 4), ('perform_knob', T.MACROS), ('perform_glide', 4),
            ('perform_knob_glide', 4 * T.MACROS))

    def settings(which=COMPILED + LIVE):
        """the engine's settings and glide state as raw RAM"""
        return {k: rd(sym[k], n) for k, n in which}
    compiled = {'now': settings(COMPILED)}

    def flip(*_):                       # perform_compile flips the list: what it was built from
        compiled['now'] = settings(COMPILED)

    def entry(u, a, n, d):
        st['blocks'] += 1
        if st['blocks'] % every or not uc.mem_read(sym['pvperform:ready'], 4)[3]:
            return
        sp = u.reg_read(UC_M68K_REG_A7)
        words, vt = u32(sp + 4), VOICE_TRACK
        st['pending'] = (rd(words, 2 * NWORDS), list(struct.unpack('>8i', rd(vt, 32))),
                         dict(compiled['now'], **settings(LIVE)), sounding(words))

    def sounding(words):
        """bit v: voice v can be heard (src/dn1_144.h DN_AMP_*; glue.c sounding)"""
        mask = u32(words - 2 * BLOCK_VOICE0 - 72) | u32(STARTED_LAST)
        env = struct.unpack('>24i', rd(AMP_ENV, 96))
        for v in range(T.VOICES):
            if env[3 * v] not in (0, 4) or env[3 * v + 2] <= -AMP_SILENT:
                mask |= 1 << v
        return mask & 0xff

    def amp(u, a, n, d):                # the mixes after a checked block: its skipped voices quiet
        if not st['quiet']:
            return
        out = rd(VOICE_OUT, 128 * T.VOICES)
        for q in st['quiet']:
            for v in range(T.VOICES):
                if q[0] >> v & 1:
                    peak = max(abs(x) for x in struct.unpack('>32i', out[128 * v:128 * v + 128]))
                    if peak >= HEARD and len(st['bad']) < 8:
                        st['bad'].append('%d ms: voice %d skipped and heard (peak %d)' % (s.ms, v, peak))
            q[1] -= 1
        st['quiet'] = [q for q in st['quiet'] if q[1]]

    def controllers(u, a, n, d):
        if not st['pending']:
            return
        inp, vt, raw, mask = st['pending']
        st['pending'] = None
        blk80 = u32(u.reg_read(UC_M68K_REG_A7) + 4)
        got = rd(blk80 + 2 * BLOCK_VOICE0, 2 * NWORDS)
        st['last'] = (inp, got, vt)
        after = settings()
        want, glide = model(raw, inp, vt, mask)
        skipped = ~mask & sum(1 << v for v in range(T.VOICES) if 0 <= vt[v] < T.FX) & 0xff
        st['skipped'] += bin(skipped).count('1')
        if skipped:
            st['quiet'].append([skipped, 3])
        st['checked'] += 1
        st['writes'] += got != inp
        if got != want or glide != (after['perform_glide'], after['perform_knob_glide']):
            if len(st['bad']) < 8:
                diff = [i for i in range(NWORDS) if got[2 * i:2 * i + 2] != want[2 * i:2 * i + 2]][:6]
                st['bad'].append('%d ms: words %s %s; glide %s' % (
                    s.ms, [(i // T.SLOTS, i % T.SLOTS, struct.unpack('>h', got[2 * i:2 * i + 2])[0],
                            struct.unpack('>h', want[2 * i:2 * i + 2])[0]) for i in diff],
                    'vt %s' % vt, glide != (after['perform_glide'], after['perform_knob_glide'])))

    def model(raw, inp, vt, mask):
        """the host engine on the same settings and words -> (words, (glide, knob glide)) as RAM"""
        g.perform_init()
        for name, arr in (('perform_low', g.low), ('perform_high', g.high)):
            v = struct.unpack('>%dh' % (2 * T.SLOTS), raw[name])
            for k in range(2):
                for i in range(T.SLOTS):
                    arr[k][i] = v[k * T.SLOTS + i]
        for i in range(T.LOCKS):
            sc1, tr, sl, md, val = struct.unpack('>4Bh', raw['perform_locks'][6 * i:6 * i + 6])
            g.locks[i].scene1, g.locks[i].track, g.locks[i].slot, g.locks[i].mode, g.locks[i].value = sc1, tr, sl, md, val
        for m in range(T.MACROS):
            for d in range(T.DESTS):
                tr, sl1, dep, _ = struct.unpack('>BBbB', raw['perform_dests'][4 * (4 * m + d):4 * (4 * m + d) + 4])
                g.dests[m][d].track, g.dests[m][d].slot1, g.dests[m][d].depth = tr, sl1, dep
        g.a1.value, g.b1.value = raw['perform_a1'][0], raw['perform_b1'][0]
        g.fader.value = struct.unpack('>i', raw['perform_fader'])[0]
        g.glide.value = struct.unpack('>i', raw['perform_glide'])[0]
        for m, (k, kg) in enumerate(zip(raw['perform_knob'], struct.unpack('>8i', raw['perform_knob_glide']))):
            g.knob[m], g.knob_glide[m] = k, kg
        g.perform_compile()
        w = (ctypes.c_short * NWORDS)(*struct.unpack('>%dh' % NWORDS, inp))
        g.perform_apply(w, (ctypes.c_int * 8)(*vt), mask)
        return (struct.pack('>%dh' % NWORDS, *w),
                (struct.pack('>i', g.glide.value), struct.pack('>8i', *g.knob_glide)))

    uc.hook_add(UC_HOOK_CODE, entry, begin=sym['perform_block'], end=sym['perform_block'])
    uc.hook_add(UC_HOOK_CODE, controllers, begin=CONTROLLERS, end=CONTROLLERS)
    uc.hook_add(UC_HOOK_CODE, amp, begin=AFTER_AMP, end=AFTER_AMP)
    uc.hook_add(UC_HOOK_MEM_WRITE, flip, begin=sym['pvperform:live'], end=sym['pvperform:live'] + 3)

    def kit():
        out = []
        proj = u32(PROJECT_PP)
        for t in range(4):
            snd = u32(proj + KITACTIVE + SOUND0 + SOUND_SIZE * t + OBJ_DATA)
            out.append(rd(snd + SOUND_PARAMS, 2 * T.SLOTS))
        out.append(rd(u32(ENGINE_KIT) + KIT_FX, 2 * T.SLOTS))
        return out

    def report(label):
        raw = settings()
        stale = [k for k, _ in COMPILED if raw[k] != compiled['now'][k]]
        if stale:
            st['bad'].append('%s: %s changed and not compiled' % (label, stale))
        g8 = lambda k: rd(sym[k], 1)[0]
        locks = [struct.unpack('>4Bh', raw['perform_locks'][6 * i:6 * i + 6]) for i in range(T.LOCKS)]
        locks = [(x[0] - 1, x[1], x[2], x[3], x[4]) for x in locks if x[0]]
        dests = [(m, d) + struct.unpack('>BBb', raw['perform_dests'][4 * (4 * m + d):4 * (4 * m + d) + 3])
                 for m in range(T.MACROS) for d in range(T.DESTS)]
        dests = [(m, d, tr, sl1 - 1, dep) for m, d, tr, sl1, dep in dests if sl1]
        info = {'on': g8('perform_on'), 'view': g8('perform_view'), 'a': g8('perform_a1') - 1,
                'b': g8('perform_b1') - 1, 'fader': struct.unpack('>i', raw['perform_fader'])[0],
                'glide': struct.unpack('>i', raw['perform_glide'])[0], 'rec': g8('perform_rec1') - 1,
                'armed': g8('perform_armed1') - 1, 'mode': g8('perform_mode'), 'scope': g8('perform_scope'),
                'knobs': list(raw['perform_knob']), 'locks': locks, 'dests': dests,
                'captures': u32(sym['perform_captures']), 'fires': u32(sym['perform_fires']),
                'step': u32(sym['pv_clocks'] + 4),
                'blocks': st['checked'], 'writes': st['writes']}
        if watch and 'last' in st:      # the track's voices: the word in and out
            inp, got, vt = st['last']
            t, slot = watch
            word = lambda b, v: struct.unpack('>h', b[2 * (T.SLOTS * v + slot):2 * (T.SLOTS * v + slot) + 2])[0]
            info['watch'] = [(v, word(inp, v), word(got, v)) for v in
                             ([i for i in range(T.VOICES) if vt[i] == t] if t < T.FX else [T.VOICES])]
        print('%-12s %6d ms  %s' % (label, s.ms, json.dumps(info)))
        if png:
            ix = leds.read()
            render(s.frames[-1][1] if s.frames else None, ix, leds.st.palette, os.path.join(png, label + '.png'))

    def steps(s_, todo):
        marks = []
        for x in todo:
            if x[0] == 'snap':
                report(x[1])
            else:
                marks += keyscript.run_script(s, [x]) or []
            if s.halted:
                sys.exit('halted: %s' % s.halted)
        return marks
    kit0 = kit()
    keyscript.run(s, sym, open(script).read(), steps_fn=steps)
    kit1 = kit()
    s.close()
    fail = list(st['bad'])
    if st['checked'] == 0:
        fail.append('no block checked')
    if '--expect-writes' in opt and not st['writes']:
        fail.append('no block changed a word')
    if '--kit-back' in opt:
        for r in range(5):
            diff = [i for i in range(T.SLOTS) if kit0[r][2 * i:2 * i + 2] != kit1[r][2 * i:2 * i + 2]]
            if diff:
                fail.append('the kit changed: record %d slots %s' % (r, diff))
    for f in fail:
        print('  FAIL ' + f)
    print('%s: %d blocks of %d checked against the model, %d changed words, %d silent voices skipped, %s' % (
        os.path.basename(script).rsplit('.', 1)[0], st['checked'], st['blocks'], st['writes'], st['skipped'],
        'FAIL' if fail else 'ok'))
    sys.exit(1 if fail else 0)


if __name__ == '__main__':
    main()
