#!/usr/bin/env python3
"""Worst-case stack depth of each mod entry point, from gcc's call graphs, against budgets.

    python3 tools/stackcheck.py [--json FILE]     (after make release)

Reads out/build/MOD/out/MOD.work/*.ci (-fcallgraph-info=su, scripts/build-mod.sh: each
function's frame and its calls) and out/MOD-VER.elemod (what each mod contributes to which
table, and the functions its data points to). Resolves indirect calls with
tests/stack.calls, walks every path from each entry point, and charges each frame plus 4
bytes of return address a call. A call to core's fw_ exports (the firmware's routines) is a
firmware call. Entry points: the functions the mods hand to core's tables
(events, menu, project data; through their data too) and the site routines' C. Budgets:
tests/stack.budget. Exit 1 on a bound over its budget, an indirect call the table does not
resolve, an unbounded frame or recursion. Firmware callees (fw) are outside the bound and
named; the interrupt's entries call none.
"""
import glob, json, os, re, sys

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')
MODS = ('dulcarnon', 'pvpunch', 'pvperform', 'bactmacro')
CORE_TABLES = ('ev_', 'core_')                 # core's: events, core_menu, core_projdata, ...
RET = 4                                        # jsr/bsr: the return address
LIBGCC = ('__ashldi3', '__lshrdi3', '__ashrdi3')   # core-dn1 exports the firmware's
# seq-events' exports the mods call: each one's deepest stack, its calls included (gcc 16 -Os,
# -fstack-usage: sq_track_info 40 + dev_track_len 4, sq_stored 36 + 4, sq_rearm 4)
SEQ_EVENTS = {'sq_track_info': 48, 'sq_stored': 44, 'sq_rearm': 4}
# core-dn1 5.4-pv1's exports dulcarnon calls when the core has them (menu.s, no pushes):
# core_menu_show's bsr to menu_root, then menu_count, each a return address
CORE_CALLS = {'core_menu_show': 4, 'core_menu_shown': 0}


def bare(t):
    """A static function's title is PATH:NAME."""
    return t.rsplit(':', 1)[-1] if '/' in t else t


def load():
    frames, edges, elemods = {}, {}, {}
    for m in MODS:
        for ci in glob.glob(os.path.join(ROOT, 'out', 'build', m, 'out', m + '.work', '*.ci')):
            text = open(ci).read()
            for t, lab in re.findall(r'node: \{ title: "([^"]+)" label: "([^"]*)"', text):
                t = bare(t)
                f = re.search(r'\\n(\d+) bytes \(([^)]*)\)', lab)
                if f:
                    if 'bounded' not in f.group(2) and f.group(2) != 'static':
                        sys.exit('%s:%s: frame %s' % (m, t, f.group(2)))
                    frames[(m, t)] = max(frames.get((m, t), 0), int(f.group(1)))
            # A call to a gcc clone (gen_interp.part.0) has no label: an edge missed is a path
            # missed, so every edge must parse.
            found = re.findall(r'edge: \{ sourcename: "([^"]+)" targetname: "([^"]+)"(?: label: "([^"]*)")? \}', text)
            if len(found) != text.count('edge: {'):
                sys.exit('%s: %d of %d call edges parsed' % (ci, len(found), text.count('edge: {')))
            for a, b, where in found:
                edges.setdefault((m, bare(a)), []).append((bare(b), where.rsplit('/', 1)[-1]))
        f = sorted(glob.glob(os.path.join(ROOT, 'out', m + '-*.elemod')))
        elemods[m] = json.load(open(f[-1]))
    return frames, edges, elemods


def main():
    frames, edges, elemods = load()
    funcs = {k for k in frames}
    exports = {}
    for (m, n) in funcs:
        if n in elemods[m].get('exports', []):
            exports[n] = (m, n)

    def symname(m, target):
        """A reloc target ('sym:X' or 'sec:.run' + addend) -> its symbol name in mod m."""
        kind, _, rest = target[0].partition(':')
        if kind == 'sym':
            return rest
        offs = {v[1]: k for k, v in elemods[m]['symbols'].items() if v[0] == '.run'}
        return offs.get(target[1])

    def data_funcs(m, name, seen=None):
        """Functions mod m's data object NAME points to, through further data."""
        seen = seen if seen is not None else set()
        if (m, name) in seen:
            return set()
        seen.add((m, name))
        if (m, name) in funcs:
            return {(m, name)}
        if name in exports and exports[name] in funcs:
            return {exports[name]}
        syms = sorted((v[1], k) for k, v in elemods[m]['symbols'].items() if v[0] == '.run')
        start = dict((k, o) for o, k in syms).get(name)
        if start is None:
            return set()
        end = min((o for o, _ in syms if o > start), default=1 << 30)
        out = set()
        for sec, off, _, tgt, add in elemods[m]['relocs']:
            if sec == '.run' and start <= off < end:
                n = symname(m, (tgt, add))
                if n:
                    out |= data_funcs(m, n, seen) if (m, n) not in funcs else {(m, n)}
        return out

    def field(m, name, i):
        """The function in word i of mod m's data object NAME (a struct of function pointers)."""
        start = elemods[m]['symbols'][name][1]
        for sec, off, _, tgt, add in elemods[m]['relocs']:
            if sec == '.run' and off == start + 4 * i:
                n = symname(m, (tgt, add))
                return {(m, n)} if (m, n) in funcs else {exports[n]} if n in exports else set()
        return set()

    def contributed(table):
        """table T: every function the mods give T, through their data; T@i: word i of each
        entry's data (one field of a struct of function pointers)."""
        table, _, i = table.partition('@')
        out = set()
        for m in MODS:
            for c in elemods[m]['contribute']:
                if c['to'] == table:
                    for _, _, tgt, add in c['relocs']:
                        n = symname(m, (tgt, add))
                        out |= field(m, n, int(i)) if i else data_funcs(m, n)
        return out

    spec = {}
    for line in open(os.path.join(ROOT, 'tests', 'stack.calls')):
        f = line.split('#')[0].split()
        if f:
            spec[tuple(f[0].split(':'))] = f[1:]

    def indirect(caller):
        if caller not in spec:
            sys.exit('%s:%s: an indirect call tests/stack.calls does not resolve' % caller)
        out, fw = set(), False
        for t in spec[caller]:
            if t == 'fw':
                fw = True
            elif t.startswith('table:'):
                out |= contributed(t[6:])
            elif t.startswith('data:'):
                _, m, n = t.split(':')
                out |= data_funcs(m, n)
            elif t.startswith('fn:'):
                out.add(tuple(t[3:].split(':')))
            else:
                sys.exit('tests/stack.calls: %s' % t)
        return out, fw

    memo, stack = {}, []

    def depth(fn):
        """-> (bytes, path, firmware calls on the worst path or anywhere below)"""
        if fn in memo:
            return memo[fn]
        if fn in stack:
            sys.exit('recursion: ' + ' > '.join(':'.join(x) for x in stack + [fn]))
        stack.append(fn)
        m, n = fn
        best, path, fws = 0, [], set()
        for callee, where in edges.get(fn, []):
            if callee == '__indirect_call':
                targets, fw = indirect(fn)
                if fw:
                    fws.add('%s (%s)' % (n, where))
            elif (m, callee) in funcs:
                targets = {(m, callee)}
            elif callee in exports:
                targets = {exports[callee]}
            elif callee in SEQ_EVENTS:
                if SEQ_EVENTS[callee] + RET > best:
                    best, path = SEQ_EVENTS[callee] + RET, [('seq-events', callee)]
                continue
            elif callee in CORE_CALLS:
                if CORE_CALLS[callee] + RET > best:
                    best, path = CORE_CALLS[callee] + RET, [('core', callee)]
                continue
            elif callee.startswith('fw_') or callee in LIBGCC:     # core-dn1's firmware exports
                fws.add('%s (%s)' % (n, where))
                continue
            else:
                sys.exit('%s:%s calls %s, not found (%s)' % (m, n, callee, where))
            for t in targets:
                d, p, f = depth(t)
                fws |= f
                if d + RET > best:
                    best, path = d + RET, p
        stack.pop()
        memo[fn] = (frames.get(fn, 0) + best, [fn] + path, fws)
        return memo[fn]

    entries = set()
    for m in MODS:
        for c in elemods[m]['contribute']:
            if c['to'].startswith(CORE_TABLES):
                for _, _, tgt, add in c['relocs']:
                    entries |= data_funcs(m, symname(m, (tgt, add)))
    budget, default, context = {}, None, {}
    for line in open(os.path.join(ROOT, 'tests', 'stack.budget')):
        f = line.split('#', 1)
        w = f[0].split()
        if not w:
            continue
        if w[0] == 'default':
            default = int(w[1])
        else:
            e = tuple(w[0].split(':'))
            entries.add(e)
            budget[e] = int(w[1])
            context[e] = f[1].strip() if len(f) > 1 else ''
    bad, rows = 0, []
    for e in sorted(entries):
        d, p, fws = depth(e)
        b = budget.get(e, default)
        over = d > b
        bad |= over
        rows.append({'entry': ':'.join(e), 'bytes': d, 'budget': b, 'path': [':'.join(x) for x in p],
                     'firmware_calls': sorted(fws)})
        print('%-26s %5d of %5d%s  %s%s' % (':'.join(e), d, b, '  OVER' if over else '',
              ' > '.join(x[1] for x in p), ('  +fw: ' + ', '.join(sorted(fws))) if fws else ''))
    print('%s: %d entry points, the deepest %d bytes' % ('OVER' if bad else 'OK', len(rows),
                                                       max(r['bytes'] for r in rows)))
    if '--json' in sys.argv:
        json.dump(rows, open(sys.argv[sys.argv.index('--json') + 1], 'w'), indent=1)
    sys.exit(bad)


if __name__ == '__main__':
    main()
