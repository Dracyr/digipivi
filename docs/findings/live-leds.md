# Live Euclid 0.4: the trig-key LEDs show the live pattern (DN mk1)

Status: **works on 1.43 in digiemu**; 1.44 built and linted, addresses
ported by signature [D]. Tags: **[V]** verified two ways (disassembly plus an
emulator hook or LED dump), **[D]** read once / ported by signature, **[O]**
open. No firmware bytes reproduced beyond short operand snippets.

## 1. How the firmware lights the trig keys (1.43)

**The frame.** `LedManager` (RTTI `StaticSingleton<LedManager>`; getter 1.43
`0x4014a2cc`, 1.44 `0x4014a540`, returns `*0x419efd98` / `*0x419f0d98`)
rebuilds the whole key-LED frame **every UI frame, ~30 Hz, stopped or
playing**, with no `setLedsDirty` involved [V: 30 calls of the grid LED update
per emulated second on an idle grid, zero `0x400e5162` calls in that time]:

1. `0x40016f10` clears every LED's claim and colour;
2. the visible views set their LEDs through **`0x40016e62(LedManager*, led,
   mode, colour)`**: if the LED is already claimed this frame the call does
   nothing, so **the first setter of an LED in a frame wins**; mode 1 = off
   (colour forced to 2), 2 = solid, 3/4 = blinking variants (`0x40016de2`
   toggles them) [V for 1/2 by hooks, D for 3/4];
3. `0x40016f38` sets every unclaimed LED off and flushes; the driver
   (`0x400f9518` slot cache, `0x400f90fc` selectors) sends only changes to the
   panel MCU [V: the LED stream in digiemu].

`0x40016f78(key)` maps trig key 0..15 to its LED id (table at `*0x4052a1e0`)
[V]. Both routines are at the same address in 1.44 (only their absolute
operands differ) [D].

**The trig keys.** Outside grid recording the trig keys are the keyboard
(dim white 21 for playable keys, red playhead) and show no trigs [V]. With
RECORD on, `PatternGridView`'s LED update, 1.43 **`0x4004840e`** (1.44
`0x4004842c`, same code +0x1e; thunk `0x400489fa` for a secondary vtable)
draws them [V: hooked; caller of every trig-key set]:

- visible page = `0x4002c88e(ProjectSettings*)`, step = page·16 + key; keys
  past the track's length on that page: off;
- **the playhead first**: white (20), solid, if it is on the visible page —
  so it wins over anything later [V];
- then per key: `x = stepFlag(trk, step, 1)` (`0x40034ace`, note trig),
  `y = stepFlag(trk, step, 2)` (`0x40034ae4`, lock trig), and two lock tests
  (`0x40034b52`, `0x40034bd2`). x or y: **red 3** (note trig) / **yellow 23**
  (lock trig) / green 9 (a third state, d7 && step == a stored index; [O]),
  mode 2, or 3 (blink) when the lock tests are true [D]; neither: nothing
  (stays dark) unless the lock tests or the green state apply [D].
- The page LEDs (ids 45..42) are bright red 38 for the visible page, dim 39
  for the others; playing, the playing page's LED blinks [V].

Palette (41 entries, RGB 0..31, sent by the firmware) [V]: 2 off (1,1,1),
3 red (31,0,0), **4 half red (15,0,0)**, 5 (8,0,0), 9 green, 11 half green,
20 white, 21 grey (24,24,24), 23 yellow, 38/39 red / half red (page LEDs).
So the hardware can show a trig key at full or half red: that is the
"stored trig underneath" look used below.

## 2. The hook

**Site** (one 6-byte `jsr`, args unchanged): the trig loop's
`jsr 0x40034ace`, **1.43 `0x40048936`, 1.44 `0x40048954`** (stock
`4eb940034ace` in both) → `le_led_trig(Track*, step)` in `le.c`. It runs in
the UI task inside the LED update (never at interrupt level), and calls the
firmware only there:

- not a gated synth track (`t ≥ 4`, or `!live_tracks[t].p[LP_ON]`), or before
  the first pattern build: returns the stock `stepFlag(trk, step, 1)`;
- gated: returns bit `step` of **`live_current_mask(t)`** (new in `live.c`:
  the mask buffer of the loop the gate is playing, or will play when
  stopped), so a generated trig gets the stock red;
- a stored note trig the pattern leaves silent: `le_led_trig` itself sets
  the LED **half red (4)**, solid, before the stock code (whose later set is
  ignored); a stored lock trig where the pattern fires: red (it plays as a
  note trig); a lock trig elsewhere stays the stock yellow.

The playhead, page LEDs, function keys, the keyboard mode and every
non-gated track are untouched. **No refresh request is needed**: the update
runs every frame, so a knob turn or a loop wrap shows on the next frame
(~33 ms) [V below]. The 1.44 values: cflag `LEDMGR_AT=0x4014a540`, site
`0x40048954`; the update routine diffs against 1.43 only in absolute
operands and branch targets [D].

Found on the way:
- **Pointer results come back in d0** in the firmware; the mod's gcc (m68k
  Linux ABI) reads a pointer-returning call's result from **a0**. The first
  build passed garbage as `LedManager*` [V]. Getter typedefs now return
  `unsigned`; `le_key`'s `DN_PROJ_ACTIVE_TRACK` call had the same latent bug
  (it worked because that routine leaves the Track* in a0) and is fixed too.
- **1.43 and 1.44 code is identical only up to 0x40047325**, not to
  0x4004ffff as `dn1_143.h` said: from 0x40047326 it moved (this routine
  +0x1e). Corrected in `dn1_143.h` [V by disassembly diff]. Any 1.43 address
  taken from 1.44 in 0x40047326..0x4004ffff (e.g. the PatternGridView
  copy/clear/paste slots in dn1-144-sequencer.md 2.3) needs a re-check [O].
- **Stock FUNC+LEFT/RIGHT on the grid shift the track's trigs** by one step
  (stock run below: T1's trigs 1,7 → 2,8); the dev controls take that combo.

## 3. Verification (1.43, digiemu) [V]

`tools/ledsnap.py` (new): seeds `panelleds.LedState` from the firmware's
RAM shadows, decodes `session.ev['uart_out']` and writes per snap the palette
index of all 72 LEDs (`leds.json`), a text line and a panel PNG (the OLED over
the 16 trig keys and the 4 page LEDs in their LED colours; digiemu's own panel
is tkinter and cannot render headless). Builds: `out/dn143-live-euclid-test.syx`
(settled at 1400M, `out/check-leds-t`) and `-srtest` (1450M, `out/check-leds-s`);
`run` FAIL is only stock's documented 0x12a read.

`tests/live-leds.keys` on the test build vs stock (`leds/test/`,
`leds/stock/`). `#` red, `+` half red, `W` playhead, `.` dark:

| snap | live-euclid-test | stock |
|---|---|---|
| rec-e5 (RECORD) ![](leds/test/rec-e5.png) | `#...#.+# ..#..#..` = **1 5 8 11 14**, stored trig 7 half red | `#.....#. ........` (stored 1, 7) |
| rec-e6 (FUNC+RIGHT) ![](leds/test/rec-e6.png) | `#..#..#. #..#..#.` = **1 4 7 9 12 15** = E(6,16) | `.#.....# ........` (stock shifted the trigs) |
| rec-e6-page2 | the same pattern on steps 17-32; stored step 29 half red | `.#...... .....#..` |
| rec-t4 (T4) | `#....... #.......` | identical, all 72 LEDs |
| play-e6 | the pattern + white playhead on key 5 | playhead on key 5 |
| norec (RECORD off) | keyboard | identical, all 72 LEDs |

LED-by-LED diff mod vs stock: only trig keys 0..15 differ, and only on track
1's grid snaps; the page LEDs and every other key are identical in all 10
snaps; track 4 and the keyboard snaps are identical in full.

**Shift register between loops** (`tests/live-leds-sr.keys`, `--watch 100`,
`leds/sr/watch.txt`): page 1 of the 64-step track changed once per loop, at
the wrap, and each loop equals `tools/live_ref.py`'s prediction (stored trigs
at steps 1 and 7 half red where the loop leaves them silent):

| loop | LEDs (page 1) | model |
|---|---|---|
| 0 (from 1.1 s) | `#.#..### ##....#.` | `#.#..#####....#.` |
| 1 (12.8 s) | `#..#..+. .###..##` | `#..#.....###..##` |
| 2 (23.9 s) | `+##...#. .....###` | `.##...#......###` |
| 3 (35.1 s) | `+.#...+# ##..#.##` | `..#....###..#.##` |

Host: `make test` passes; `tools/test_live.py` now also checks
`live_current_mask` against the model at every loop start.

## Reproduce

```bash
for m in live-euclid live-euclid-test live-euclid-srtest live-euclid-pitchtest; do TARGET=dn143 scripts/build-mod.sh $m; done
TARGET=dn1 scripts/build-mod.sh live-euclid        # 1.44: out/leuclid-0.4-os1.44.elemod
(cd ref/digiemumac && .venv/bin/python -m emu.fwcheck $PWD/../../out/dn143-live-euclid-test.syx \
   --out $PWD/../../out/check-leds-t --script $PWD/../../tests/smoke-dn1.keys --no-timing)
ref/digiemumac/.venv/bin/python tools/ledsnap.py out/check-leds-t/work/build/dn1-*/ tests/live-leds.keys docs/findings/leds/test
ref/digiemumac/.venv/bin/python tools/ledsnap.py out/check-leds-s/work/build/dn1-*/ tests/live-leds-sr.keys docs/findings/leds/sr --watch 100
```

## Open

- **[O]** The green (9) state and the mode-3 "lock" blink in the stock loop:
  not triggered in the runs (holding a trig, a p-lock by encoder, a lock
  trig did not produce them). On a gated track a generated step keeps them,
  a dimmed stored trig does not.
- **[O]** 1.44 at run time (digiemu runs 1.43 only).
- **[O]** Half red (15/31) on hardware: the page LEDs use the same level for
  "other pages", so it should read as dim; not seen on a unit.
- **[O]** MIDI tracks 5-8 are not gated, so their keys stay stock.
