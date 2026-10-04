# A SOUND-menu entry and a full-screen mod page (DN mk1, OS 1.43, ported to 1.44)

Status: **in progress (checkpoint)**. Tags: **[V]** verified two ways,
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

Text routine notes [D]: `textf` draws white text, `y` is the glyph's bottom
row (y = 0 is the panel's bottom). The text box routine is what the stock
menus use: it clears a box as wide as `template` (e.g. "XXXX") with
fillRect colour 0, then draws `fmt` left/centred/right at x; the SOUND
menu's "..." is `textbox(bmp, FONT5, x+19, y+2, 2, 0, 0, "...")`. Three
more fonts are referenced by the stock text routines (1.43 0x402309c4,
0x40231f58, 0x4022eb58; 1.44 +0x400) [D, not tried].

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

`item.s` holds the row (label "SEQUENCER", select → `seqpage_open(0)`, the
stock "..." drawer, a no-op change). Sections EUCLID / GLOBAL / SHIFT REG /
PITCH / MUTATE / VIEW on TRIG..LFO; eight slots named after `src/live.h`
(EUCLID: PL1 RO1 PL2 RO2 / OP TRO LEN ON = LP_K1, LP_R1, LP_K2, LP_R2,
LP_OP, LP_TRO, LP_LEN, LP_ON); values are the prototype's own 0..127
until the page is wired to `live_set`/`live_get`. Bottom row: debug
counters (opens, selects, encoder events, last encoder and delta).

Builds: `TARGET=dn143 scripts/build-mod.sh seqpage-proto` and `TARGET=dn1`
(1.44): both lint OK with core 2.0a (RAM 2444 bytes).
