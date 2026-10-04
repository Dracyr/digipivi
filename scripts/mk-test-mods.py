#!/usr/bin/env python3
"""Make the emulator-test variants of mods/live-euclid from its mod.json, so they never drift.

    python3 scripts/mk-test-mods.py

Each variant is mods/live-euclid-<name>/: symlinks to every source of the main
mod, and its mod.json with another id and -DLE_TEST=N (le.c's boot presets):
  test      (1) track 1 = E(5,16)
  srtest    (2) track 1 = an evolving shift-register rhythm
  pitchtest (3) as 2, plus the register's melody
Test builds also draw the page's debug counters. Not for release.

And the core-dn1 2.2 builds (docs/findings/core22.md), -DLE_CORE22: the same
mod plus lepd.c (settings saved with the project, a Mod Menu entry, ev_hold),
without the SOUND-menu row (sound.s, item.s and its site), which stays the
opener of the core 2.0a builds:
  c22       leuclid 0.6 (needs core-dn1 2.2: CORE=2.2 scripts/build-mod.sh)
  c22test   (1) as test, on core 2.2
"""
import json
import os

root = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'mods')
main = json.load(open(os.path.join(root, 'live-euclid', 'mod.json')))
VARIANTS = [('test', 'leuclidt', 1, 'track 1 preset to E(5,16)'),
            ('srtest', 'leuclids', 2, 'track 1 preset to an evolving shift-register pattern'),
            ('pitchtest', 'leuclidp', 3, 'track 1 preset to an evolving shift-register pattern and its melody')]
ids = [v[1] for v in VARIANTS]
def core22(m):
    """The core-dn1 2.2 form of a mod.json (main or test)."""
    m = json.loads(json.dumps(m))
    drop = ('sound.s', 'item.s')
    m['sources'] = [f for f in m['sources'] if f not in drop] + ['lepd.c']
    m['cflags'] = m['cflags'] + ['-DLE_CORE22']
    m.pop('defsym', None)                       # STR_CTOR, DRAWDOTS: item.s only
    m['sites'] = [x for x in m['sites'] if x['target'] != 'seqp_sound_hook']
    p = m['ports']['1.44']
    p['cflags'] = p['cflags'] + ['-DLE_CORE22']
    p.pop('defsym', None)
    p['sites'] = [x for x in p['sites'] if x['target'] != 'seqp_sound_hook']
    m['subscribe'] = m['subscribe'] + [{'event': 'ev_hold', 'fn': 'le_hold', 'order': 40}]
    m['contribute'] = [
        {'to': 'core_menu', 'order': 40, 'data': '00000000', 'relocs': [[0, 'abs32', 'sym:le_menu', 0]]},
        {'to': 'core_projdata', 'order': 40, 'data': '00000000', 'relocs': [[0, 'abs32', 'sym:le_pd', 0]]}]
    names = [n for n in m['resources']['names'] if n != 'ui:SOUND SEQUENCER']
    m['resources']['names'] = names + ['projdata:LEUC']
    m['description'] = m['description'].replace(
        'FUNC+TRIG (SOUND menu) > SEQUENCER', 'hold a track key (Mod Menu) > EUCLID SEQUENCER').replace(
        'Settings are not saved across power-off.', 'Settings are saved with the project. Needs core-dn1 2.2.')
    return m


def write(name, m):
    d = os.path.join(root, 'live-euclid-' + name)
    os.makedirs(d, exist_ok=True)
    for f in os.listdir(d):
        if f != 'mod.json':
            os.remove(os.path.join(d, f))
    for f in m['sources'] + ['seqpage.h']:
        src = os.path.join(root, 'live-euclid', f)
        if os.path.exists(src):
            os.symlink(os.path.join('..', 'live-euclid', f), os.path.join(d, f))
    with open(os.path.join(d, 'mod.json'), 'w') as fh:
        json.dump(m, fh, indent=1)
        fh.write('\n')
    print('wrote', d)


for name, mid, n, what in VARIANTS:
    m = json.loads(json.dumps(main))
    m['id'] = mid
    m['title'] = 'Live Euclid (emulator test %d)' % n
    m['category'] = 'Tests'
    m['description'] = 'Live Euclid with %s at boot, for the emulator tests. Not for release.' % what
    m['cflags'] = m['cflags'] + ['-DLE_TEST=%d' % n]
    m['ports']['1.44']['cflags'] = m['ports']['1.44']['cflags'] + ['-DLE_TEST=%d' % n]
    m['conflicts'] = ['leuclid'] + [i for i in ids if i != mid]
    write(name, m)

c22 = core22(main)
c22['version'] = '0.6'
write('c22', c22)
t = core22(json.load(open(os.path.join(root, 'live-euclid-test', 'mod.json'))))
t['id'] = 'leuclidt22'
t['title'] = 'Live Euclid (emulator test 1, core 2.2)'
t['conflicts'] = t['conflicts'] + ['leuclidt']
write('c22test', t)
