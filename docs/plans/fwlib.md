# Plan: the firmware's routines, from core-dn1's exports

Status: **done** (2026-10-15): core-dn1 3.3 exports what this plan asked for (the C library,
crc32, libgcc's shifts, the text box, the pattern, project and transport); the mods use them on
core 4.0, and `src/shift64.c`, `src/fwlib144.h` and `tools/fwlibcheck.py` are gone (their
evidence: docs/findings/fwlib.md, and git history). Revised 2026-10-08 for core-dn1 3.0
(docs/findings/core30.md). The first plan, our own
`mods/fwlib` of absolute symbols (PV, 2026-10-07), is dropped: upstream built the same
mechanism into core, step 4 of that plan.

## Why

Firmware addresses were spread over the mods: drawing as cflags in four mod.json files,
pvbase's `defsym` VIEWLEDS, the routines in `src/dn1_144.h` and `src/fwlib144.h`, and pvbase
exporting its own `src/shift64.c` while the firmware has libgcc's (docs/findings/fwlib.md). One
place should know them, per OS.

## What core-dn1 3.0 covers

Done: `fw_fillrect`, `fw_textf`, `fw_font5` replace `FILLRECT_AT`, `TEXTF_AT`, `FONT5_AT`
(src/pv.h includes `digitone-mk1/core3.h`). Exported, not yet used by us: `fw_framerect` (the
SEQUENCER page's and pvpunch's frames could call it), `fw_blit`, `fw_op_new`, `fw_kit`,
`fw_slot_ids`, the render's voice data (`fw_voice_params`: check its layout against what
pvperform's audio block reads before switching).

## What it does not, and where it should go

An export in core is the right home: one table per OS, every mod links it, nothing more to
install. So we propose these upstream instead of building a library mod:

| ours | 1.44 | proposal |
|---|---|---|
| `memcpy`, `memset`, `memchr`, `strcmp`, `strncmp`, `strchr`, `strncpy` | fwlib.md [V] | `fw_memcpy` ... (core's mod.json already names MEMCPY for its own use) |
| `crc32` (zlib's) | `0x40103b00` [V] | `fw_crc32` |
| `__ashldi3`, `__lshrdi3`, `__ashrdi3` | fwlib.md [V] | under libgcc's own names, so gcc's calls link with no libgcc in a mod; pvbase drops `src/shift64.c` |
| the text box (TEXTBOX_AT) | `0x400de32c` | `fw_textbox` |
| the view's LED update (VIEWLEDS) | `0x400e5f96` | `fw_view_leds` |
| transport, active track, pattern and project pointers | src/dn1_144.h, mod.json cflags | data exports, as `fw_kit` is |

What stays ours: pvbase's step-fire sites and their registers, struct offsets (compile-time
constants in `src/dn1_144.h`), anything only one of our mods touches.

## Steps

1. Propose the exports to elekloader (an issue or a PR to `mods/core-dn1/fw.s`, both OS
   versions' values, `core3.h`), with our verification (`tools/fwlibcheck.py`'s random calls):
   upstream.md, step 4.1.
2. Meanwhile our remaining addresses stay where they are.
3. When a core with them lands: move to it as core30.md did (fetch-refs, build-mod, the
   gauntlet), drop `src/fwlib144.h`'s addresses, `src/shift64.c` and the remaining cflags.
