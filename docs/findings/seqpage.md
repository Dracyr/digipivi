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

(to be continued: page approach, encoder check, prototype)
