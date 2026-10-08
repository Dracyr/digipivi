# The stock firmware's library routines (OS 1.44)

The firmware is C++ built with gcc, linked with newlib and libgcc. Its own copies of the C
library are there for a mod to call, since a mod has none. `src/fwlib144.h` lists the ones
verified; tags as AGENTS.md (two independent checks for [V]).

## How they were found

- Ghidra (from the devenv shell; the stock image extracted into the gitignored
  `out/ghidra-img/`, imported into `out/ghidra/` with `ref/digiemumac/tools/ghidra.sh import`,
  `GHIDRA_NAME=dn1 GHIDRA_FOLDER=os144`).
- `tools/ghidra_hot.py`: functions by number of calling functions. The top is the C++ runtime,
  not the C library: the allocator (below), `std::shared_ptr` release `0x40146456` (778),
  `std::string(cstr)` `0x4018afc8` (759), a lazily built Project singleton `0x40149fba` (666,
  stores to `0x419f0de0`, our PROJECT_PP_AT).
- `tools/ghidra_leaves.py`: every leaf function under 400 bytes (2368) decompiled, then
  classified by shape: copy and fill loops, newlib's word-at-a-time constants (`0x01010101`,
  `0xfefefeff`, `0x80808080`), 64-bit shifts (two halves and `32 - n`).
- `tools/fwlibcheck.py`: each candidate called on Unicorn's ColdFire (the stock image at
  0x40000400, no boot) with random inputs, against Python.

## Verified [V] (decompiled, and every call matched)

| routine | 1.44 | calls checked |
|---|---|---|
| `memcpy(dst, src, n)` -> dst (16-, 4-, 1-byte stages) | `0x400fbad8` | 800, offsets 0-7, n 0-200 |
| `memset(p, c, n)` -> p | `0x400fbb20` | 800 |
| `memchr(p, c, n)` | `0x4013c238` | 1500 |
| `strcmp(a, b)` | `0x4013cdb8` | 1500, offsets 0-3 |
| `strncmp(a, b, n)` | `0x4013d270` | 1500 |
| `strchr(s, c)` | `0x4013cc4c` | 1500 |
| `strncpy(dst, src, n)` | `0x4013d360` | 1500 |
| `crc32(crc, p, n)` (zlib's) | `0x40103b00` | 300 |
| `__ashldi3` / `__lshrdi3` / `__ashrdi3` | `0x4013726c` / `0x4013721c` / `0x401372bc` | 2304 each |

## Read once [D]

- **The allocator**: `malloc`-like `0x400e96c0` (2257 callers), `free`-like `0x400e96cc`
  (2612): a buddy allocator (blocks of 16 bytes and up, a bitmap) under a mutex. Never from a
  mod: it locks (a deadlock at interrupt level), and we allocate statically (TigerStyle).
  `0x400e96c0` is [V]: core-dn1 3.0 exports it as `fw_op_new` (operator new), found
  independently (core30.md).
- **Text width** `0x400e745e(const char *)`: the pixels a string takes in a font, summing a
  per-glyph width table (`0x4022e090`) plus one per character; for centring our own text.
- The drawing primitives: docs/findings/seqpage.md, "Drawing primitives".

## Open [O]

- `strlen`, `strcpy`, `memmove` and the formatter (the text routines' `printf`) not yet found
  or not checked; `strlen` is likely inlined or under another shape.
- Whether to bind `__ashldi3` / `__lshrdi3` to the firmware's copies (a `defsym` per mod) and
  drop pvbase's exported `src/shift64.c`: the same routines, verified here; a gauntlet run on
  the change first.
