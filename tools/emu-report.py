#!/usr/bin/env python3
"""The emulator checks' results (scripts/emu-check.sh: out/emu-results/NAME.json), as a test
runner prints them: a line per check (status, time, its summary), each failure's log tail,
then the totals and the slowest check.

    python3 tools/emu-report.py [--dir out/emu-results] [--groups] [--tail N] [NAME...]

--groups: each failure's log inside ::group:: / ::endgroup:: (collapsible in Forgejo's log
viewer). NAME...: these checks only (the suite's run), else every result in the folder.
Exit 1 if any failed or a named check has no result.
"""
import argparse, json, os, sys

p = argparse.ArgumentParser()
p.add_argument('--dir', default='out/emu-results')
p.add_argument('--groups', action='store_true')
p.add_argument('--tail', type=int, default=12)
p.add_argument('names', nargs='*')
a = p.parse_args()

names = a.names or sorted(f[:-5] for f in os.listdir(a.dir) if f.endswith('.json'))
results, missing = [], []
for n in names:
    f = os.path.join(a.dir, n + '.json')
    if os.path.exists(f):
        results.append(json.load(open(f)))
    else:
        missing.append(n)


def kind(r):
    return ('golden', r['name'][7:]) if r['name'].startswith('golden-') else ('model', r['name'])


width = max([len(kind(r)[1]) for r in results] + [8])
sets = sorted({r['set'] for r in results})
print('emulator checks: %d on %s' % (len(results), ', '.join(sets) or '-'))
for r in sorted(results, key=lambda r: (r['set'], kind(r)[0] != 'golden', r['name'])):
    k, n = kind(r)
    where = '%-6s ' % r['set'] if len(sets) > 1 else ''
    print('  %-4s  %s%-6s %-*s %4d s  %s' % ('ok' if r['ok'] else 'FAIL', where, k, width, n, r['seconds'], r['summary']))
for n in missing:
    print('  %-4s  %-6s %-*s %4s    no result' % ('FAIL', '', width, n, '-'))
failed = [r for r in results if not r['ok']]
for r in failed:
    head = 'failure: %s (%s)' % (r['name'], r['log'])
    print(('::group::' if a.groups else '\n== ') + head)
    try:
        lines = open(r['log'], errors='replace').read().rstrip().splitlines()
    except OSError:
        lines = ['(no log)']
    for line in lines[-a.tail:]:
        print('    ' + line)
    if a.groups:
        print('::endgroup::')
total = sum(r['seconds'] for r in results)
slow = max(results, key=lambda r: r['seconds'], default=None)
print('\n%s. %d passed, %d failed%s; %d s of checks%s' % (
    'FAILED' if failed or missing else 'ok', len(results) - len(failed), len(failed) + len(missing),
    ', %d without a result' % len(missing) if missing else '', total,
    ' (slowest: %s %d s)' % (slow['name'], slow['seconds']) if slow else ''))
sys.exit(1 if failed or missing else 0)
