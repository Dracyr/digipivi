# Plan: fwlib, the firmware's routines as a linkable mod

Status: queued until pvpunch lands (it touches every mod.json too). PV, 2026-10-07.

## Why

Firmware addresses are spread over the mods: `-DFILLRECT_AT`, `TEXTF_AT`, `TEXTBOX_AT`,
`FONT5_AT` repeated in four mod.json files, pvbase's `defsym` VIEWLEDS, the routines in
`src/dn1_144.h`, and pvbase exporting its own `src/shift64.c` while the firmware has libgcc's
(docs/findings/fwlib.md). One mod should know them, per OS.

## Design

- `mods/fwlib`: no code, no RAM, no sites. Only absolute symbols, exported: the verified
  library (`memcpy`, `memset`, `strcmp`.., `__ashldi3`, `__lshrdi3`, `__ashrdi3`, `crc32`), the
  drawing calls (fill/frame rect, text, text box, the LED setter), and data addresses (FONT5).
  elekloader's format allows `symbols: {"NAME": ["abs", value]}` with `exports`, and its linker
  resolves an import of one straight to the value (`elekloader/link.py`, "symbols"): a call
  links to the firmware's address, no trampoline.
- Built per OS from one table (e.g. `mods/fwlib/dn1-1.44.syms`), checked by `tools/fwlibcheck.py`.
- `src/fw.h`: OS-neutral declarations. Mods `require` fwlib and call plain names.
- An ordinary mod, not a core: elekloader allows exactly one core.

## Limits

- Every mod stays pinned to one OS by hash: rebuilt per OS. A mod with no sites (pvturing,
  pvpunch) then builds from the same source for any OS.
- Struct offsets stay in a per-OS header (compile-time constants, not symbols).

## Steps

1. Prototype: does elekloader's SDK build (sdk/build) carry absolute symbols from a mod's
   build into its exports? If not, write the manifest's `symbols`/`exports` directly.
2. fwlib with the verified routines; pvbase drops `src/shift64.c`; the mods drop their
   address cflags and `defsym`, include `src/fw.h`, `require` fwlib.
3. The full gauntlet (every EMU_SET, exact, load); release notes: install fwlib too.
4. Offer it upstream: the natural home is elekloader's `core-dn1` exports.
