# TRIG combine: the generated pattern and the stored trigs (leuclid 0.7, DN OS 1.44)

Status: built and verified in digiemu 0.3.0 on OS 1.44. Tags: [V] verified
twice (two independent checks), [D] read once, [O] open. Evidence PNGs (only
emulator screens) in [trig-combine/](trig-combine/).

PV's decision: a per-track **TRIG** setting for how the generated pattern
meets the track's stored note trigs (step word bit 0):

| TRIG | a step fires when | |
|---|---|---|
| **REPL** (0, default) | the generator hits | 0.6 and before |
| **OR** (1) | a stored trig, or the generator hits | |
| **AND** (2) | a stored trig that the generator also hits | |
| **XOR** (3) | exactly one of them | |

![or](trig-combine/page-or.png) ![leds or](trig-combine/rec-or.png)

## 1. Where it applies

- **The gate's last stage** (`src/live.c` `live_combine`, called by
  `live_gate`): after the part model (parts, logic, LISTEN), the kit offsets
  and the per-step locks, all of which only build the generated mask in
  `live_tick`. The gate takes one more argument, the step word as the
  firmware read it at that moment (`le.s` `apply` pushes it), so a trig
  recorded while playing counts from its next read: nothing is cached [V:
  host test with stored trigs changing mid-loop; emulator, section 3].
- **The register does not depend on TRIG**: it still ticks once per track
  step in `build`, and the masks and notes are the same for all four modes
  [V: `check_trig`, 60 evolving-register configurations x 6 loops, masks
  and notes compared across modes; the emulator runs below fire the model's
  generated pattern under each mode].
- **Pitch**: unchanged code (`le_notes_for`): a fired step with a stored note
  trig keeps its own notes and p-locks; a step that fires only because the
  generator hits plays the register's note (PTCH on) or the track's default
  note. So in OR and XOR, stored steps play as recorded and generated-only
  steps play the melody [V: section 3, the notes column].
- **LEDs** (`le_led_trig`, grid view): the key is red where the step fires
  (`live_combine` of the current loop's generated bit and the stored trig),
  so in OR the stored trigs show as fired; a stored note trig that stays
  silent is half red, as in 0.6; lock trigs as before [V: section 3].
- Clamped to 0..3; not a lock target (it is no part-model field).

## 2. Engine, page, save format

- `LP_TRIG` (`src/live.h`), `enum live_trig`, `int live_combine(t, gen,
  stored)`; `live_gate(t, step, first, stored)`.
- **Field numbering kept** (live.h): fields 0..22 are 0.6's live_params,
  23 + part*8 + LPP_* the parts (`LIVE_FIELD_PARTS` = 23, no longer
  `LP_COUNT`), and **LP_TRIG is field 55** (`LIVE_FIELD_TRIG`), after the
  parts. Lock targets and the project data use this numbering.
- **Project data stays version 1** (`lepd.c`): 0.7 only adds entries with
  field 55 (6-bit field, still < 64). A 0.6 save loads in 0.7 with TRIG
  REPL and its part fields where 0.6 put them; 0.6 reading a 0.7 save skips
  the TRIG entry (its loader takes fields < 55) [V: host test `check_lepd`
  on lepd.c itself: TRIG round-trips through pack + load; a hand-built 0.6
  block loads DENS, a part density and a part SRC as meant, TRIG 0; the
  only entry >= 55 in a 0.7 block is the TRIG one] [O: not loaded in the
  emulator from a real 0.6 save].
- **Page**: the EUCLID section's eight knobs are all taken (PL1 RO1 PL2 RO2
  / OP TRO LEN ON), so TRIG went to the only free knob beside an ON: **GLOBAL
  (SYN1) H**, right of GLOBAL's ON (G), which was "-". Shown as text, REPL /
  OR / AND / XOR (a 4-entry table and a `%s`; the value box is the same
  4-character box). Nothing else on the page moved.
- `struct live_track` grew by one int (0x284 bytes; `tools/plockprobe.py`'s
  offsets updated).

## 3. Verified on 1.44 (digiemu 0.3.0)

| check | result |
|---|---|
| release `dn144-live-euclid.syx` fwcheck | **settled 1400M** (0.6: 1350M, stock 1400M); run: only stock's 0x12a read |
| test build fwcheck | settled 1500M (0.6: 1500M); run: only 0x12a |
| pitch test build fwcheck | settled 1350M; run: only 0x12a |
| all four modes on the factory pattern's track 1 (`tests/trig-combine.keys`, `tools/trigcheck.py`; test build: E(5,16), LEN 16 over 64 steps; stored note trigs 1 7 17 29 33 39 49 57 61) | **every one of 395 evaluated steps of track 1 fires as `combine(mode, model bit, stored bit)`**, the mode read from the engine at each step; **120 of 120 fired notes** as expected (stored: its own note, generated-only: the track's default note). REPL fires 5 8 11 14 17 ...; OR adds 1 7 29 39 49 57 61 (17 and 33 are both); AND fires 17 33 49 1 only; XOR 3 5 7 8 11 14 21 24 27 29 30 37 39 ... (1 17 33 49 silent) |
| live recording in OR | RECORD, trig key 3 while playing, RECORD off: step 3's stored trig appears and fires from its next pass (`or-rec` segment), no rebuild needed |
| pitch + OR (`tests/trig-pitch.keys`, `trigcheck.py --preset 3`, pitch test build) | every one of 143 evaluated steps as the model (the register's evolving pattern per loop, OR'd with the stored trigs); **72 of 72 fired notes**: stored steps their own note, generated-only steps the register's note |
| REPL = 0.6 (`tests/live-euclid-v06.keys`, `tools/dnfires.py`) | **the same steps on every track in every segment as 0.6's run** (`out/p06/v06-fires.txt`): E(5,16) 5 8 11 14 17 ..., DENS +2 -> E(6,16); fire times within 4 ms |
| `srcheck --pitch` (REPL) | identical output to 0.6's (`out/p06/srcheck-pitch.txt`): every loop matches, 78 of 78 notes |
| LEDs (`tests/trig-leds.keys`, `tools/ledsnap.py`; stopped, grid recording, page 1) | REPL `#...#.+# ..#..#..`, **OR `#...#.## ..#..#..`**, AND `#.....+. ........`, XOR `+...#.## ..#..#..`, REPL again = the first: each the expected row ([repl](trig-combine/rec-repl.png), [or](trig-combine/rec-or.png), [and](trig-combine/rec-and.png), [xor](trig-combine/rec-xor.png)) |
| page | GLOBAL shows `TRIG` / `REPL`, `OR`, `AND`, `XOR` ([or](trig-combine/page-or.png), [xor](trig-combine/page-xor.png)) |
| host (`make test`) | `tools/test_live.py`: 1500 scenarios with a random stored pattern (bit 0 plus noise in the other bits), live-recorded flips mid-loop, random TRIG (also turned mid-loop), locks, offsets, LISTEN; plus `check_trig` and `check_lepd`; seeds 2, 3, 5, 7, 11, 13 all pass; a mutant (OR = REPL) fails |

One run note: in the first LED run, digiemu dropped one encoder turn (the
page counter `e` did not move; [D] the emulator's input, as the same turn in
`trig-combine.keys` landed); a 500 ms settle before each turn fixed it.

Also found on the way (host test model, not the engine): a pitch knob turned
right before step 0's gate read is, for the engine, still in the previous
loop (the gate has not seen the wrap), so it redoes that loop's contour walk
with the new values; `tools/test_live.py` now models that. Behaviour as in
0.6; unrelated to TRIG.

## 4. Size

leuclid 0.7 (1.44): .run 28776, .bss 6604 bytes (0.6: 28299, 6564);
linked with core 2.2: RAM 38652 of 131072.

## Open

- [O] Load a project saved by 0.6 in the emulator (host-tested only).
- [O] On hardware: live recording while TRIG is OR/AND/XOR (the emulator
  run covers grid recording of one trig).
- [O] The c20 fallback (0.5.2) has TRIG on its page too but cannot save it;
  built and linked, not run in the emulator.
- [O] AND/XOR with lock trigs (yellow): untested; the combine reads only
  the note-trig bit, a lock trig plays its locks as stock when the word's
  (word & 3) test passes.
