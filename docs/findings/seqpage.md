# A SOUND-menu entry and a full-screen mod page (DN mk1, OS 1.43, ported to 1.44)

Status: **prototype works on 1.43 in digiemu** (SOUND-menu row, page, sections, encoders, NO, TRIG-twice); 1.44 built and linted, addresses ported by signature [D]. Tags: **[V]** verified two ways,
**[D]** read once in disassembly (or ported by signature), **[O]** open.

## 1. The SOUND menu (FUNC+TRIG)

- Class `SoundSetupMenuView` (RTTI; bases `VerticalSettingsMenuView`,
  `VerticalMenuView`, `Menu`; vtable 0x401a66ac in 1.43), title "SOUND".
  Ctor 1.43 `0x4007df6a` (1.44 `0x4007df8a`) [D].
- Its items are built by **one routine, 1.43 `0x4007d4f0` (1.44 `0x4007d510`)**,
  called only from the ctor, `this` = the menu in a4 [D]. Per item:
  `operator new(0x54)`, `MenuItem(item, label, select, draw, change, -1, 8)`
  (0x400dfb28, the same ctor core's `core_additem` uses), then
  `Menu::addItem` through the menu's vtable slot 2 (0x400df35e). Items in
  order: KEY SCALING A, B1, B2, (dynamic), PORTAMENTO, PLAY MODE, MONO NOTE
  PRIO, (dynamic), PITCH BEND DEPTH, (dynamic), PITCH BEND, VELOCITY MOD,
  MODULATION WHEEL, BREATH CONTROLLER, **AFTERTOUCH (last)**.
- The five controller items' `select` (AFTERTOUCH: 1.43 `0x4007eea2`): if the
  active track is ≤ 3, `new ModSetupView` (0x27c bytes, ctor 0x400c744c with
  a name such as "AfterTouchSetupView" and four std::function callbacks),
  wrap it in a `shared_ptr` and call `0x400e60de(menu->+0x64, &sp, 0)`, the
  view controller's push [D]. Their `draw` is a shared "..." drawer
  1.43 `0x4007c0e0` (1.44 `0x4007c100`), stock FONT5 text [D].
- 1.43 → 1.44: the builder, the AFTERTOUCH select and the ctor are the same
  code 0x20 higher; only absolute operands differ (60 / 30 / 40 bytes,
  all inside absolute addresses) [D].

**Hook site:** the builder's register restore after the last `addItem`,
1.43 `0x4007dec2` / 1.44 `0x4007dee2`, `movem.l 24(sp),d2-d7/a2-a6`
(`4cef7cfc0018`, 6 bytes, one whole instruction; next are `lea 132(sp),sp;
rts`). A `jsr` there calls `core_additem(a4, row)` and then does the restore
itself at `28(sp)` [D]. Far from every core site (nearest: 0x40072a34).

## 2. Drawing primitives (1.43 / 1.44)

| routine | 1.43 | 1.44 | |
|---|---|---|---|
| fillRect(bmp,x0,y0,x1,y1,colour) | 0x400dd292 | 0x400dd506 | [V] digihealth/dt1tog |
| frameRect(same) | 0x400dd076 | 0x400dd2ea | [D] |
| textf(bmp,font,x,y,maxlen,fmt,...) | 0x400dde68 | 0x400de0dc | [D] |
| text box (bmp,font,x,y,align 0/1/2,deco,template,fmt,...) clears the box, aligns | 0x400de0b8 | 0x400de32c | [D] |
| FONT5 (stock 5-px) | 0x402315c8 | 0x402319c8 | [D] (data matched after the header's 3 pointers) |
| std::string(this,cstr,alloc&) | 0x4018ac7c | 0x4018afc8 | [D] masked signature |
| View::invalidate | 0x400e512a | 0x400e539e | [V] |
| frameRect draws a **rounded** frame: the edges stop one short of each corner (the stock track box's look) | | 0x400dd2ea | [D] decompiled (Ghidra, 2026-10-07) |
| box(bmp,x0,y0,x1,y1,colour): frameRect, then fillRect one pixel inside, same colour (-1: the whole box inverted once) | | 0x400dd618 | [D] decompiled; drawn by stock's top bar |
| hline(bmp,x0,y,x1,colour) / vline(bmp,x,y0,y1,colour): frameRect's edges | | 0x400dc9b8 / 0x400dcba0 | [D] decompiled |

Who calls them on a stock page [D] (tracing the primitives' callers in digiemu, FLTR page,
2026-10-07): the top bar `0x4003e110..0x4003e834` (the track box `%c%02d`, `P:%s%d`), the
parameter slots' text `0x40043616` (x 33/59.., y 27/0), the filter graphic
`0x400443be..0x4004487c`, and the title bar sliding in `0x400b0fae`/`0x400b1014` (y 64 -> 61
over frames: why a snap right after a page change caught it mid-way). Ghidra runs from the
devenv shell (`ref/digiemumac/tools/ghidra.sh`, `decompile.py`, `ghidraq.py`; the stock image
extracted into the gitignored `out/ghidra-img/`, the project in `out/ghidra/`).

Text routine notes [D]: `textf` draws white text, `y` is the glyph's bottom
row (y = 0 is the panel's bottom). The text box routine is what the stock
menus use: it clears a box as wide as `template` (e.g. "XXXX") with
fillRect colour 0, then draws `fmt` left/centred/right at x; the SOUND
menu's "..." is `textbox(bmp, FONT5, x+19, y+2, 2, 0, 0, "...")`. Three
more fonts are referenced by the stock text routines (1.43 0x402309c4,
0x40231f58, 0x4022eb58; 1.44 +0x400) [D, not tried].

## 2a. The parameter popup: stock's top-bar message (OS 1.44)

UX review item 10 (EUCLID's E-H knobs showed nothing). Found with Ghidra (the project
`out/ghidra`, folder os144, of the main repo) and digiemu tracing (probes in the session
scratchpad: every call of the text routines, and of chosen addresses, with their strings).

- **What stock does** [V] (emulator, FLTR page, `turn E +8`): the top bar's white title shows
  `Frequency=105.50`, the parameter's long name, `=`, its value, black text, sliding up into
  the bar, for ~4 s after the last change; the knob's own label shows its value meanwhile
  (`FREQ` reads `105.50`). Opening a page shows its long name there the same way
  (`Multi-mode Filter (1/2)`). Two detents (one 4-count event each in digiemu) did not
  change FREQ: the encoder accumulator `0x400dbfe6` (acceleration) returned 0, and no
  message; eight did.
- **The message object** [V]: a page view holds it at `+0x6c` (here `0x41a5b6a0`, the same
  for the page title and the parameter). `0x400ae202(msg, std::string*)` copies the string
  (cut to 32 chars) to `msg+0x48`, sets `msg+0x4c` to `0x400ae1dc()`'s ticks (120; 30 in
  song mode) and marks it dirty (`0x400ac29c`: `msg+0x38 = 1`); `msg+0x45` locks it.
  `0x400ae25c(msg, fmt, ...)` formats first (`Knob %d: %s` in the control-all mode). Seen
  called with both strings above; decompiled.
- **Who sets it** [V]: `0x400452da`, a parameter page's encoder event: the accumulator, the
  page's apply (vtable +0x5c), then `"%s=%s"` (the long name via vtable +0x58, the value
  string `0x40089a02(param, value)`) and `0x400ae202`; for encoders 10+ (not A-H) it tries
  `"%s:%s"` with the group first if it fits 110 px.
- **Who draws it** [V]: `0x400b0fae..0x400b1014` (not a function in the analysis), with
  `0x400de0b8(bmp, font 0x4022e088, x 19, y 0x41 -> 0x38, 16, std::string*)`: the font is
  the mixed-case one at `0x4022e088` (DN_FONT_MSG).
- **Parameter descriptors** [V]: `0x4018d454`, 182 x 60 bytes: +0x28 the long name
  (`Attack Time`), +0x2c its group (`Amp`), +0x30 the short name (`ATK`), +0x34 a formatter
  (dumped, and read at +0x28 by the routines above).

**Why the page does not call it** [D]: the message belongs to the stock view under the page
(an overlay, section 3, clears the whole frame after `drawAll`), so the stock bar would draw
it under ours; reaching it means finding the view under the page (any view: the SOUND menu,
the TRIG page ...) and building a `std::string` with the firmware's allocator (a mutex: UI
task only). **Our equivalent** (pvbase `seqpage.c`, `draw_popup`): the frame shows the slot
turned last in the title's place for `PV_POPUP_TICKS` (120, stock's), in stock's font and
place (`textf` with `0x4022e088` at x 19, y 56, inverted with the bar): the section's
`full()` gives the full name (and a split/layer number) and the value as the slot shows it,
DENS as the hits a split plays (`Density Split 2=10/32`), CLUS as `Euclid` or `Start 40%` /
`End 40%` (a split's `S40%` / `E40%`: `Cluster Split 1=Start 18%` ran past the bar's end).
No slide-in. A change of section, track or a close ends it. Every section of
pveuclid and pvturing has names (docs/findings/pitch.md, "Defaults and the page").

## 3. The page: overlay mode (A) vs a firmware View (B)

**B, a real View**, would need: a C++-shaped object with the `View` base
(the primary vtable has 17 slots, plus four secondary vtables at −4..−16 for
the observer interfaces, as `ModSetupView`'s RTTI shows), the View ctor,
a `shared_ptr` control block with its own vtable (dispose/destroy), and
the push `0x400e60de(viewController, &shared_ptr, 0)` [D]. A mod could
borrow View's own vtables and override the draw/key/encoder slots, but
which slot is which, and what pop/destroy does to an object the mod
owns, is [O]. Gains: stock popups and pops layer correctly. Cost: many
moving parts per OS.

**A, overlay mode** (chosen): the page is a flag in the mod. While it is
set, `ev_draw` (after `drawAll`) clears the whole frame and draws the page,
`ev_key` takes every key but PLAY/STOP/RECORD (page keys pick the section,
NO closes, the closing NO's release is taken too), `ev_enc` takes every
encoder, and `ev_tick` sets ctrl+0x20 only when the page changed. The
stock view underneath gets no input, so its state cannot change; it is
still composed under the page (evidence in section 5).

## 4. Prototype: `mods/seqpage-proto` (id `seqp`)

The page is one module with `seqpage_open(section)` / `seqpage_close()` /
`seqpage_is_open()` (`seqpage.h`); all drawing and input are in
`seqpage.c`. Each entry point is a small adapter that only calls
`seqpage_open`. To drop an adapter, remove its source and its
site/subscription from mod.json:

| adapter | source | mod.json | |
|---|---|---|---|
| (a) SOUND menu row "SEQUENCER" | `sound.s` + `item.s` | the site above; `ui:SOUND SEQUENCER` | main path |
| (b) GLOBAL SETTINGS row "SEQUENCER" | `settings.s` + `item.s` | `ev_settings`; `settings:SEQUENCER` | no site of its own, as digihealth |
| (c) TRIG on the TRIG page | `trigkey.c` | an `ev_key` after the page's | heuristic: two TRIG presses in a row, no other key pressed between them |

**Default build (0.3): adapters (a) and (c).** (b) is left out of
mod.json because it keeps digiemu's first boot from settling (section 6);
`settings.s` stays in the folder.

`item.s` holds the row (label "SEQUENCER", select → `seqpage_open(0)`, the
stock "..." drawer, a no-op change). Sections EUCLID / GLOBAL / SHIFT REG /
PITCH / MUTATE / VIEW on TRIG..LFO; eight slots named after `src/live.h`
for EUCLID and GLOBAL, **bound to the leuclid engine** (`live_get/live_set`,
`live_get_part/live_set_part`, weak imports, so the page also builds and
runs alone, then showing "demo" values) on the active synth track
(s32 at 1.43 0x41367ce0 / 1.44 0x41368ce0; MIDI tracks show track 1):

| section | A | B | C | D | E | F | G | H |
|---|---|---|---|---|---|---|---|---|
| EUCLID (DN2 layout over parts 1-2) | PL1 = part 1 LPP_DENS ×8 | RO1 = part 1 LPP_ROT | PL2 = part 2 LPP_DENS ×8 | RO2 = part 2 LPP_ROT | OP = part 2 LPP_LOGIC | TRO = LP_ROT | LEN = LP_LEN | ON = LP_ON |
| GLOBAL | MODE = LP_MODE | LSTN = LP_LISTEN | DENS = LP_DENS ×8 | CLU = LP_CLU ×8 | ROT = LP_ROT | LEN = LP_LEN | ON = LP_ON | – |

PL1/PL2 are the parts' **density offsets against the main density**
(the simple choice; not converted to pulses), shown raw (−256..256); ×8
= one detent moves 8/256. The engine clamps. One step per detent:
the page accumulates the encoder counts and takes 4 counts as one step
(digiemu's count; hardware [O]). SHIFT REG / PITCH / MUTATE / VIEW are
placeholders (the page's own 0..127). Bottom row: debug counters
("live"/"demo", opens, selects, encoder events, last encoder and delta).

Builds: `TARGET=dn143 scripts/build-mod.sh seqpage-proto out/leuclid-0.2.elemod`
and `TARGET=dn1 ... out/leuclid-0.2-os1.44.elemod` (1.44): both lint OK as
core 2.0a > leuclid 0.2 > seqp 0.3; seqp alone also lints (imports weak).

## 5. Evidence (1.43, digiemu)

Build `out/dn143-seqpage-leuclid.syx` (core 2.0a > leuclid 0.2 > seqp 0.3,
adapters (a)+(c)): fwcheck **settled at 1350M** (`out/check-seqp3`; `run`
FAIL is only stock's documented 0x12a read). `tools/runkeys.py` on that
folder with `tests/seqpage-nosettings.keys`; PNGs in `seqpage/`. (An
earlier run on 0.2 without the engine, settled at 1750M, gave the same
screens with the page's own values.)

| snap | shows | tag |
|---|---|---|
| ![](seqpage/menu-bottom.png) | FUNC+TRIG, DOWN ×16: **SEQUENCER is the last SOUND row**, stock "..." on the right | [V] the site ran; the stock menu draws the row |
| ![](seqpage/page-euclid.png) | YES on it: the page, EUCLID, track T1, `live o1 s1`: the row's select called `seqpage_open` once, the engine is linked | [V] |
| ![](seqpage/page-euclid-enc.png) | A +3, C +5, H +2, H −1: PL1 24, PL2 40 (3 and 5 steps ×8), ON 1 then 0 (the engine clamps 0..1); `e4 E8 d-4` | [V] see 5.1 |
| page-global / page-shiftreg / page-pitch / page-mutate / page-view .png | SYN1 / SYN2 / FLTR / AMP / LFO pick the section; the title, "n/6" and the tab underline follow | [V] |
| page-global-enc.png | GLOBAL shows the engine's values (MODE 1, DENS 64, CLU 128); B +4: LSTN 3 (clamped 0..3) | [V] |
| page-updown.png | DOWN, UP while open: nothing changes | [V] taken |
| ![](seqpage/closed-menu.png) | NO: back to the SOUND menu, same row selected | [V] |
| closed-main.png | a second NO closes the menu as stock does (the closing NO's release was taken) | [V] |
| ![](seqpage/trig-twice.png) | adapter (c): TRIG, TRIG on the main page opens the page (`o2`), EUCLID values kept | [V] |
| trig-closed.png | NO closes it | [V] |

### 5.1 Encoders reach ev_enc while the page is open [V]

`ev+12` is the encoder 1..8 (A..H: `E8` after H) and `ev+16` the signed
delta. In digiemu one `turn X n` arrives as **one event with delta 4·n**
(A +3 → 12 counts, H −1 → −4; digiemu sends 4 counts per detent,
`encoder_counts = 4` in devices/digitone.toml, and the driver passes the
counts through). The page accumulates and takes 4 counts as one step.
Hardware scaling (counts vs detents, acceleration) is [O].

### 5.2 The stock view under the page

The page takes every key but PLAY/STOP/RECORD and every encoder, so the
SOUND menu got no input while it was open: after NO it shows the same
selected row as before (closed-menu.png) [V by screen]. It is still
composed under the page every frame (`drawAll` runs before `ev_draw`)
[D: core_draw]. A RAM diff of the menu object over the open period and
a draw-count probe are [O] (probe written: scratch `seqpage/pseq.py`).

## 6. Adapter (b), GLOBAL SETTINGS: breaks first boot in digiemu [V, cause O]

The full build (all three adapters) **never settles**: twice, the same
3000M instructions, 14433 frames, 5009 "overlays". The frames alternate
between the main page and "INITIALIZING +DRIVE..." forever (probe from
its pre-settle snapshot: 5-8 of ~20 frames per second, unchanged over 20
emulated seconds). The same build without `settings.s` and its
`ev_settings` subscription settles. During that time none of the mod's
code runs except the no-op `ev_tick`/`ev_draw` handlers (call hooks).
core's `ev_settings` site 0x40072a34 is in the SETTINGS menu's
item **rebuild** 0x400725d4 (1.43): it clears the items (vtable slot 9),
re-adds PROJECT, SONG, PATTERN, SOUNDS, MIDI CONFIG, SYSEX DUMP, AUDIO
ROUTING, GLOBAL FX/MIX, CONTROL, … and restores the selection; it is
called from the menu's ctor (0x40072f16) and from a std::function
(0x40072a50), i.e. on some notification [D]. From the stuck build's
pre-settle snapshot, 3 s of hooks saw no rebuild, no `addItem` and no
`MenuItem` ctor call, so it is not a rebuild loop; what the row changed
earlier in boot is [O]. digihealth adds its SYSTEM INFO row the same way;
whether digihealth settles in digiemu was not tried [O]. Until then the
SOUND-menu adapter is the one to use.

## Open

- [O] Why the GLOBAL SETTINGS row keeps first boot from settling (section 6).
- [O] RAM diff of the SOUND menu object over an open page, and the menu's
  draw count while covered (probe `seqpage/pseq.py`, scratch, not run).
- [O] Encoder counts per detent and acceleration on hardware.
- [O] Adapter (c) is a heuristic (two TRIG presses in a row, no FUNC); it
  does not know which page is on screen. A check of the top view
  (ViewController stack, by vtable) would make it exact. (Found
  2026-11-28, menukey.md: the view list, sentinel 0x41a0a7f4, nodes
  {prev, next, view}; pvbase's `pv_sound_menu_up`, which the adapter does not use yet.)
- [O] Option B (a real View) not built; see section 3.
- [O] 1.44 at run time (digiemu runs 1.43 only); 1.44 values: site
  0x4007dee2, STR_CTOR 0x4018afc8, DRAWDOTS 0x4007c100, fillRect 0x400dd506,
  textf 0x400de0dc, text box 0x400de32c, FONT5 0x402319c8, active track
  0x41368ce0 [D].

## Reproduce

```bash
TARGET=dn143 scripts/build-mod.sh seqpage-proto out/leuclid-0.2.elemod
cp out/dn143-seqpage-proto.syx out/dn143-seqpage-leuclid.syx
(cd ref/digiemumac && .venv/bin/python -m emu.fwcheck $PWD/../../out/dn143-seqpage-leuclid.syx \
   --out $PWD/../../out/check-seqp3 --no-timing)
ref/digiemumac/.venv/bin/python tools/runkeys.py out/check-seqp3/work/build/dn1-*/ /tmp/x tests/seqpage-nosettings.keys
TARGET=dn1 scripts/build-mod.sh seqpage-proto out/leuclid-0.2-os1.44.elemod   # 1.44
```
