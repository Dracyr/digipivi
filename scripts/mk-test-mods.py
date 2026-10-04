#!/usr/bin/env python3
"""Make the variants of mods/live-euclid from its mod.json, so they never drift.

    python3 scripts/mk-test-mods.py

mods/live-euclid is leuclid for core-dn1 2.2 (the main build): settings saved
with the project (lepd.c), a Mod Menu entry, ev_hold, and the p-lockable
DENS/CLU/ROT offsets on a mod page (plock.c, docs/findings/plocks.md).

Each variant is mods/live-euclid-<name>/: symlinks to every source of the main
mod, and its mod.json with another id and -DLE_TEST=N (le.c's boot presets):
  test      (1) track 1 = E(5,16)
  srtest    (2) track 1 = an evolving shift-register rhythm
  pitchtest (3) as 2, plus the register's melody
Test builds also draw the page's debug counters. Not for release. They
build on core 2.2, like the main mod.

And the core-dn1 2.0a fallback (the core elekloader v0.4.0 bundles):
  c20       leuclid 0.8-c20 (0.8's engine and page, unsaved): no project data, Mod Menu,
            parameter slots or mod page; the SOUND menu's SEQUENCER row (sound.s, item.s and their
            site) opens the page. CORE=2.0a scripts/build-mod.sh live-euclid-c20
            (build-mod.sh picks 2.0a by itself for a *-c20 mod).
"""
import json
import os

root = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'mods')
main = json.load(open(os.path.join(root, 'live-euclid', 'mod.json')))
VARIANTS = [('test', 'leuclidt', 1, 'track 1 preset to E(5,16)'),
            ('srtest', 'leuclids', 2, 'track 1 preset to an evolving shift-register pattern'),
            ('pitchtest', 'leuclidp', 3, 'track 1 preset to an evolving shift-register pattern and its melody')]
ids = [v[1] for v in VARIANTS]

# core 2.2 only: sources, the hold handler, the tables core 2.0a does not have, their claims
C22_SOURCES = ('lepd.c', 'plock.c')
C22_EVENTS = ('ev_hold',)
C22_RESOURCES = ('projdata:', 'param:', 'page:')
# core 2.0a only: the SOUND menu's SEQUENCER row (seqpage.md), per OS
C20_SOURCES = ['item.s', 'sound.s']
C20_DEFSYM = {'1.43': {'STR_CTOR': '0x4018ac7c', 'DRAWDOTS': '0x4007c0e0'},
              '1.44': {'STR_CTOR': '0x4018afc8', 'DRAWDOTS': '0x4007c100'}}
C20_SITE = {'1.43': '0x4007dec2', '1.44': '0x4007dee2'}


def core20(m):
    """The core-dn1 2.0a form of the main mod.json."""
    m = json.loads(json.dumps(m))
    m['sources'] = [f for f in m['sources'] if f not in C22_SOURCES] + C20_SOURCES
    for d, os_ in ((m, '1.43'), (m['ports']['1.44'], '1.44')):
        d['cflags'] = [f for f in d['cflags'] if f != '-DLE_CORE22']
        d['defsym'] = dict(C20_DEFSYM[os_])
        d['sites'] = d['sites'] + [{'addr': C20_SITE[os_], 'stock': '4cef7cfc0018', 'op': 'jsr',
                                    'target': 'seqp_sound_hook'}]
    m['subscribe'] = [s for s in m['subscribe'] if s['event'] not in C22_EVENTS]
    m.pop('contribute', None)
    names = [n for n in m['resources']['names'] if not n.startswith(C22_RESOURCES)]
    m['resources']['names'] = ['ui:SOUND SEQUENCER'] + names
    m['version'] = '0.8-c20'   # 0.8's engine and page (shared sources), nothing saved
    m['description'] = (
        'Live Euclid for core-dn1 2.0a (the core elekloader 0.4.0 bundles). A live generative sequencer '
        'for the Digitone: each synth track can play a pattern made by a pv.wtf-style sequencer (main '
        'density, clustering and rotation; four parts, locked or boolean; Euclid, anti-Euclid morphs and '
        'a shift register) with an optional shift-register melody in the track\'s key (its NOTE), combined '
        'with its stored trigs as its TRIG setting says (REPL, OR, AND, XOR). Edit it on the SEQUENCER page '
        '(0.8 layout: TRIG = EUCLID, SYN1 = SHIFT REG, SYN2 = QUANTIZER, FLTR = PART 1-4): FUNC+TRIG (SOUND '
        'menu) > SEQUENCER, or TRIG pressed twice; NO closes. Settings are not saved across power-off; no '
        'p-locks (core 2.2 build: leuclid 0.8).')
    return m


def write(name, m):
    d = os.path.join(root, 'live-euclid-' + name)
    os.makedirs(d, exist_ok=True)
    for f in os.listdir(d):
        if f != 'mod.json':
            os.remove(os.path.join(d, f))
    for f in m['sources'] + ['seqpage.h', 'plock.h']:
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

write('c20', core20(main))
