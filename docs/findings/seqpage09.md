# leuclid 0.9: SPLT/BOOL, TRK source, hits and pulses, PTCH OFF/TRIG/REPL, keys and LEDs, VIEW, the arp (DN OS 1.44)

Status: built and checked in digiemu (c1b5735) on OS 1.44 (core-dn1 2.2).
Tags as in [seqpage08.md](seqpage08.md). Evidence PNGs in [seqpage09/](seqpage09/).

PV's feedback on 0.8 (and on 0.9 drafts), and what changed:

| feedback | 0.9 |
|---|---|
| KEYBOARD, PAGE, GLOBAL need NO first | The page keeps only its keys: TRIG..LFO, NO and the encoders. PLAY/STOP/REC, FUNC, **PAGE** and T1-T4 go to the firmware with the page open: PAGE moves the sequencer's trig page, so in grid recording the trig LEDs show the other steps. Any other key, or any key with FUNC held, closes the page and goes to the firmware. |
| Section key LEDs don't follow the page | While the page is open the open section's key is lit red (stock's colour) and the other five section keys are off. A site in the key-LED frame, see below. |
| ON and TRIG as one control; track trigs as a source | **ON** is named **EUCL** and drawn as stock's switch (17 x 9, read from a stock screen: the knob left when off; on, the knob right and a bar filling the pill left of it); after a turn its name shows ON/OFF for about a second ([off](seqpage09/switch-off.png), [just turned on](seqpage09/switch-on-just-turned.png), [on](seqpage09/switch-on.png), [just turned off](seqpage09/switch-off-just-turned.png); `tests/switch09.keys`, release). **TRIG combine is gone from the page**: in the BOOL modes a part's **SRC** is EUC, SR or **TRK** (the track's stored note trigs), so the logic chain mixes generated and stored trigs (OR/AND/XOR and more). SPLT modes play the generated pattern only. |
| MODE names | EUCLID E **MODE**: `SPLT1`-`SPLT4` = the first n parts one after another (SPLT4 the default; SPLT1 from 0.12, after the UX review: in SPLT4 a DENS detent moved four pulses, tests/splt4.keys keeps the checks below on SPLT4), `BOOL1`-`BOOL4` = parts 1..n chained by their logic, part n heard. Replaces MODE, LSTN and each part's EN. FLTR steps through the active parts only (`PART 1/2`). |
| Count pulses | Main **DENS** shows the hits in a loop with the values now (the next loop's, so a turn mid-loop shows at once; `16/64`); a part's **DENS** shows its pulses over its own length (`8/32`), `-` when its source is not EUC (CLU too). The knobs keep their fine steps (PV: careful with detents). In SPLT the parts round alike, so equal parts move the total in jumps of n; a part's DENS offset makes them uneven. |
| P-locks: a better way than AMP 3/3 | **Dropped for now** (PV): the AMP 3/3 page, the three parameter slots and plock.c are gone; the engine's offsets and locks stay unused ([plocks.md](plocks.md)). |
| PTCH | **OFF** (default; generated trigs play the track's NOTE), **TRIG** (generated trigs play the register's note, stored trigs their own), **REPL** (every trig that fires plays the register's note, stored ones too; a stored trig keeps its locks, a chord becomes one note). |
| A visual of the bits shifting | **SHIFT REG**: the register's bits in a strip (newest left), at the step playing. **VIEW** (LFO): step and note, LEN/PROB, the bits, the loop's generated trigs, a playhead. Redrawn per step only while one of these is open. |
| Generated trigs in another colour | In grid recording a step that fires with no stored note trig is **blue** (palette 14); a stored trig that fires stays red, one the sequencer silences half red; the playhead stays white. |
| Does it work with the arp? | **Yes**, as with stored trigs: a generated trig's note joins the arp's held notes for the trig's length, and PTCH's notes go with it (see below). Found on the way: generated trigs carried 7 bogus chord notes (fixed). |
| CLU: a graphic, named CLUS; drop track ROT; a better pattern view | **CLUS** draws a slider (25 x 9): end bars (start-cluster left, end-cluster right) taller than the middle tick (Euclid), the knob at the value; a part's shows the clustering it plays (main + offset). **Track ROT is gone from the page**: each part keeps its ROT, SPLT1 for one over the whole loop. A saved track ROT loads into every part's ROT, then 0 (same pattern: `parts_pattern` adds the two; `check_lepd`). EUCLID's E-H is now the **pattern** with the playhead: SPLT the loop with the parts' bounds as ticks and their numbers ([SPLT4](seqpage09/view-splt4.png), [SPLT2](seqpage09/view-splt2.png), [SPLT1](seqpage09/view-splt1.png), [SPLT3 playing](seqpage09/view-splt3-play.png)); BOOL a row per part, 1 at the top, the last heard ([BOOL4](seqpage09/view-bool4.png), [playing](seqpage09/view-bool4-play1.png)). CLUS [left of Euclid](seqpage09/view-clus-start.png), [back](seqpage09/view-clus-end.png), [a part's](seqpage09/view-part-clus.png) (`tests/euclid-view09.keys`, release; the emulator's dead zone keeps turns small). Rows: `live_part_rows` (each part after its logic, mixed as `live_display_mask`), checked against `parts_ref.py` (`test_parts.py`) and the next loop (`test_live.py`). |
| Quantizer root from keyboard or NOTE? | **SCAL KBD: the keyboard's ROOT, a chromatic keyboard too.** SCAL 0-7 (our scales): the NOTE. Octave always the NOTE's; FIFT on top. |

The split is page-level: it writes the engine's existing MODE, LISTEN and
EN fields (`split_set`), so the save fields are unchanged.

TRK: `le_tick` reads each synth track's step words (bit 0, note trig) over
its length every UI tick and hands the mask to the engine
(`live_set_stored`), which rebuilds only on a change and only when a TRK part
plays (BOOL); a trig recorded while playing is heard from the next UI tick.
`parts_pattern` takes the mask beside the register's (`PARTS_SRC_TRK`).
The engine keeps LP_TRIG (always REPL now): 0.7/0.8 saves with OR/AND/XOR
load as REPL (lepd.c skips field 55, both ways).

Counts: `live_hits` (popcount of one loop built as the gate's, no locks, the
register as of the loop's start) and `live_part_counts` (`parts_counts`:
each part's length and Euclid pulses), computed only when the page draws.

Project data stays **version 2**: 0.8 and 0.9 load each other's projects
(0.8 clamps PTCH REPL to TRIG and SRC TRK to SR).

## The live register (Turing-style)

PV: turning PROB redrew the register's past ("the display shifts a lot,
even before the ticks"). Cause: the engine kept pv.wtf's model, the
register as of each loop's start, and rebuilt a loop from there on any
change, so a PROB turn replayed the steps already played with the new
value (the strip and the next loop's start jumped). pv.wtf does that
because its rhythm is computed as whole patterns (`Rhythm.compute`;
`getSrPattern` samples the register into an array), while its scheduler
ticks the register per step for pitch: two views of one register, equal
only while it is locked (PROB 256).

0.9 drops that for the mod (PV: "fine for the mod to diverge"), as a
Turing Machine works:

- One live register per track (`sr_now`, `pc_now`, at step `now`). It
  ticks once per track step as the step plays (`run_step`: the anchor at
  step 0, a tick at the PROB in effect, the contour).
- A part with source SR plays the register's bit at a **tap** at that
  step; the part's rotation picks the tap (rotation mod LEN) instead of
  shifting a pattern. Rhythm and melody read the same tick. Invert, logic
  and forced steps work step by step as before.
- Every change applies from the next step: before applying one, the engine
  catches up with the gate (`catch_up`: the steps played, with the old
  values), then builds the rest of the loop from the live register and the
  next loop after it (`rebuild`); the steps played keep their bits and
  notes. A wrap needs no state of its own. A PROB turn, a pitch knob, a
  stored trig recorded: all alike.
- Gone: the loop-start and next-loop copies, `tick_index`'s role, and the
  short-lived PROB history.
- Parity with pv.wtf: Euclid and TRK parts unchanged (the 1500 pv.wtf
  vectors still pass in parts_ref.py, and in C all but the 66 with a
  boolean SR part); SR parts follow the mod's rule. With PROB 256 a locked
  register still cycles as before, but the tap now reads it live.

Emulator (`DNOS=1.44`, fresh fwchecks of the release, pitch-test and SR-test builds; each work folder's .syx = the build):

| check | result |
|---|---|
| SR rhythm, PROB 128 (`tests/live-euclid-sr.keys`, `tools/srcheck.py`, SR test build) | **4 loops MATCH** the live model (the last cut by STOP; the step prepared at STOP is no longer counted as a loop) |
| melody (`tests/pitch08.keys`, `srcheck.py --pitch`) | **186 of 186** generated notes; srcheck now runs the model step by step through every step the gate reads, with the quantizer held then, catching up by position as the engine does (a step read twice, or not seen, ticks once) |
| PTCH REPL (`tests/pitch-repl09.keys`, `srcheck.py --repl`) | **58 of 58**, 10 on stored-trig steps |
| fires (`tests/lock09.keys`, `livecheck.py`, release) | **325 steps, 0 differ** (livecheck leaves SR parts to srcheck: a live register's state is not in the settings) |
| DENS turned up mid-loop, SPLT4 (`tests/dens09.keys`, release; PV: "the rest of the increase took place after, and made a jump") | The fires follow at once (livecheck: 65 steps, 0 differ, none at a change); the readout did not: it counted the loop playing, whose steps played keep the old density. It now counts the **next loop** (all of it built with the values now): [24/64](seqpage09/dens-up4.png) (DENS 96), [40/64](seqpage09/dens-up12.png) (152), [56/64](seqpage09/dens-up20.png) (216) right after each turn, and [the same](seqpage09/dens-next-loop.png) a loop later (4 parts of 16: 6, 10, 14 pulses each) |
| Encoder pushes (`tests/encpush09.keys`, ledsnap, release) | The page owns them (0.9 drafts let a push close the page): [A pushed](seqpage09/enc-pushed-a.png), the page stays; DENS one detent [16 -> 20/64](seqpage09/enc-dens-plus1.png) (+8/256), **pushed** one detent [20 -> 28/64](seqpage09/enc-dens-plus1-fast.png) (+32/256: 4x). |
| PROB held: KILL (same run) | While SHIFT REG's C is held, each tick writes 0 at the head (`live_set_write`, a Turing Machine's write switch; from the next step, as any change; not saved; let go, or the page closed, ends it): [KILL](seqpage09/enc-kill-start.png), 0s entering at the left, [after 2.5 s](seqpage09/enc-kill-held.png) the 16-bit register empty; [let go](seqpage09/enc-kill-after.png): PROB again, and at 256 the register keeps the 0s it took (lower PROB to bring bits back) |
| A change shows on every step (same run, grid recording, playing) | The trig LEDs and VIEW show `live_display_mask`: steps played as the next loop has them, steps to come as the gate will play them; DENS -32 mid-loop: [every key at once](seqpage09/enc-rec-turned.png) shows the new E(5,16) |
| PROB turned while playing (`tests/prob09.keys`, release) | the strip [before](seqpage09/prob-before.png) the turn (PROB 256) and [right after](seqpage09/prob-after.png) it (200, same step) are identical; [later](seqpage09/prob-later.png) the register has moved on |

Host: `tools/live_ref.py` has the same rules (`run_step`, `run`,
`loop_pattern` from per-step bits); `tools/test_live.py` runs 1500
scenarios step by step against it with knob turns, PROB turns and stored
trigs recorded mid-loop, and UI ticks skipped as on the unit (several steps
between ticks). Three mutations each fail it: no catch-up before a change,
SR taps ignoring the rotation, and a rebuild that replays the loop.

## The arpeggiator

The arp builds no note events of its own: at each of its steps it rewrites
the note of the track's voice event (`0x4009e846`; `0x4009e780` on a new
cycle) from the notes held [V: `tools/arpprobe.py`, a write watch on the
note byte of every event track 1 fired]. With the sequencer ON and the arp
on (CYCL, `tests/arp09.keys`, release; [arp page](seqpage09/arp-page.png)),
a generated trig's note is played by the arp exactly like a stored trig's:
with PTCH OFF the arp cycles the track's NOTE (60) with the stored trigs'
86/87/91 held at the time; with PTCH TRIG the register's notes (71, 77, ...)
join the cycle. The arp's notes are only those of fired trigs.

**The chord bytes.** A step's notes (track_t + 0x1c0 + 8 * step) are the
note, then 7 chord bytes: **0 = none** (stock: `56 00 00 ...` on a trig,
`ff 00 00 ...` on an empty step) [V: read from RAM, factory pattern]. Since
0.6 the glue (`le_notes_for`) filled them with -1 (0xff), which the event
read as note - 1: every generated trig carried 7 extra notes a semitone
below (event `60 59 59 ...`), and the arp played them (a 59 after a 60)
[V: arpprobe before the fix]. 0.9 writes 0, as stock: the event is `60`
alone and the arp plays only 60 [V: arpprobe after the fix]. Whether the
voices also sounded the extra notes before is [O] (no audio A/B); the arp
proves the firmware took them as notes.

## Generated trigs in blue

`le_led_trig` (the grid's per-key trig test, live-leds.md) sets a step that
fires with no stored note trig to blue (palette 14, (0,0,31)) before stock
paints it (the first setter wins; the playhead is set before the keys, so it
stays white) [V: `tests/live-leds08.keys`, ledsnap: E(5,16) shows
`#...B.+B ..B..B..`: stored-and-fired red, generated blue, silenced half
red; T4 (not gated) stock; playing, the playhead white
([rec](seqpage09/leds-blue-rec.png), [play](seqpage09/leds-blue-play.png))].

## The section-key LEDs

The key-LED frame (1.43 and 1.44 at 0x40018322; [live-leds.md](live-leds.md))
gets the LedManager, clears every LED's claim (`0x40016f10`), lets the
visible views set their LEDs (**`jsr 0x400e5f96` at 0x40018332**; 1.43
`jsr 0x400e5d22` at the same address) and flushes; the first setter of an
LED wins. Site `le_view_leds` (le.s) over that jsr: with the page open,
`seqp_leds` sets the six section keys first, then the stock call runs as a
tail jump [V: stock 1.43 and 1.44 code read from digiemu memory; lint clean
with core 2.2; the LEDs below].

LED ids: `DN_LED_SET` takes the LED stream's id **+ 1**: TRIG..LFO are
20..25 for `DN_LED_SET`, 19..24 in digiemu's devices/digitone.toml and
ledsnap [V: a first build with 19..24 lit the key left of the section's,
on PV's unit and in ledsnap alike; 20..25 lights the right key]. Stock
lights its page's key red (palette 3) [V: ledsnap on stock 1.44].

## Checked

| check | result |
|---|---|
| host (`make test`) | all pass: parts with all three sources and `parts_counts` vs the model (6000 random), 1500 live-engine scenarios (TRK parts, stored trigs changed while playing, the counts, PTCH TRIG/REPL, the root rule), `check_trk` (BOOL1 TRK plays the mask, a change rebuilds, SPLT ignores it), `check_lepd` |
| fwcheck (`tests/smoke-dn1.keys`): release, test, pitch test | boot pass; run: only stock's documented 0x12a read (as 0.8); each work folder's .syx = the build |
| page (`tests/seqpage09.keys`, `tools/runkeys.py`, release) | [ON switch off](seqpage09/euclid.png) / [on](seqpage09/euclid-on.png), DENS `16/64`, MODE `SPLT4`; [SPLT2](seqpage09/split2.png): FLTR [1/2](seqpage09/split2-part1.png) > [2/2](seqpage09/split2-part2.png) (DENS `8/32`); [BOOL2](seqpage09/split-bool2.png), [part 2](seqpage09/bool2-part.png), [SRC TRK](seqpage09/bool2-part-trk.png) (DENS, CLU `-`), [BOOL4](seqpage09/split-bool4.png), [back to SPLT4](seqpage09/split4-back.png); [QUANTIZER](seqpage09/quantizer.png); [SHIFT REG](seqpage09/shiftreg-play1.png) and VIEW playing [1](seqpage09/view-play1.png) [2](seqpage09/view-play2.png); a single press of [KEYBOARD](seqpage09/keyboard-pass.png), [GLOBAL](seqpage09/global-pass.png) opens the stock view |
| section LEDs (`tests/seqpage09.keys`, `tools/ledsnap.py`, release) | every snap with the page open lights exactly its section's key ([shift reg](seqpage09/leds-shiftreg-play1.png), [view](seqpage09/leds-view-play1.png), [part](seqpage09/leds-page-part1.png)); closed: stock's |
| PAGE in grid recording (`tests/page-rec09.keys`, ledsnap, test build) | with the page open, PAGE moves the page LEDs 1 > 2 > 3 > 1 and the trig keys show that page's steps ([1](seqpage09/rec-open-page1.png) [2](seqpage09/rec-open-page2.png) [3](seqpage09/rec-open-page3.png)). Trig key 1 on page 3 blinks off 100 ms every 800 ms: stock does that with our page closed too (`--watch 50`) |
| fires (`tests/lock09.keys`, `tools/livecheck.py`, release) | **325 evaluated steps, 0 differ**: SPLT4 (1 5 9 ... 61), part 2 DENS +32, [BOOL1](seqpage09/page-bool1.png), and BOOL1 with [part 1 SRC TRK](seqpage09/page-trk.png): **fires 17 29 33 39 49 57 61 1, the factory track's own trigs** (livecheck now models the engine's stored-trig mask, read from RAM) |
| PTCH TRIG (`tests/pitch08.keys`, `tools/srcheck.py --pitch`, pitch test build) | 8 loops MATCH; **182 of 182** generated notes = the model. (A run of an earlier 0.9 build missed 1 of 182 at the FIFT turn: a knob writes the setting at once and the notes are rebuilt at the next UI tick, so a note in between can play the old pitch.) |
| PTCH REPL (`tests/pitch-repl09.keys`, `tools/srcheck.py --repl`, pitch test build) | REPL set before PLAY ([page](seqpage09/page-repl.png)): **54 of 54** notes = the model, **10 of them on stored-trig steps** |

Builds: the fires, pitch and section-LED runs are of the build before the
switch's redraw, the blue trigs and the chord-byte fix (drawing,
LED colour and chord bytes only; the gate and the notes' first byte are the
same); the arp run is of the final build.

**Encoders on stock pages** (a correction): they work, but the firmware's
encoder dead zone (digiemu docs/FINDINGS.md, "The encoder dead zone") eats
slow and small turns: `turn A +3 500` did nothing on the TRIG page's NOTE,
`turn A +12 100` moved it 60 -> 65, and the arp's MODE needed two fast +16
turns [V: stock 1.44]. pitch08's slow NOTE turn therefore did nothing in
these runs; NOTE's rule is covered by the host tests and 0.8's run.

[O] Not rerun for 0.9: trigcheck (TRIG combine left the page), dnfires,
seqpage-tracks; the c20 fallback (`out/core-2.0a-os1.44.elemod` is not in
this checkout). The LED site's 1.43 port is read from the stock 1.43 image,
not run.

[O] Not run on a real Digitone (beyond PV's report of the LED offset).

## Size

leuclid 0.9 (1.44): .run 36709, .bss 7076 bytes, 5 sites (0.8: 33016,
6660, 4); with core 2.2: RAM 47148 of 131072. sha256:
`leuclid-0.9-os1.44.elemod`
`1c8699fe2e5e6f63828a61ad8dcc34183100da01b61c130c02af31ce05862ebb`,
`dn144-live-euclid.syx`
`b5bc685c9f68d1b7952520a86c092693df75210605798be0648c944c2a3ffb88`.

## Emulator crash and CLUS lag (BOOL4 + PLAY)

PV: digiemu 0.3.0 (the app) died with SIGILL after BOOL4 and PLAY, and
turning CLUS was laggy. Both from the 0.9 pattern-view build; fixed.

- **Crash [V]** (`tests/bool4-play09.keys`, release; our runner died too,
  exit 132). A block trace in a crash-proof ring (mmap) ended in
  `live_part_rows`. First taken for `mvz.w %a0,%d1` in that block (a
  rewrite without it got past that run), **wrong**: see "Emulator crash,
  the real cause" below.
- **Lag [V]**: per-call cost in executed code bytes (hooked `live_tick`,
  `seqp_draw`) during six CLUS detents in BOOL4: a UI tick up to **79 MB**
  (~25M instructions). Flat profile: `gen_interp` (the clustering morph)
  rebuilt every hit's position (64-bit bit tests over n) for every single
  move: O(passes x hits x n). It now keeps the sorted hits as they move (a
  step to a free neighbour keeps the order; across the end it rotates):
  same result on all 551,008 morph inputs (n 1-64, every k, CLUS 0-256,
  against the old code), worst tick **5.3 MB**. The BOOL rows came from a
  second pass over the parts; now from the mask's own pass
  (`parts_rows` returns the pattern and fills the rows): worst tick
  **2.7 MB**, ~30x below the first build; a frame's draw is ~0.9 MB.
  livecheck `lock09`: 325 steps, 0 differ. `view-bool4*.png` re-shot (part 4
  ANDs the live register: its row depends on the moment).

## CLUS: the end side mirrors the start side

PV: "feels like it clusters much more in one direction". **[V]** The ends
are pv.wtf's anti-Euclidean rhythms, computed, not tables
(`gen_anti_start`: a hit on step 1, half the rest packed right after it,
the others spread evenly; `gen_anti_end`: that mirrored around step 1),
and they mirror each other. The way between did not: pv.wtf interpolates
start cluster -> Euclid below 128 but Euclid -> end cluster above, and
interpolation moves the farthest hits first, so below 128 a tight run forms
early (E(16,64) at CLUS 96: 5 hits in a row) while above 128 gaps mostly
stretch and a run appears only near 256. The mod now runs both sides from
their cluster towards Euclid (`gen_morph`; CLUS 0, 128, 256 and everything
below 128 unchanged): CLUS 160 is close to CLUS 96 mirrored (a 5-hit run at
steps 46-50 vs 17-21; not exact, a Euclid pattern is not mirror-symmetric).
Tests: `gen_ref.morph` (the mod's) = `pv_morph` for c <= 128 and 256;
pv.wtf's vectors check `pv_morph`; `test_parts.py` leaves pv.wtf part
vectors with a clustering above Euclid (930) to `parts_ref.py`; C pv.wtf's
end side alone fails 12261 `test_gen` checks. Emulator (`tests/clus09.keys`,
livecheck, release): CLUS 144-224 while playing, 66 steps, 0 differ.

## The pattern under the knobs; E-H on EUCLID

PV: no section tabs at the bottom; the pattern moved down into that room
(y 0..13: playhead at the bottom, SPLT bars 10 px; bounds as ticks, no
part numbers), so it fits under the PART pages' second row too. There only
the page's part draws its baseline (the floor of its 0 steps; SPLT its
segment, BOOL its row; an inverted band read badly, PV). EUCLID's E-H turn
part 1-4's DENS offset, with FUNC held their CLUS offset (a part in play
with a Euclid source; no text: the pattern shows it); a tap (a push with no
turn) sets it back to 0, with FUNC the CLUS; a tap on C sets CLUS to 128
(Euclid). **[V]** `tests/partsview09.keys` (livecheck, release): E four
detents, part 1 DENS 0 -> 32 ([EUCLID](seqpage09/parts-e-dens.png)); FUNC
+ F, part 2 clusters to the start ([f-clus](seqpage09/parts-f-clus.png),
[part 2 playing](seqpage09/parts-part2-play.png)); [part 1](seqpage09/parts-part1.png),
[a BOOL row](seqpage09/parts-bool-part2.png); tap E: part 1 DENS 32 -> 0
([e-reset](seqpage09/parts-e-reset.png)), FUNC + tap F: part 2 CLUS -32 -> 0
([f-reset](seqpage09/parts-f-reset.png)); a tap on C (CLUS): 120 -> 128,
Euclid ([clus-reset](seqpage09/parts-clus-reset.png)); 0 differ.

## Freeze: FUNC + EUCL off

PV: the DN2 freezes the Euclidean pattern into normal trigs with FUNC held
while Euclidean mode is turned off. **[V]** Hold FUNC and turn EUCL off:
the page asks [FREEZE TO TRIGS? YES / NO](seqpage09/freeze-prompt.png); NO,
any other key, a turn, another track or section cancels. YES (`le_freeze`):
the loop as the page and LEDs show it (`live_snapshot`: the steps played as
the next loop has them, the rest as this one, and the note of each) goes
into the track's trigs: `setTrig` on each step that fires and has none,
`clearTrig` (locks too) on a note trig that does not fire (lock trigs
stay), as the DN2 removes the trigs placed before. PTCH TRIG: a new trig
gets the note it played; REPL: every trig does (no chord, as it played);
OFF: the track's NOTE (the step's default). Then
[EUCL off](seqpage09/freeze-frozen.png). Through the firmware's own
`setTrig`/`clearTrig` (they notify the grid and LEDs); the `Track` object
from [V] fields only and checked to own the track's data, or nothing is
written (the switch shows ERROR). No undo; stock's pattern reload
(FUNC + NO) should bring back the saved pattern [O, not tried].

- Host: `live_snapshot` against the model at a random step of every loop
  (`test_live.py`; swapped buffers fail).
- Emulator (`tests/freeze09.keys`, `tools/freezecheck.py --track 1`,
  release): track 1, 64 steps, DENS up, PTCH TRIG, playing; FUNC + A down,
  YES. The step words after = the frozen loop (`0x4949494949494949`, 24
  trigs; the factory's own trigs on 6 and 16, silent under SPLT4, are
  gone), and a whole loop after the freeze (EUCL off, stored trigs) fires
  the same 24 steps with the same 24 notes as the last generated loop.

## Emulator crash, the real cause (an Unicorn JIT bug)

**[V]** The freeze build crashed again (SIGILL, deterministic, ~11.5 s into
`tests/freeze09.keys`, before any freeze), in `live_display_mask.part.0`.
A block-execution counter showed the crashing block runs for the **first
time** there: it is the branch of `((gen_mask)1 << (now + 1)) - 1` for
now >= 31, reached when a 64-step track passes step 32. Run alone in
Unicorn, its instructions crash it; the minimal sequence (leave-one-out) is

    suba.l %a1,%a1; move.l %a1,%d5; clr.l %d6; subq.l #1,%d5; subx.l %d6,%d4

a `subx` whose borrow comes from a `subq` on a register Unicorn knows is
constant in the block: gcc's code for `(u64)1 << n) - 1` with a known-zero
low word. **Stock Unicorn 2.1.4 (pip) crashes the same way** on this Mac,
so it is Unicorn/QEMU's ARM64 backend, not digiemu's patches, and not our
logic: legal ColdFire, fine on the hardware. `mvz.w %a0,%d1` alone runs
fine: the first fix only moved the code out of the way.

- Every such mask now comes from `gen_low(n)` (gen.h, 32-bit halves): the
  old `full()` in gen.c / parts.c and four in live.c. Five of the six
  crashing blocks were already in the build before the pattern view
  (`gen_euclid`, `gen_anti_start`, `gen_dn2`, `loop_mask`,
  `live_part_rows`): reached only on rarer paths, so latent.
- `tools/ucbug.py` finds candidates in the objects (a constant register,
  a subq/sub on it, then subx/addx in one straight-line run) and runs each
  run in Unicorn in a child process: only real crashes are reported (6 in
  the crashing build, 5 in the one before it, 0 now). `scripts/build-mod.sh`
  runs it and refuses a build that has one (in place of the `mvz` check).
- Also found on the way: gcc 16 (devenv) lays `struct live_track` out as
  0x280 bytes, `stored` at 0x274 (the tools had gcc 12's 0x27e / 0x272);
  the mod exports `le_layout` and livecheck / freezecheck read it.

## Reproduce

```bash
python3 scripts/mk-test-mods.py
for m in live-euclid live-euclid-test live-euclid-pitchtest; do TARGET=dn1 scripts/build-mod.sh $m; done
D=$PWD; (cd ref/digiemumac && .venv/bin/python -m emu.fwcheck $D/out/dn144-live-euclid.syx \
   --out $D/out/check-p09r --script $D/tests/smoke-dn1.keys --no-timing)      # likewise -test (p09t), -pitchtest (p09p)
export DNOS=1.44; PY=ref/digiemumac/.venv/bin/python
R=$D/$(echo out/check-p09r/work/build/dn1-*) T=$D/$(echo out/check-p09t/work/build/dn1-*) P=$D/$(echo out/check-p09p/work/build/dn1-*)
$PY tools/runkeys.py $R out/p09c/seqpage tests/seqpage09.keys
$PY tools/runkeys.py $R out/p10c/view tests/euclid-view09.keys
$PY tools/runkeys.py $R out/p10c/bool4 tests/bool4-play09.keys
$PY tools/livecheck.py $R tests/clus09.keys 1 --png out/p10c/clus
$PY tools/freezecheck.py $R tests/freeze09.keys --track 1
$PY tools/livecheck.py $R tests/partsview09.keys 1
$PY tools/ledsnap.py $R tests/seqpage09.keys out/p09c/seqpage-leds
$PY tools/livecheck.py $R tests/lock09.keys 1 --png out/p09c/lock
$PY tools/ledsnap.py $T tests/page-rec09.keys out/p09c/pagerec
$PY tools/srcheck.py $P tests/pitch08.keys --pitch --png out/p09c/pitch
$PY tools/srcheck.py $P tests/pitch-repl09.keys --repl --png out/p09c/repl
$PY tools/arpprobe.py $R tests/arp09.keys 1 --png out/p09c/arp
$PY tools/ledsnap.py $T tests/live-leds08.keys out/p09c/blue-leds
```
