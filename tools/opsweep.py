#!/usr/bin/env python3
"""Reject instructions a mod's own code must not contain, in m68k objects.

    python3 tools/opsweep.py OBJDUMP FILE.o [...]     (exit 1 if any)

elekloader checks the opcodes at patch sites only; this sweeps every code section
(objdump -d) of our objects: traps and illegal or undecodable words (gcc writes `trap #7`
for a path it proves undefined, e.g. a NULL dereference), FPU and coprocessor
instructions (the MCF5441x has no FPU), EMAC instructions (nothing of ours may leave the
multiply-accumulate unit changed under the firmware) and privileged ones (SR, control
registers, stop, rte). gcc puts a switch's offset table inline after its
`jmp %pc@(T,...)`: those words are data, skipped (K + 1 of them, from the bound check
gcc writes before it).
"""
import re, subprocess, sys

LINE = re.compile(r'^\s*([0-9a-f]+):\t([0-9a-f ]+?)\s*(?:\t(\S+)\s*(.*))?$')
BAD = re.compile(r'^(trap\w*|illegal|bkpt|\.short|\.word|\(bad\)|f\w+|cp\w+|mac\w*|msac\w*|movclr\w*|'
                 r'movec\w*|stop|rte|halt|wdebug\w*|strldsr|cpush\w*|intouch\w*)$')
PRIV_OPERAND = re.compile(r'%(sr|acc\d?|macsr|mask|accext\d\d)\b')
TABLE = re.compile(r'%pc@\(([0-9a-f]+) <')


def decode(objdump, path, start=0):
    """-> [(addr, mnemonic, operands)], {addr: byte} of the code from START."""
    out = subprocess.run([objdump, '-d', '--start-address=%d' % start, path],
                         capture_output=True, text=True, check=True).stdout
    lines, raw = [], {}
    for ln in out.splitlines():
        m = LINE.match(ln)
        if not m:
            continue
        at, hexes, op, args = int(m.group(1), 16), m.group(2).replace(' ', ''), m.group(3), m.group(4) or ''
        for i in range(0, len(hexes), 2):
            raw[at + i // 2] = int(hexes[i:i + 2], 16)
        if op:
            lines.append((at, op, args))
    return lines, raw


def bound(lines, j):
    """Entries of the table jumped to by lines[j]: gcc guards the index with
    `moveq #K,%dN; ...; cmpl X,%dN; bcs default`, so K + 1; None when not found."""
    for k in range(j - 1, max(j - 12, -1), -1):
        if lines[k][1].startswith('bcs'):
            cmp = lines[k - 1]
            r = re.search(r',(%d\d)$', cmp[2]) if cmp[1] == 'cmpl' else None
            if not r:
                return None
            for at, op, args in reversed(lines[max(0, k - 40):k - 1]):
                m = re.match(r'#(\d+),' + r.group(1) + '$', args)
                if op == 'moveq' and m:
                    return int(m.group(1)) + 1
            return None
    return None


def sweep(objdump, path):
    lines, raw = decode(objdump, path)
    data, done = set(), set()
    while True:                         # a table's words decode as instructions: re-decode after it
        resync = None
        for at, op, args in lines:
            t = TABLE.search(args) if op == 'jmp' else None
            if not t or at in done:
                continue
            done.add(at)
            base, i = int(t.group(1), 16), bound(lines, lines.index((at, op, args)))
            if i is None:
                return ['%s+%x: a jump table with no bound gcc writes (moveq #K, cmpl, bcs)'
                        % (path.rsplit('/', 1)[-1], at)]
            data.update(range(base, base + 2 * i))
            if base + 2 * i not in {a for a, _, _ in lines}:
                resync = base + 2 * i
                break
        if resync is None:
            break
        more, raw2 = decode(objdump, path, resync)
        lines = [l for l in lines if l[0] < resync] + more
        raw.update(raw2)
    bad = []
    for at, op, args in lines:
        if at in data:
            continue
        if BAD.match(op) or (PRIV_OPERAND.search(args) and op.startswith('move')):
            bad.append('%s+%x: %s %s' % (path.rsplit('/', 1)[-1], at, op, args))
    return bad


if __name__ == '__main__':
    bad = [b for p in sys.argv[2:] for b in sweep(sys.argv[1], p)]
    for b in bad:
        print(b)
    sys.exit(1 if bad else 0)
