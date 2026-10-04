#!/usr/bin/env python3
"""Make the emulator-test variants of mods/live-euclid from its mod.json, so they never drift.

    python3 scripts/mk-test-mods.py

Each variant is mods/live-euclid-<name>/: symlinks to every source of the main
mod, and its mod.json with another id and -DLE_TEST=N (le.c's boot presets):
  test      (1) track 1 = E(5,16)
  srtest    (2) track 1 = an evolving shift-register rhythm
  pitchtest (3) as 2, plus the register's melody
Test builds also draw the page's debug counters. Not for release.
"""
import json
import os

root = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'mods')
main = json.load(open(os.path.join(root, 'live-euclid', 'mod.json')))
VARIANTS = [('test', 'leuclidt', 1, 'track 1 preset to E(5,16)'),
            ('srtest', 'leuclids', 2, 'track 1 preset to an evolving shift-register pattern'),
            ('pitchtest', 'leuclidp', 3, 'track 1 preset to an evolving shift-register pattern and its melody')]
ids = [v[1] for v in VARIANTS]
for name, mid, n, what in VARIANTS:
    d = os.path.join(root, 'live-euclid-' + name)
    os.makedirs(d, exist_ok=True)
    for f in os.listdir(d):
        if f != 'mod.json':
            os.remove(os.path.join(d, f))
    for f in main['sources'] + ['seqpage.h']:
        src = os.path.join(root, 'live-euclid', f)
        if os.path.exists(src):
            os.symlink(os.path.join('..', 'live-euclid', f), os.path.join(d, f))
    m = json.loads(json.dumps(main))
    m['id'] = mid
    m['title'] = 'Live Euclid (emulator test %d)' % n
    m['category'] = 'Tests'
    m['description'] = 'Live Euclid with %s at boot, for the emulator tests. Not for release.' % what
    m['cflags'] = m['cflags'] + ['-DLE_TEST=%d' % n]
    m['ports']['1.44']['cflags'] = m['ports']['1.44']['cflags'] + ['-DLE_TEST=%d' % n]
    m['conflicts'] = ['leuclid'] + [i for i in ids if i != mid]
    with open(os.path.join(d, 'mod.json'), 'w') as fh:
        json.dump(m, fh, indent=1)
        fh.write('\n')
    print('wrote', d)
