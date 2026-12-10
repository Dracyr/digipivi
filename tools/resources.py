#!/usr/bin/env python3
"""The mods' resource figures, as modwerk's module contract asks them: memory, stack, load.

    python3 tools/resources.py OUTDIR MOD...   (after make release; the load after make load)

Writes OUTDIR/resources.json and OUTDIR/RESOURCES.md. Per mod: memoryBytes (.run + .bss +
its table entries, from the .elemod; the link adds alignment only), fastBytes, the deepest
stack of its entry points (out/stack.json, tools/stackcheck.py), and its load, method
emulator (out/load.json, tools/loadprobe.py, on out/dn144-prerelease.syx; omitted when there is none).
"""
import glob, hashlib, json, os, sys

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')
LOAD_CONDITIONS = ('digiemu 0.3 cycle model (MCF5441x manual timings, 250 MHz, zero-wait memory), '
                   'tests/cost-s1.keys: the factory pattern playing on Digitone mk1 OS 1.44, track 1 '
                   'with a BOOL part on SRC SR and PTCH TRIG, then PROB and DENS turned')
# a mod whose cost-s1 run does not exercise it: its own script (make load), its own conditions
LOAD_OWN = {'pvperform': ('load-perform.json', 'tests/cost-perform-voices.keys: the factory pattern playing '
                          'on Sounds that hold every note (all 8 voices sounding), pvperform at the worst '
                          'case (32 macro destinations, two scenes setting every macro, every '
                          'knob up), its page open, knobs and the fader turned')}


def elemod(m):
    return json.load(open(sorted(glob.glob(os.path.join(ROOT, 'out', m + '-*.elemod')))[-1]))


def memory(e):
    s = e['sections']
    return (s.get('.run', {}).get('len', 0) + s.get('.bss', {}).get('size', 0)
            + sum(len(c['data']) // 2 for c in e['contribute'])
            + sum(c['entry'] for c in e['collections'].values())), s.get('.fast', {}).get('len', 0)


def main(out, mods_shipped):
    stack = json.load(open(os.path.join(ROOT, 'out', 'stack.json')))
    syx = sorted(glob.glob(os.path.join(ROOT, 'out', 'dn144-prerelease.syx')))[-1]
    build = 'dn1-' + hashlib.sha256(open(syx, 'rb').read()).hexdigest()[:10]

    def measured(name):
        lp = os.path.join(ROOT, 'out', name)
        ld = json.load(open(lp)) if os.path.exists(lp) else None
        if ld and ld.get('build') != build:
            sys.exit('out/%s measured %s, the release is %s: make load' % (name, ld.get('build'), build))
        return ld
    load = measured('load.json')
    mods = {}
    for m in mods_shipped:
        e = elemod(m)
        mem, fast = memory(e)
        mine = [r for r in stack if r['entry'].startswith(m + ':')]
        deep = max(mine, key=lambda r: r['bytes'])
        row = {'version': e['version'], 'memoryBytes': mem, 'fastBytes': fast,
               'stack': {'bytes': deep['bytes'], 'entry': deep['entry'],
                         'firmware_calls_outside': bool(deep['firmware_calls'])}}
        own, conditions = LOAD_OWN.get(m, (None, LOAD_CONDITIONS))
        ld = measured(own) if own else load
        if ld:
            segs = {s['segment']: s['mods'].get(m, {}).get('share', 0) for s in ld['segments']}
            row['load'] = {'method': 'emulator', 'playing': segs.get('playing', 0), 'peak': max(segs.values()),
                           'peak_segment': max(segs, key=segs.get), 'conditions': conditions}
        mods[m] = row
    json.dump(mods, open(os.path.join(out, 'resources.json'), 'w'), indent=1)
    lines = ['Resources per mod (tools/resources.py). memoryBytes: .run + .bss + table entries, of the',
             '1.25 MiB the core and every mod share (core-dn1 4.0). Stack: the deepest entry point, frames and return',
             'addresses (firmware callees not included). Load: share of the main CPU\'s core cycles.', '',
             '| mod | memoryBytes | fastBytes | stack (entry) | load playing | load peak |',
             '|---|---|---|---|---|---|']
    for m, r in mods.items():
        ld = r.get('load')
        lines.append('| %s %s | %d | %d | %d (%s) | %s | %s |' % (
            m, r['version'], r['memoryBytes'], r['fastBytes'], r['stack']['bytes'], r['stack']['entry'],
            '%.2f%%' % (100 * ld['playing']) if ld else '-',
            '%.2f%% (%s)' % (100 * ld['peak'], ld['peak_segment']) if ld else '-'))
    if load:
        lines += ['', 'Load: ' + LOAD_CONDITIONS + '.']
    for m, (_, conditions) in LOAD_OWN.items():
        if mods.get(m, {}).get('load'):
            lines += ['', 'Load of %s: %s.' % (m, conditions)]
    open(os.path.join(out, 'RESOURCES.md'), 'w').write('\n'.join(lines) + '\n')
    print('\n'.join(lines[4:]))


if __name__ == '__main__':
    main(sys.argv[1], sys.argv[2:])
