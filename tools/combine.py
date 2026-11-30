#!/usr/bin/env python3
"""Make one mod of several: WORK/mod.json names them in "parts" (mods/PART), and the
subscriptions in "drop" (functions its "cflags" compile out). Copies the parts'
sources into WORK, prefixed (two are named glue.c), and rewrites WORK/mod.json.

    tools/combine.py WORK
"""
import json, os, shutil, sys

root = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')
work = sys.argv[1]
mod = json.load(open(os.path.join(work, 'mod.json')))
parts, drop = mod.pop('parts'), mod.pop('drop', [])
manifests = [json.load(open(os.path.join(root, 'mods', p, 'mod.json'))) for p in parts]
sources, cflags = [], mod.get('cflags', [])
for p, m in zip(parts, manifests):
    assert m['version'] == mod['version'], '%s is %s, %s %s' % (p, m['version'], mod['id'], mod['version'])
    for s in m['sources']:
        if not s.startswith('src/'):
            shutil.copy(os.path.join(root, 'mods', p, s), os.path.join(work, p + '_' + s))
            s = p + '_' + s
        sources.append(s)
    cflags += [f for f in m.get('cflags', []) if f not in cflags]
mod.update(sources=sources, cflags=cflags, device=manifests[0]['device'], os=manifests[0]['os'])
for key in ('sites', 'subscribe', 'contribute'):
    mod[key] = [e for m in manifests for e in m.get(key, [])]
missing = set(drop) - {s['fn'] for s in mod['subscribe']}
assert not missing, 'not subscribed: %s' % missing
mod['subscribe'] = [s for s in mod['subscribe'] if s['fn'] not in drop]
mod['collections'] = {k: v for m in manifests for k, v in m.get('collections', {}).items()}
mod['requires'] = sorted({r for m in manifests for r in m['requires']} - set(parts))
mod['resources']['names'] = [n for m in manifests for n in m.get('resources', {}).get('names', [])]
json.dump(mod, open(os.path.join(work, 'mod.json'), 'w'), indent=1)
