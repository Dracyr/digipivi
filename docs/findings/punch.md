# pvpunch: punch-in effects on pvbase's fire filters (pv 0.11, DN OS 1.44)

Status: **works in digiemu on 1.44**, in the release image (pvbase + pveuclid + pvturing +
pvpunch) and with pvbase alone underneath. Not on hardware. From the punch-fx spike
(shelves-spikes `ccr-8a9d42e6-q5zc37`, `spikes/digi-euclid`, pfx 0.2; its findings:
`docs/findings/punch-fx.md` there). Tags: **[V]** two independent checks, **[D]** read
once, **[O]** open.

## Why pvbase had to grow

The spike patched 15 sites itself, four of them pvbase's (the gate 0x40094580, the
word 0x400945f2, the notes 0x4009461e, the LED frame 0x40018332). elekloader refuses two
mods on one site, so the spike could not be installed beside pvbase. In the pv family
pvbase owns the step fires and offers them as events; it now owns every site the spike
needed, and pvpunch patches nothing (`pvpunch 0.11: 0 sites`).

## The interface (src/pv.h)

Two kinds of events, all tables pvbase declares:

- **Decisions** (as before; synth tracks 0-3): `ev_step_gate` (does the step fire),
  `ev_step_note` (its notes). The first handler with an answer decides. pveuclid and
  pvturing use them, unchanged.
- **Filters** (new; every track, synth 0-3 and MIDI 4-7): each handler gets what the one
  before it returned, the first what the stock step and the decisions made.

| table | handler | sites (1.44) | stock instructions under the jsr |
|---|---|---|---|
| `ev_fire_step` | `int (t, step, len)` -> the step to read | 0x40094532 synth, 0x400948d4 MIDI (8 bytes) | `move.l 96(sp),d4; move.l 108(sp),d3` (d2 MIDI) |
| `ev_fire_word` | `unsigned (t, step, first, word)` -> bits 0-1 | 0x40094580 / 0x400945f2 synth, 0x40094926 / 0x4009499c MIDI | the two reads of the step word |
| `ev_fire_cond` | `int (t, step, pass)` -> 1, 0, -1 | 0x400945d4 / 0x4009497a (after the condition call), 0x400945de / 0x40094984 (the probability argument) | `lea 16(sp),sp; tst.l d0`; `mvs.b 968(a0),dN; move.l dN,-(sp)` |
| `ev_fire_notes` | `const s8 *(t, step, notes, trk)` -> 8 notes | 0x4009461e synth, 0x400949c4 MIDI | `lea (a3,d0.l),a1; clr.l d0` (a2/a4 MIDI) |
| `ev_fire_vel` | `int (t, step, velocity)` -> velocity | 0x4009480a synth, 0x40094bc2 MIDI | `move.l 48(sp),d0; moveq #1,d1`; `move.l 52(sp),d1; move.l a3,d0` |
| `ev_fire_locks` | `int (t, step, struct pv_lock *out, room)` -> count | 0x400947ce synth | `move.l #1500,d0` |
| `ev_key_leds` | `void (mgr)` (UI task) | 0x40018332 (the LED frame) | `jsr VIEWLEDS`, after the page's keys |

Choices made in the interface:

- **The clock sees the real step.** It moved from the first gate read to the step load
  (`pv_step`), before the filters, so a remap (repeat, reverse) never moves a parity or a
  loop. pveuclid and pvturing catch up from it as before.
- **pvbase keeps the firmware's layouts.** A lock filter returns (slot, 8.8 value) pairs;
  pvbase writes them into the event's list (set the slot's entry, else append, at most 79).
  A word filter's answer is masked to bits 0-1. A step filter's answer outside 0..len-1 is
  ignored. Velocity is clamped to 0..127. Mods never see the lists or the frame.
- **A generated trig plays the track's NOTE on every track.** pvbase's default for a fire
  with no stored note trig (a rhythm's, a thicken's) now covers the MIDI tracks too, so a
  filter that fires an empty step needs no note logic of its own (the spike's `forced`
  path is gone from the engine).
- **The probability is forced by its argument.** 0x400fdce0 passes anything >= 100 without
  touching its random state, and fails 0 [D: read]; `ev_fire_cond` -> 1 asks with 100, 0
  with 0.
- **MIDI locks are not offered.** The spike's MIDI lock site (0x40094b6e) did nothing: which
  lock parameter is which CC slot is unknown [O]. No site without a use.

## Where the effects sit: around the rhythm and the register

Per fire the order is: the step read (`ev_fire_step`: position row) -> the decisions
(pveuclid's gate, pvturing's note) **for the step read** -> the filters (density, pitch,
expression rows) over what they decided. So:

- **Beat repeat, fragment, reverse, half-time replay the generated pattern and its
  melody**: pveuclid's gate and pvturing's note are asked about the step read, in the loop
  playing (the clock's parity). tests/golden/punchrhythm.keys: a 4-step repeat over EUCL +
  PTCH TRIG plays the generated trig on step 20 with its register note 67 four times
  **[V]** (golden + the engines' own model checks unchanged).
- **The rhythm and the register run on in real time underneath**: their clocks advance by
  the real step, so letting go lands where they would have been (the golden's `released`:
  36 and 40, the loop's own notes).
- **Density filters act on what the rhythm decided**: thin drops any note trig that fires,
  generated or stored; thicken fires empty steps, which are generated trigs: with PTCH TRIG
  they play the register's note (`punchrhythm` `thicken`: 13 steps on track 1, register
  notes), without it the track's NOTE (punchcheck `thicken`: note 60) **[V]**.
- **Pitch filters transpose what the register chose** (octave up over the melody: 85 -> 97,
  84 -> 96) **[V]**.
- One approximation: a read step from the anchor's slice is answered from the loop
  playing now; when a repeat spans a loop wrap, a track whose two loops differ (an SR part,
  a register rebuild) plays the new loop's steps in the old slice's places. [D] PV's call
  whether that matters [O].

## The mod (mods/pvpunch, src/punch.c)

The engine is the spike's fx.c renamed (`punch_*`), with: no `forced` notes path (pvbase's
NOTE); `punch_word` returns at once when no density effect is on and the step is not
muted (both reads alike); a step past the length is left alone; the interrupt's state is
never written by the UI task (`punch_init` sets the settings only; `punch_reset`, the
whole state, is for host tests: the device starts at 0). The glue: no writable initialized
data (the spike's `last_pattern = -1` and `pfx_midi_dub = 0xff` are gone: `last_pattern1`,
no MIDI locks), the mask in project block 'PVPU' (was 'PFX1'). The Mod Menu
(FUNC+TRIG twice, menukey.md) > PUNCH FX is its home: it turns FX mode on.

### The tracks: one mask (PV's design, 2026-10-07)

The spike had a track mask per row of effects (position, density, pitch, expression), with
T1-T4 toggling tracks in the rows of the trig keys held. PV's design replaces them with one
mask of all 8 tracks; I found no reason to keep the rows. The engine takes
`punch_conf.tracks` (bit t: track t takes every effect; none: nothing happens); the glue
writes it as `mask ^ held`:

- **FUNC + T1-T4** toggles a track in the mask. One mask per project (PV, 2026-10-09:
  the tracks are a performer's setup, not a pattern's), saved in 'PVPU', 4 bytes: version 2,
  the mask. A pattern change keeps it (it releases the latches only). Version 1, a mask per
  pattern in 96 bytes, was never released and is ignored; it took 84 bytes more of core's
  project data.
- **MIDI** switches what T1-T4 address: the synth tracks or the MIDI tracks (a mode, shown on
  screen). Its key code is 2 (digiemu's devices/digitone.toml labels it MIDI).
- **T1-T4 held** (no FUNC) invert those tracks while held: a one-off pick. A key's release
  takes back the track its press put in play, even if MIDI switched the group meanwhile.
- **The default mask is empty**: an effect does nothing until a track is in play (PV: "with
  nothing masked, hold T1+T2, press an effect"). The trig keys are dark while no track is
  in play, grey otherwise.
- **MIDI and T1-T4 (presses, releases, repeats) are FX mode's**: they do not reach the
  firmware, so its MIDI mode and active track stay as they were in FX mode (the stock MIDI
  key would turn T1-T4 to the MIDI tracks; a T key selects the active track). To change
  the active track, leave FX mode (NO with nothing on, or hold a T key alone: below).
- **Kept**: trig key held = its effect while held; FUNC + trig latches (no clash: FUNC + T
  is the mask, FUNC + trig a latch); NO panics (then leaves); YES steps quantize (step,
  beat, bar; shown since the UX review, below).
- The SEQUENCER page's keys still come after FX mode's (ev_key order 35 vs 40), so with the
  page open FX mode has T1-T4 and MIDI.

### The screen (ev_draw, after the page's: FX mode draws over it)

- Left, 37 px of 128: the synth tracks (T1-T4) above the MIDI tracks (M1-M4), each a 2x2 of
  cells drawn as the SEQUENCER page's track box (14 x 9, corners left out, the name at
  +3, +2: seqpage.c), wrapped in a rounded box; the group T1-T4 address outlined once more,
  2 px out.
- A track in play (mask ^ held) is filled with its name inverted (the rounded shape
  inverted after the text, as the page inverts its title bar); the others are outlines.
- Under the tracks: the quantize, `Q:STEP`, `Q:BEAT` or `Q:BAR`.
- Right: `PUNCH FX`, then a legend of the 16 effects as the trig keys group them, a row per
  4 keys (REPT FRAG REV HALF / GATE THIN THCK COND / OCT+ OCT- CAML SCAL / HARM VRMP DUB
  FM), each a 20 x 9 cell drawn as the track cells. Running (held or latched, a track in
  play): inverted. Wanted with no track in play (held or latched, the mask ^ held empty):
  outlined, so a press shows it was taken.
- While the mask is empty and no track key is held: `HOLD OR LATCH TRACK` at the bottom
  (19 characters, 75 of the 87 px right of the tracks), inverted while an effect is wanted.
- YES: the new quantize big over the legend for PV_SW_TICKS (~1 s, as EUCL's ON/OFF):
  `QUANTIZE` and the word in 3 x 5 glyphs of our own (`big_glyphs`, S T E P B A R) at 4x,
  black on a white rounded box. The stock fonts at 0x40230dc4, 0x40232358 and 0x4022ef58
  (seqpage.md's three untried ones) are 4 x 5, not bigger [V: drawn in digiemu].
- Redraws: punch_tick keeps what the screen shows (mode, group, the flash, the quantize,
  the hint, tracks, effects) as one word and asks for a frame when it changes, as the page does (`ctrl + 0x20`). Leaving FX
  mode asks for one too, so the stock screen (or the page) comes back at once.
- Firmware calls: FILLRECT and TEXTF (FONT5), the page's.

### The track keys' LEDs (PV's design)

In FX mode pvpunch sets T1-T4 and MIDI in the LED frame before the stock views (the first
setter wins), so stock's active-track red and its MIDI-mode white give way:

- T1-T4: the group they address, the synth tracks blue, the MIDI tracks purple; half
  (palette 15, 36) while the track is in play (mask ^ held), full (14, 35) while an effect
  is on (held or latched; the wish, not the quantized engine state) and it is in play; off
  out of play.
- MIDI: white (20) while T1-T4 address the MIDI tracks, off otherwise (as stock).
- Outside FX mode nothing is claimed: stock's LEDs (the `left`, `stopped` snaps: T1 red).
- **DN_LED_SET ids: T1-T4 are 47-50, MIDI 41** (src/dn1_144.h `DN_LED_TRACKKEY`,
  `DN_LED_MIDIKEY`) **[V]**: the firmware's id table at *0x4052b1c4 holds 47..50 (read in
  RAM), and setting them lights LED stream 46-49 and 40 in the goldens, one below, as the
  trig and page keys are.
- The goldens' PNGs (tools/ledsnap.py `render`) now draw MIDI and T1-T4 small, top left
  above the trig keys. Only the punch stories were re-recorded with it; other goldens keep
  their older PNGs (the PNGs are for review, the compare is the JSON).
- Re-recorded goldens: only LEDs 40 and 46-49 changed, in FX-mode snaps (diffed). New snap
  `punchmask/midi-hit` (MIDI track 1 hit: full purple).

Earlier UI fixes, kept:

- **The menu's screen stayed up after PUNCH FX** in the spike (its own `fxmode.png`):
  nothing asked for a redraw. FX mode's own screen asks now.
- **A held key blinked on a frame counter**: its phase at a snap moved with the build's
  timing, so it could not be in a golden. It blinks with the active track's steps (solid
  while stopped): golden.py snaps mid-step, so the phase is the story's.

Sizes (-Os, as the other mods since 0.11; tools/resources.py): pvpunch 5148 bytes (`.bss`
with 128 bytes of masks); pvbase 5888 with 16 sites (was 4). The release's RAM 33696 ->
40172 of 131072.

## UX review tweaks (2026-10-08)

The UX review (`docs/findings/ux-review.md` in the digipivi-ux workspace) scored PUNCH FX
3/5. PV's calls, done here: quantize visible (its issue 1), which key is which effect (6),
the empty mask (7); 8 and 9 are proposals below, not built. The screens are under
**The screen** above; the goldens `punch` (`idle`, `nomask-held`) and `punchmask`
(`quant-flash`, `beat`, `all-latched`) show them **[V]**.

### Which key is which effect: options tried in digiemu

Each built and run with the same story (`docs/findings/punch-ux/`, `X-NAME.png`):

| option | screens | for | against |
|---|---|---|---|
| **A: the legend always** (built) | `a-legend-idle`, `a-legend-nomask-held`, `a-legend-running`, `a-legend-q-flash` | positions never move: the eye learns the 4x4 as the hand learns the keys; what runs is lit in place; all 16 fit (no "+N"); no gesture to learn | 4-letter names (FRAG, THCK, CAML, VRMP); the idle face goes |
| B: the legend while FUNC is held, else the face and the running names | `b-func-idle`, `b-func-func`, `b-func-running` | full names while running; FUNC is held anyway to latch | a hold (the commoner gesture) shows no legend; the screen swaps under the hand; FUNC + T also edits the mask |
| C: the legend while nothing runs, the names once something does | `a-legend-idle` (same), `c-idle-running` | full names while running | the first press swaps the legend for a list: the key you look for next moves |
| D: a long press (NO, or a free key) shows it | not built (B's screen) | no screen space spent | NO is the panic, a long press delays it; a gesture to remember on stage |

A is built: on stage the screen is read in a glance, between hits, and a fixed grid
answers both "which key" and "what is on". The row-per-4-keys layout follows the trig
keys' groups of 4 (position, density, pitch, expression). PV (2026-10-08): the names
stay, the face is dropped for good (no code of it is left).

### 8: the Mod Menu from FX mode (PV's rule, built 2026-10-08)

Before: a held T key in FX mode was a one-off pick, never the Mod Menu (punch_hold took
every hold), so the habitual hold-then-YES stepped the quantize; reaching EUCLID was NO
(released every latch), NO (left), then the menu. Proposals were 8a (FUNC + NO leaves,
latches kept, an FX tag), 8b (FUNC + hold T), 8c (a new menu combination for every mode).

PV's rule: **a track key held for the stock hold time with no effect key pressed during the
hold opens the Mod Menu; a hold that pressed an effect stays a one-off pick.**

2026-11-28 (pvbase on core-dn1 4.0-pv1, now 5.4-pv1, menukey.md): the Mod Menu is no longer the hold's
— it opens with FUNC+TRIG on the SETUP menu. What survives of the rule: the
hold (no effect pressed) still leaves FX mode, the latches playing on, and
a hold that pressed an effect stays a one-off pick; reaching the Mod Menu
from FX mode is FUNC+TRIG twice, the latches playing on either way
(punchnav).

How core-dn1 2.2 counts a hold (`ref/elekloader-core-2.2/mods/core-dn1/menu.s`,
`core_dn_key`) **[D: read]**: its key site runs before core_key (the mods' ev_key), so it
sees every key even when a mod's ev_key takes it. A track key pressed alone (flags exactly
1: no FUNC, no other key down) is remembered; any other key pressed later forgets it, as
does a knob turned; the stock held event (flags 9, ~0.4 s) for the remembered key then asks
ev_hold's handlers, and opens the menu if none takes it. So pvpunch swallowing the T key
in ev_key never blocked the menu: punch_hold returning FX mode's flag did. And core's own
rule is PV's: an effect pressed during the hold (or held before it) means no hold event.

Built: punch_hold, in FX mode, leaves FX mode and returns 0, so core opens the Mod Menu.
**The latches and the mask stay and play on** (the engine never looked at FX mode); what
the keys held is let go (their releases now go to the firmware). Mod Menu > PUNCH FX comes
back to the same latches. While effects play out of FX mode (a track in play and an
effect latched), pvpunch draws a black `FX` tag, 11 x 8 at x 92, y 55, in the stock
header's blank stretch between its pitch and its tempo (also blank on the SEQUENCER
page's title bar). The Mod Menu clears the screen after the mods draw (core_dn_draw), so
the tag is not on the menu itself. The tag is not unreasonably complex: one test in
punch_draw, a bit in the screen word for the redraw.

Verified (`punchnav`, both sets) **[V]**: T2 held alone in FX mode, playing, octave up
latched on track 1: the Mod Menu opens (`menu`); the octave plays on (fires 91 at step 38,
79 + 12) and NO closes the menu onto the stock screen with the tag (`background`); hold T1,
PUNCH FX: the FX screen with OCT+ still inverted (`fx-again`); T2 held with trig 1 pressed
within a step: a one-off pick, no menu (`oneoff`). `punch`'s one-off (`t1-held-out`) now
presses trig 6 during the T1 hold, since a hold alone opens the menu.

The trade-off **[O]**: core decides at ~0.4 s. A one-off pick whose effect comes later than
that opens the menu, and the late trig key then picks a menu entry (core: trig N picks).
A pick over latches alone (T held, no effect pressed, to take a track out of them for a
while) is now the menu. Deciding at the release would need core to open its menu on a
mod's call; core 2.2 has no such call (its menu_open is local).

### 9: stock page keys in FX mode: peek (9c, built 2026-10-08)

Before: TRIG ... LFO in FX mode switched the page behind FX mode's screen (the LED said
AMP, the screen FX); pvpunch takes no ev_enc, so the knobs edited that hidden page.
Proposals were 9a (a page key leaves FX mode), 9b (page keys and knobs ignored), 9c.

Built, 9c: in FX mode a page key (20-25) goes to the firmware and sets `punch_peek`;
punch_draw then draws only the FX tag, so the stock page shows. FX mode keeps the trig
keys, T1-T4, MIDI and YES (effects playable, their LEDs FX mode's). NO steps back: a peek
closes to the FX screen; then panic; then leave. A hold of a T key alone leaves from a
peek too.

Verified (`punchnav`) **[V]**: AMP peeks (`peek`: the stock AMP page, `FX` in its title
bar, trig 9 latched red); knob A shows ATK 32 on the page (`peek-knob`); trig 1 held
under it lights and repeats (`peek-repeat`); NO: the FX screen, OCT+ on (`peek-closed`).
[O] Stock pages that want the trig keys (TRIG's step edits) cannot have them while
peeking; leave FX mode for that.

### Gates for the Mod Menu and the peek

- `make test`, `make release` green. pvpunch `.run` 5115 -> 5342 bytes, `.bss` 502; stack
  punch_hold 8 (leave), the rest as before; the release's RAM 40920 of 131072 (on a newer
  main).
- Goldens: new `punchnav` (pv and punch sets); `punch` re-recorded for its one-off (trig 6
  pressed during the T1 hold): `t1-held-out` shows THIN and OCT+ outlined, and `panic` and
  `left` take the two steps the story gained (the octave on step 56 again, the steps' LEDs).
  Every changed PNG looked at. The punch and pv suites green but `nav`'s `ptn-closes`,
  which differs only with fast_idle: the stock pattern popup's fading header caught at
  another phase (no FX mode in that story; it replays with `DIGIEMU_EXACT=1`, where every
  golden of both sets passes) **[V]**. [O] a wait in nav.keys past the fade (the
  keyscript-waits work).
- Cost, a worst case for the draw (the await work saw 11,850 bytes in one punch_draw call
  on the old names screen with keys pressed back to back while playing): cost-fires.keys
  gains a `mash` segment, FUNC + trig 1-10 tapped 20 ms each with nothing between. The
  legend draws the same 16 cells whatever changed, so its own cost is bounded: mash max
  5986, all 16 inverted 6818, under the 8100 ceiling; punch_tick 218 of 250 **[V]**. A draw
  interrupted by a step fire would count the fire's bytes too (costprobe counts our blocks
  above the entry's stack until it returns) [D: likely the 11,850; not traced].

### Gates for the tweaks

- `make test` green; `make release` green: pvpunch `.run` 4758 -> 5115 bytes, `.bss` 498 ->
  502; the release's RAM 40172 -> 40692 of 131072. Stack: punch_draw 260 -> 280 of 1024,
  punch_tick 16 -> 20 (the new drawing helpers listed in tests/stack.calls as fw).
- Cost (cost-fires): punch_draw 4614 -> 6760 executed bytes with all 16 inverted (4648
  with none: the legend is drawn whole every time), punch_tick 132 -> 206; their ceilings
  raised to 8100 and 250 (tests/cost-fires.ceil, with the reason). The draw runs only when
  the screen word changes: 3 draws in 72 ticks in the `none` segment **[V]**.
- Goldens: `punch`, `punchmask`, `punchrhythm` (pv set) and `punch`, `punchmask` (punch
  set) re-recorded: screens only, every PNG looked at; fires and LEDs unchanged but for the
  split of `beat`'s fires by the new `quant-flash` snap (their sum is the old `beat`) and
  TEMPO (ignored). New snaps `punch/nomask-held`, `punchmask/quant-flash`. Both sets'
  goldens replay with `DIGIEMU_EXACT=1` **[V]**; the punch and pv suites green, punchcheck's
  23 scenarios and abicheck included **[V]**.

## What each gate showed

### make test

`tools/test_punch.py` (the spike's test_pfx.py on punch.c, wired into `make test`): 41
checks, every effect and the combos, quantize, the track mask (empty by default, a track
leaving it drops its effects at its next fire), stop; and a ColdFire cross-compile
(nothing unresolved) **[V]**. The keys' mask ^ held lives in the glue: the goldens check it.

### make release

- `-Wextra -Werror`, ucbug, opsweep: clean. No `.data` in any object of pvbase or pvpunch.
- Stack (tools/stackcheck.py, interrupt budgets 256, the stubs' bytes on top: 24-56):
  pv_step 92, pv_gate 80, pv_cond 32, pv_prob 28, pv_notes 192, pv_vel 28, pv_locks 108;
  pv_leds 60 (1024). Measured by abicheck, stubs included: sread 112, gate 116, notes 216,
  slocks 140, mcond 56, mvel 52; but word 320, mread 276, mgate 288, mprob 288. abicheck
  takes the lowest SP seen in our code while a site is open, so a fire that runs in the
  UI task (a re-arm, 0x40094be2) and is interrupted by the sequencer's fire counts the
  second fire's frames too; main showed the same at the notes site (228, bound 104 + 24).
  [D: the explanation is read, not traced; O]

### make emu (release image)

Rebased twice on a moving main (0.11: -Os, `src/shift64.c`); these are the 0.11 -Os
figures, every gate rerun after the rebase.

- **Goldens**: every existing story unchanged but `page`'s two Mod Menu screens, which now
  list PUNCH FX third (screens only; LEDs and fires the same, compared ignoring TEMPO):
  re-recorded. New: `punch` (the idle face, FUNC + T1, repeat on track 1 only, latched
  octave, T1 held taking it out of play, panic, leave), `punchmask` (MIDI mode, FUNC + T1
  on MIDI track 1, a one-off T4 hold with repeat: track 4 repeats, track 1 straight, beat
  quantize, a pattern change: latch released, A01's mask back, all 16 latched: 13 names and
  "+3"), `punchrhythm` (over EUCL + PTCH TRIG). Every PNG looked at.
- **Model checks**: livecheck x5, freezecheck, srcheck x3 as before **[V]**;
  `tools/punchcheck.py` (the spike's pfxfx.py + pfxreport.py in one tool, against the
  same build with no effect instead of stock): **23 scenarios, every fire of every track
  matches the engine**, synth track 1's events (notes, velocity, our locks), MIDI track
  5's payloads and the note-ons sent, as with no effect outside the window **[V]**.
- **ABI** (tools/abicheck.py; new: each site's SP delta, the caller's stack above both SPs):
  17 sites, 13442 calls, only each site's own registers changed **[V]**. New script
  tests/cost-fires.keys: MIDI note trigs and trig conditions poked in, so every site runs.
- **Cost** (tests/cost-fires.ceil, new; executed bytes per call, max, effects latched on
  tracks 1 and 5): pv_step 682, pv_gate 588, pv_notes 1016, pv_locks 528, pv_vel 176,
  pv_cond 152, pv_prob 128; UI: pv_leds 1794 (the trig keys, T1-T4, MIDI), punch_draw
  4614 (our code; the firmware's draws not counted), punch_key 4824 (FUNC + T packs the 128 patterns' masks; a press
  otherwise ~130), punch_tick 132. With pvpunch idle (cost-s1, its ceilings unchanged):
  pv_gate max ~410 of 1000 (the word filter runs while playing); pv_step ~410 a fire (the
  clock, the length, the quantize bookkeeping) **[D]**.
- `DIGIEMU_EXACT=1`: every golden of the pv and punch sets replays the same **[V]**.
- The suite's checks are `scripts/emu-check.sh`'s (main split them for CI's Dagger steps):
  the `punch` set's build is in emu-build.sh; its goldens, `punch-pos`, `punch-dens`,
  `punch-pitch`, `punch-expr` (punchcheck in four jobs) and, in the pv set, `costfires` are
  named checks there; CI's ALL_SETS has `punch`.
- `dagger call emu --src=. --sets=punch` (CI's Dagger steps, Linux): 7 passed, the
  punch set's goldens and punchcheck as on the Mac **[V]**. From a jj workspace whose `ref`
  and `firmware` are symlinks it failed (the upload ignores `ref/**` but not the link
  `ref` itself, which hides the container's refs); run with them moved aside.
- Sets: `base` (pvbase alone) green, its `plain` the stock recording; `rhythm`, `pitch`
  green; new `punch` (pvbase + pvpunch): `plain` (the stock recording, copied from
  golden-base), `punch`, `punchmask`, and punchcheck's 23 scenarios. Differences between
  the pv and punch sets' goldens are the re-arm fires while stopped that pveuclid and
  pvturing cause (as in golden-base vs golden) and the menu's screen.

### make load

It failed at first, on main too (e9016ff): under loadprobe's cycle clock the firmware
dispatched a detent 88 ms after its feed, past the 80 ms tools/keyscript.py allowed (traced
detent by detent: every one delivered, 4 counts). Main's 6db578b now waits up to 500 ms;
the figures below were taken with a 200 ms wait, the same run (the wait ends at the
dispatch).

Share of the core's cycles on digiemu's cycle model **[D]** (a model, not the device):

| script, segment | pvbase | pvpunch | pveuclid | pvturing | firmware busy |
|---|---|---|---|---|---|
| cost-s1, playing (main e9016ff, -O2, for scale) | 0.03% | - | 0.01% | 0.02% | 62.8% |
| cost-s1, playing | 0.03% | 0.00% | 0.01% | 0.02% | 62.8% |
| cost-s1, peak (prob) | 0.08% (e9016ff 0.07%) | 0.00% | 0.06% | 0.28% | 65.8% |
| cost-fires, six effects latched (tracks 1, 5) | 0.03% | 0.01% | 0.01% | 0.02% | 62.7% |
| cost-fires, all 16 latched (FX screen drawing) | 0.03% | 0.01% | 0.01% | 0.02% | 62.1% |

## Open

- [O] Hardware: the feel of the quantize, the blink, the screen on the OLED, the CPU share
  on a unit.
- [O] A one-off pick whose effect comes after core's hold time opens the Mod Menu (8).
- [O] A settings section (repeat length, gate pattern, thin/thicken %, harmonize interval,
  the dub/FM slots and values): none, as the spike; YES only steps quantize. PV's call.
- [O] FX mode keeps MIDI and T1-T4 from the firmware: the active track cannot change in FX
  mode (a peek included). Taken: FX mode first; leave it to change track.
- [O] MIDI tracks: CC locks (dub throw, FM shock) and which CC slot a lock parameter is.
- [O] A repeat over a loop wrap reads the new loop's steps (above).
- [O] The fire also runs from the UI task (a re-arm, 0x40094be2): while playing, an edit's
  re-arm counts as a fire for the engine's quantize and ramp counters only when it is a
  new step (the same step built again does not advance anything); not exercised.
- [O] Save and reload of the 'PVPU' block: not exercised (core 2.2's project data, verified
  for the other blocks: core22.md).
- [O] Digitakt: the same fire shape [D in the spike]; not built.
