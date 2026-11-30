# bactmacro: BC/AT per-track macros and stock overlays (DN OS 1.44)

Status: **prototype verified in digiemu on OS 1.44** (`TARGET=dn1 scripts/build-mod.sh bactmacro`;
not yet in `make release`). Stock overlay compositing (`pv_popup_*`, `pv_toast_*`) ported to
`pvbase`, `pvperform`, and `pvpunch`. Tags: **[V]** two independent checks, **[D]** read once,
**[O]** open.

## Why Breath Controller + Aftertouch

Each Digitone synth track already has four 4-destination performance controllers saved inside
its Sound (`SoundModConf`): Mod Wheel (MW), Pitch Bend (PB), Breath Controller (BC), and
Aftertouch (AT). Using **BC + AT** as 8 per-track macros (2 per synth track, 4 destinations
each) gives:

- **0 bytes of `core_projdata`**: routings live in stock Sounds, Kits, and Projects and switch
  automatically with the pattern's kit. **[V]**
- **0% audio ISR cost**: stock's controller stage (`0x4009c078`) already runs every 32-sample
  block (~1500/s) with built-in 1-pole lowpass smoothing (~3%/block, τ ≈ 22 ms, settles in
  ~95 ms). **[V]**
- **0 firmware patch sites**: pure `core-dn1` event subscriber (`requires: ["core"]`, `core >= 3.3`).

## Engine and storage addresses (OS 1.44)

- **Live setter**: `0x4009c250` `void (void *base, int track, int value)` writes any synth
  track `0..3` independently without changing `fw_active_track`; `value = MIDI * 256`
  (`0..32512`). **[V]** (disassembly + digiemu)
- **Live SRAM arrays** (`int16_t[4]`, indexed by synth track `0..3`):
  - AT target / smoothed read-back: `0x80004630` / `0x80004670` **[V]**
  - BC target / smoothed read-back: `0x80004638` / `0x80004680` **[V]**
  - Live values apply immediately mid-note (playing or held KEYBOARD notes) and persist across
    `STOP`, double-`STOP`, `PLAY`, and pattern switches (`A01 -> A02 -> A01`). **[V]**
- **Routing slots (`SoundModConf`)**: `Project` (`fw_project` / `0x419f0de0`) + `0x250`
  (`KitActive`) + `0x60 + 0x328 * t` (`Sound(t)`), data pointer at `+0x10`. Inside `sound_data`:
  - BC: 4 slots at `+0xef` (unaligned odd offset), 4 bytes each `{int16_t depth_8_8, int16_t dest_slot}` **[V]**
  - AT: 4 slots at `+0xff`, 4 bytes each `{int16_t depth_8_8, int16_t dest_slot}` **[V]**
  - `dest_slot > 0` is routed (`0` displays `META ---`).
  - **C++ `SoundModConf` sub-objects**: inside `Sound(t)` at `+0x1e0` (BC) and `+0x278` (AT),
    all sharing vtable `0x401c366c` across `T1..T4`. `vtable+0x50` (`0x400ab60a`,
    `void setSlot(void *mod_obj, int32_t slot, uint32_t packed_depth_dest)`) writes the slot
    into `KitActive`, notifies observers (live audio sync + kit dirty flag for persistence
    across pattern switches/saves), and is what stock's own `PASTE MODULATIONS` calls. Stock's
    `CLEAR MODULATIONS` writes `0x00000000` to all 4 slots. **[V]** (disassembly + digiemu)

## Opening stock `MODULATION SETUP` directly

- **Invokers**: BC `0x4007f7fa`, AT `0x4007eec2` (`void (void *any_data)`). **[V]**
  *(Reference: PB `0x4007f61a`, VEL `0x4007f1cc`, MW `0x4007f43a` [D].)*
- **Argument**: triple indirection `any_data -> &menu_ptr -> dummy_menu`, where
  `*(uint32_t *)(dummy_menu + 0x64) == 0x41a0a7e0` (`ViewController`). No other field of
  `dummy_menu` is read. **[V]** (disassembly + digiemu)
- **Context constraint**: must be called from `ev_key` (calling `VIEW_PUSH` from `ev_tick` /
  `drawAll` crashes at `0x400e6496` with `pc = 0`). **[V]**
- **Track targeting**: opens for `fw_active_track` (`0..3`); switching first via
  `DN_SELECT_TRACK` (`0x4002ffae`) + `DN_SELECT_TRACK2` (`0x4002ff18`) on
  `fw_project + DN_PROJ_SETTINGS_OFF` targets any synth track cleanly. **[V]**
- **Yielding while open**: `ModSetupView` sits in `VIEW_LIST` (`0x41a0a7f4`) with vtable
  `0x401c8ae4` at `*view` (offset `+0x0`, unlike `SoundSetupMenuView` at `-0x38`). It stays in
  `VIEW_LIST` underneath its destination picker list until popped on `NO`/`YES`. **[V]**

## Stock overlays over mod pages (`pvbase`, `pvperform`, `pvpunch`, `bactmacro`)

- **`PTN` / `BANK` modal popup**: tapping `PTN` (`BANK A : SELECT PTN`) or `BANK`
  (`SELECT BANK A..H`) pushes vtable `0x401c68dc` at the head of `VIEW_LIST` (`0x41a0a7f4`,
  or node 1 under `FUNC`'s view). **[V]**
  - Box geometry in `Bitmap->pixels` (`*(uint8_t **)((char *)bmp + 0x10)`, 128×64 column-major
    SSD1306): white frame on top-down rows `19..43` (+1 px halo `18..44`, pages `2..5`, masks
    `0x1f, 0xff, 0xff, 0xfc`); horizontal width varies (`15..113` for `SELECT PTN`, `22..105`
    for `SELECT BANK`) and is detected from the longest white run on row `19` (`page 5 bit 3`). **[V]**
  - `NO` cancels `0x401c68dc` on **release** (both press and release must pass to stock). **[V]**
  - Picking a pattern via tap-`PTN` + trig pops `0x401c68dc` on trig **press** and commits the
    pattern switch on trig **release** (pattern chaining); picking a bank on `SELECT BANK A..H`
    switches the popup on trig press and stock suppresses that trig's release. Tracking passed
    trigs per bit (`stock_trigs`) passes the matching release on pattern picks while never
    getting stuck after a bank pick. **[V]**
  - `ev_key_leds` handlers (`perform_leds`, `punch_leds`) skip the 16 trig LEDs while
    `selecting || pv_popup` so stock's white/red pattern & bank LEDs show through. **[V]**
- **Top-bar toasts**: `0x41a5b6ee` (`uint16_t`, `fw:title`) is nonzero while stock's header bar
  (`y = 54..63`, pages `7` and `6 & 0x03`) shows a message (`FUNC+YES` temp save, `FUNC+NO`
  reload, track/pattern names). Arming on `FUNC+YES`/`FUNC+NO` lets confirmation toasts
  composite cleanly without hiding the page header on track/pattern switches; `pv_toast_save`
  also checks `!pv_sound_menu_up()` so `SOUND` menu's own header never leaks through when a
  page is stacked over `SOUND`. **[V]**
- **Cost**: `pvbase` caches `pv_popup` once per UI tick in `pv_menu_tick` (order 10) so
  `perform_tick`, `perform_leds`, `punch_tick`, and `punch_leds` read one byte instead of
  walking `VIEW_LIST`. **[V]**
