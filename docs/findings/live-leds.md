# Live Euclid: trig-key LEDs show the live pattern (DN mk1, 1.43 run, 1.44 ported)

Status: **in progress** (checkpoint 2: path found, hook built, emulator run
pending). Tags: **[V]** verified two ways, **[D]** read once / ported by
signature, **[O]** open.

## 1. How the firmware lights the trig keys (1.43)

- **LedManager** (`StaticSingleton<LedManager>`, getter 1.43 `0x4014a2cc`,
  1.44 `0x4014a540`) rebuilds the whole key-LED frame every UI frame (~30 Hz,
  stopped or playing, with no `setLedsDirty`): reset all claims
  (`0x40016f10`), the visible views set their LEDs, then every LED nobody
  claimed is set dark (`0x40016f38`), and the panel driver sends only changes.
- `LED set 0x40016e62(LedManager*, led, mode, colour)`: **the first set of an
  LED in a frame wins** (a claim flag per LED); mode 1 = off (colour forced
  to 2), 2 = solid, 3/4 = blink variants. `0x40016f78(key)` = LED id of trig
  key 0..15. Same addresses in 1.44.
- Trig keys on the grid (RECORD on) come from the PatternGridView LED update,
  1.43 `0x4004840e` (1.44 `0x4004842c`): playhead first (white, 20), then per
  key, step = page*16 + key: note trig red (3), lock trig yellow (23), the
  rest left dark. Its note-trig test is `jsr 0x40034ace` = stepFlag(trk,
  step, 1) at 1.43 `0x40048936` (1.44 `0x40048954`).

## 2. Hook (mods/live-euclid 0.4)

Site: the `jsr 0x40034ace` above → `le_led_trig(trk, step)` (UI task).

## Open

- Emulator verification (in progress).
