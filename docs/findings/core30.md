# core-dn1 3.0 (elekloader 69707b3)

Status: the mods build on it (2026-10-08). Tags: [V] verified twice, [D] read once, [O] open.

Sources: elekloader `git log 6f378ce..69707b3` (19 commits), docs/ADAPTING.md ("Firmware
locations (core-dn1 3.0)", "The Mod Menu"), mods/core-dn1/README.md, menu.s, fw.s, mod.json,
`elekloader/sdk/include/digitone-mk1/core3.h`.

## What changed upstream

- **core-dn1 2.3: the Mod Menu is a grid of icons** (#43, #61): tiles two across and two
  down, each a 16 x 16 icon over a label of 14 characters, the trig key that picks it in the
  corner, a scroll bar. UP/DOWN move a row, LEFT/RIGHT and the knobs a tile (stopping at the
  ends), YES or trig key N picks [V: menu.s, and our goldens' menu snaps]. A descriptor
  `{name, open}` (2.2's) gets core's chip; `{name, open, 0x49434F4E "ICON", icon}` its own.
- **core-dn1 3.0: the firmware's locations as exports** (#63): 23 absolute symbols, each
  OS's value in its port (fw_fillrect, fw_framerect, fw_textf, fw_font5, fw_blit, fw_op_new,
  fw_kit, fw_slot_ids, the render's voice data, the note queue, ...). Otherwise 3.0 is 2.3:
  the same code, sites and tables. A mod that names one says `"resources": {"core": "3.0"}`;
  the loader refuses it beside an older core.
- Also: the TypeScript engine, the kit, the Octatrack's buses, the shop. Nothing we use.
- **PV's request** (a call for mods to open the Mod Menu, or LEFT+RIGHT) is not in it: the
  hold of a track key is still the only way in, `ev_hold` the only say a mod has [V: menu.s,
  README]. Sent upstream 2026-10-08; no issue or pull request for it on GitHub yet [O].
  **Settled 2026-11-28 in our fork** (menukey.md): core-dn1 4.0-pv1 (rebased 2026-11-29 onto
  5.4 as 5.4-pv1) adds `core_menu_show` and `core_menu_shown`; pvbase opens the Mod Menu with
  FUNC+TRIG on the SOUND menu, and takes the hold (core keeps it).

## Which core: 3.0

3.0 rather than 2.3, the release-line core: the same menu, and its exports replace the
drawing addresses four of our mods carried as cflags (`FILLRECT_AT`, `TEXTF_AT`, `FONT5_AT`).
Each export's 1.44 value is the address we had [V: ours from the disassembly and the
emulator, theirs from upstream's port, found independently]. `fw_framerect` is our
`0x400dd2ea` and `fw_op_new` our `0x400e96c0` allocator (fwlib.md: now [V], as operator new).
Exports cost nothing at run time: the linker resolves an import of one to its value, so a
call is the same `jsr` to the firmware it was.

Neither line is in an elekloader release: the latest core-dn1 is the 2.3 pre-release, the
app's built-in core is 2.0a. As with 2.2, the core goes with the mods (TESTING-ON-MAC.md).

## What changed here

- `scripts/fetch-refs.sh`: elekloader at 69707b3, core 3.0 built from it into
  `out/core-3.0-os1.44.elemod` (sha256 `fc5210f8...`); `scripts/build-mod.sh` links on it.
- `src/pv.h` includes `digitone-mk1/core3.h` (the SDK's include path; the host test of the
  project blocks adds it): FILLRECT, TEXTF and FONT5 are `fw_fillrect`, `fw_textf`,
  `fw_font5`; the menu and project-data descriptors are core3.h's `struct core_menu_item` and
  `struct core_projdata` (ours were copies).
- `tools/stackcheck.py`: a call to an `fw_` export is a firmware call (outside the bound, named),
  as an indirect call into the firmware is.
- Each Mod Menu entry has an icon (16 rows of 16 bits):
  - EUCLID SEQ: E(5,8) as a necklace, five beads filled, three open. The label was "EUCLID
    SEQUENCER", 16 characters, and the grid cuts at 14.
  - TURING MACHINE: a tape of bits, 1011, and the head under it.
  - PUNCH FX: a lightning bolt.
  - PERFORM: three faders over a crossfader.

  ![the Mod Menu with all five mods](../../tests/golden/page/mod-menu.png)
- Stories that walked the old list with DOWN walk the grid with RIGHT, a tile each: the same
  entry in every set, since RIGHT stops at the last tile as DOWN stopped at the last line.

## Costs

- RAM 58600 -> 59340 bytes (+740): core 3.0's grid drawing and the four icons (128 bytes).
- Our code: the calls are the same `jsr` to the same addresses; the deepest stack stays 664
  bytes, every cost ceiling and the ABI check (18 sites) pass as before.
- Load (`make load`, digiemu's cycle model): the same shares as on 2.2, pvperform 1.68-2.18%
  on cost-perform, pvturing up to 0.34% on cost-s1; core itself 0.02%, 0.07% while the grid
  is drawn.
- Every set's suite and every golden replayed with `DIGIEMU_EXACT=1`; the goldens that
  changed are the Mod Menu's snaps (and the base set's `page`, whose RIGHT, with no menu to
  take it, goes to the stock page where DOWN went).
