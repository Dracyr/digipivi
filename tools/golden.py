#!/usr/bin/env python3
"""Golden tests: what a user sees and hears, per feature, against a recorded run.

    DNOS=1.44 ref/digiemumac/.venv/bin/python tools/golden.py FOLDER NAME... [--update] [--dir DIR]

FOLDER: a settled fwcheck work folder of the release build. NAME: a feature,
tests/golden/NAME.keys (a key script, tools/keyscript.py: set lines preset
the engine; start with tests/fixed-seed.keys' lines so the register is the
same in every build). Per snap it records
  - the screen (the OLED),
  - every key LED (palette indices, tools/ledsnap.py; TEMPO, blinking on the
    beat, is left out of the compare),
  - the steps fired since the snap before, every track: [track, step, note],
While the sequencer plays, a snap or a key or encoder event first waits for
the middle of track 1's step (from its last two steps): a screen or LED
drawn, or a key taken, near a step boundary lands on one step or the next
depending on the code's timing, not on the mod.
writes out/golden/NAME/ (golden.json and a PNG per snap: the OLED over the
trig keys and page LEDs) and compares with tests/golden/NAME/golden.json:
per snap "same" or what differs. --update makes the run the golden (also
its PNGs, for review). --dir: the goldens' folder (default tests/golden;
another set of mods has its own, scripts/emu-suite.sh). A build with no
symbol map (stock) runs scripts with no set lines. Exit 1 if any feature
differs or has no golden.
"""
import hashlib, json, os, shutil, struct, sys
here = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, here)
import snapcompare as sc
import keyscript
from livecheck import symbols, GATE, PASSED, EVENT
from ledsnap import Leds, render
from unicorn import UC_HOOK_CODE
from unicorn.m68k_const import UC_M68K_REG_D1, UC_M68K_REG_D3, UC_M68K_REG_D4, UC_M68K_REG_A2

ROOT = os.path.join(here, '..')
# LEDs whose state at a snap depends on timing, not on the mod: TEMPO (27) blinks on the beat
IGNORE_LEDS = {27}


def record(folder, script, out):
    """-> [{'snap', 'ms', 'screen', 'leds', 'fires'}] for the script on folder; PNGs into out."""
    s = sc.session(folder)
    uc = s.m.uc
    leds = Leds(s)
    fires, last = [], {}                # last: track -> the fire waiting for its note

    def passed(u, a, n, d):
        if u.reg_read(UC_M68K_REG_D1) & 1:
            t = u.reg_read(UC_M68K_REG_D4) & 0xff
            last[t] = [t, u.reg_read(UC_M68K_REG_D3) & 0xff, None]
            fires.append(last[t])

    def event(u, a, n, d):
        f = last.pop(u.reg_read(UC_M68K_REG_D4) & 0xff, None)
        if f:
            f[2] = bytes(u.mem_read(u.reg_read(UC_M68K_REG_A2) + 0x18, 1))[0]
    steps_at = []                       # when track 1's steps were evaluated (ms)

    def gate(u, a, n, d):
        if u.reg_read(UC_M68K_REG_D4) & 0xff == 0:
            steps_at.append(s.ms)
    uc.hook_add(UC_HOOK_CODE, passed, begin=PASSED, end=PASSED)
    uc.hook_add(UC_HOOK_CODE, event, begin=EVENT, end=EVENT)
    uc.hook_add(UC_HOOK_CODE, gate, begin=GATE, end=GATE)
    snaps = []

    def period():
        """playing (a step in the last 400 ms): track 1's step length, else None"""
        if len(steps_at) < 2 or s.ms - steps_at[-1] > 400:
            return None
        p = steps_at[-1] - steps_at[-2]
        return p if 20 < p < 400 else None

    def mid_step(label):
        """playing: keep an event between a quarter and three quarters of track 1's step;
        before, run on to the middle; after, to the next step's middle. Near three quarters
        either step can happen: warn, so the story waits in steps (steps N) or moves it."""
        p = period()
        if p is None:
            return
        phase = s.ms - steps_at[-1]
        if abs(phase - 0.75 * p) < 0.1 * p:
            print('  warning: %s is %.0f ms into a %.0f ms step, near three quarters: use steps N'
                  % (label, phase, p), file=sys.stderr)
        if phase < 0.25 * p:
            s.run_ms(0.5 * p - phase)
        elif phase > 0.75 * p:
            s.run_ms(1.5 * p - phase)

    def wait_steps(n):
        """steps N: N more steps of track 1, then to the middle of the next"""
        want = len(steps_at) + n
        for _ in range(4000):
            if len(steps_at) >= want:
                break
            s.run_ms(5)
        else:
            sys.exit('steps %d: the sequencer is not playing' % n)
        p = period() or 167
        s.run_ms(max(0.0, 0.5 * p - (s.ms - steps_at[-1])))

    def steps(s_, todo):
        for st in todo:
            kind = st[0]
            if kind in ('tap', 'press', 'release', 'turn'):
                mid_step('%s %s' % (kind, st[1]))
            if kind == 'wait':
                s.run_ms(st[1])
            elif kind == 'tap':
                s.tap(s.code(st[1]), hold_ms=st[2], after_ms=st[3])
            elif kind == 'press':
                s.press(s.code(st[1])); s.run_ms(st[2])
            elif kind == 'release':
                s.release(s.code(st[1])); s.run_ms(st[2])
            elif kind == 'turn':
                s.turn(s.encoder(st[1]), st[2], after_ms=st[3])
            elif kind == 'snap':
                mid_step('snap ' + st[1])
                ix = leds.read()
                fb = s.frames[-1][1] if s.frames else None
                snaps.append({'snap': st[1], 'ms': round(s.ms),
                              'screen': hashlib.sha1(bytes(fb)).hexdigest()[:16] if fb is not None else None,
                              'leds': ix, 'fires': [list(f) for f in fires]})
                del fires[:]
                render(fb, ix, leds.st.palette, os.path.join(out, st[1] + '.png'))
            if s.halted:
                sys.exit('halted: %s' % s.halted)
    try:
        sym = symbols(folder)
    except SystemExit:                  # no map: stock firmware (scripts with no set lines)
        sym = {}
    keyscript.run(s, sym, open(script).read(), steps_fn=steps, wait_steps=wait_steps)
    s.close()
    return snaps


def compare(got, want):
    """-> lines, one per snap that differs (empty: the same)"""
    out = []
    w = {x['snap']: x for x in want}
    for g in got:
        x = w.pop(g['snap'], None)
        if x is None:
            out.append('%s: new snap' % g['snap'])
            continue
        d = []
        if g['screen'] != x['screen']:
            d.append('screen')
        leds = [i for i, (a, b) in enumerate(zip(g['leds'], x['leds'])) if a != b and i not in IGNORE_LEDS]
        if leds:
            d.append('leds %s' % leds)
        if g['fires'] != x['fires']:
            d.append('fires: %s, golden %s' % (g['fires'][:8], x['fires'][:8]))
        if d:
            out.append('%s: %s' % (g['snap'], '; '.join(d)))
    out += ['%s: missing' % k for k in w]
    return out


if __name__ == '__main__':
    update = '--update' in sys.argv
    argv = [a for a in sys.argv[1:] if a != '--update']
    gdirs = os.path.join(ROOT, 'tests', 'golden')
    if '--dir' in argv:
        i = argv.index('--dir')
        gdirs = os.path.abspath(argv[i + 1])
        del argv[i:i + 2]
    folder, *names = argv
    bad = 0
    for name in names:
        out = os.path.join(ROOT, 'out', 'golden', os.path.basename(gdirs), name)
        shutil.rmtree(out, ignore_errors=True)
        os.makedirs(out)
        snaps = record(folder, os.path.join(ROOT, 'tests', 'golden', name + '.keys'), out)
        with open(os.path.join(out, 'golden.json'), 'w') as fh:     # a snap per line: diffs read well
            fh.write('[\n' + ',\n'.join(json.dumps(x) for x in snaps) + '\n]\n')
        gdir = os.path.join(gdirs, name)
        gfile = os.path.join(gdir, 'golden.json')
        if update:
            shutil.rmtree(gdir, ignore_errors=True)
            shutil.copytree(out, gdir)
            print('%-14s golden updated: %d snaps' % (name, len(snaps)))
            continue
        if not os.path.exists(gfile):
            print('%-14s NO GOLDEN (--update makes this run the golden)' % name)
            bad += 1
            continue
        diff = compare(snaps, json.load(open(gfile)))
        print('%-14s %s' % (name, 'same: %d snaps' % len(snaps) if not diff else 'DIFFERS'))
        for line in diff:
            print('    ' + line)
        bad += bool(diff)
    sys.exit(1 if bad else 0)
