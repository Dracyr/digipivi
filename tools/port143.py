#!/usr/bin/env python3
"""Find a Digitone 1.44 address again in 1.43 by its own code (docs/findings/dn143.md).

    python3 tools/port143.py IMG144 IMG143 ADDR[:LEN] ...       code: the window at ADDR
    python3 tools/port143.py IMG144 IMG143 --ram RAM ...        RAM: from the code that names it

IMG: an extracted main OS (section 3, loaded at 0x40000400; gitignored, never committed).
Code: LEN bytes (default 32) from ADDR, every 32-bit word that reads as a firmware or RAM
address masked, searched for in 1.43; a unique hit is the port, its masked words compared:
a call or jump target must itself be the same code in 1.43 (its first 24 bytes, masked).
RAM: every 1.44 instruction that names the address as an absolute long; each found again
(a 32-byte window around it) gives the 1.43 word at the same place; they must agree.
"""
import struct, sys

BASE = 0x40000400


def load(path):
    return open(path, 'rb').read()


def is_addr(v):
    return 0x40000400 <= v < 0x44000000 or 0x80000000 <= v < 0x80010000    # DDR (code, data, RAM), SRAM


def masked(img, off, n):
    """-> (bytes with address words zeroed, [(offset in window, value)])"""
    raw = img[off:off + n]
    w = bytearray(raw)
    found = []
    for i in range(0, len(raw) - 3, 2):     # overlapping candidates all masked: an opcode and
        v = struct.unpack_from('>I', raw, i)[0]     # an address's high half can read as one
        if is_addr(v):
            found.append((i, v))
            w[i:i + 4] = b'\0\0\0\0'
    return bytes(w), found


def find(img143, pat, cand_mask):
    """offsets in img143 where pat matches with img143's own address words zeroed at the
    same places (cand_mask: the offsets masked in pat)"""
    gone = {o + k for o in cand_mask for k in range(4)}
    anchor = next(k for k in range(0, len(pat) - 1, 2) if k not in gone and k + 1 not in gone)
    hits, start = [], anchor
    while True:
        j = img143.find(pat[anchor:anchor + 2], start)
        if j < 0:
            return hits
        start = j + 1
        i = j - anchor
        if i < 0 or i & 1 or i + len(pat) > len(img143):
            continue
        w = bytearray(img143[i:i + len(pat)])
        for o in cand_mask:     # the same places zeroed in the candidate
            w[o:o + 4] = b'\0\0\0\0'
        if bytes(w) == pat:
            hits.append(i)


def port_code(i44, i43, addr, n=32):
    off = addr - BASE
    pat, words = masked(i44, off, n)
    hits = find(i43, pat, [o for o, _ in words])
    return hits, words


def same_routine(i44, i43, a44, a43, n=24):
    p44, w44 = masked(i44, a44 - BASE, n)
    p43, _ = masked(i43, a43 - BASE, n)
    w = bytearray(i43[a43 - BASE:a43 - BASE + n])
    for o, _ in w44:
        w[o:o + 4] = b'\0\0\0\0'
    return bytes(w) == p44


def code(i44, i43, addr, n):
    hits, words = port_code(i44, i43, addr, n)
    if len(hits) != 1:
        return None, '%d hits' % len(hits)
    a43 = hits[0] + BASE
    notes = []
    for o, v in words:
        v43 = struct.unpack_from('>I', i43, hits[0] + o)[0]
        op = struct.unpack_from('>H', i44, addr - BASE + o - 2)[0] if o >= 2 else None
        if op in (0x4eb9, 0x4ef9) and 0x40000400 <= v < 0x40400000:      # jsr/jmp abs.l
            ok = same_routine(i44, i43, v, v43)
            notes.append('%s %08x->%08x %s' % ('jsr' if op == 0x4eb9 else 'jmp', v, v43, 'same' if ok else 'DIFFERS'))
        else:
            notes.append('%08x->%08x' % (v, v43))
    return a43, '; '.join(notes)


def ram(i44, i43, addr):
    """-> {1.43 value: [1.44 referencing addresses]}"""
    needle = struct.pack('>I', addr)
    out = {}
    start = 0
    while True:
        i = i44.find(needle, start)
        if i < 0:
            return out
        start = i + 2
        if i & 1:
            continue
        lo = max(0, i - 12)
        pat, words = masked(i44, lo, 32)
        hits = find(i43, pat, [o for o, _ in words])
        if len(hits) == 1:
            v43 = struct.unpack_from('>I', i43, hits[0] + (i - lo))[0]
            out.setdefault(v43, []).append(i + BASE)
        else:
            out.setdefault('%d hits' % len(hits), []).append(i + BASE)


if __name__ == '__main__':
    i44, i43 = load(sys.argv[1]), load(sys.argv[2])
    args = sys.argv[3:]
    if args and args[0] == '--ram':
        for a in args[1:]:
            r = ram(i44, i43, int(a, 16))
            print('%s  %s' % (a, '  '.join('%s: %d refs' % (('%08x' % k) if isinstance(k, int) else k, len(v)) for k, v in r.items())))
    else:
        for a in args:
            addr, _, n = a.partition(':')
            a43, note = code(i44, i43, int(addr, 16), int(n) if n else 32)
            print('%s  %s  %s' % (addr, ('%08x' % a43) if a43 else '-', note))
