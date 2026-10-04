# leuclid 0.8: PV's page layout, LOCKED default, key from NOTE/keyboard, saved seed (DN OS 1.44)

Status: built and verified in digiemu 0.3.0 on OS 1.44 (core-dn1 2.2).
Tags: [V] verified twice (two independent checks), [D] read once, [O]
open. Evidence PNGs (only emulator screens) in [seqpage08/](seqpage08/).

![euclid](seqpage08/euclid.png) ![shift reg](seqpage08/shiftreg.png)
![quantizer](seqpage08/quantizer.png) ![part 2](seqpage08/part2-dens.png)

## 1. The page (PV's decisions)

Every setting appears once; the six page keys pick the section, the header
shows track, section (or `PART n/4`) and `n/6`.

| key | section | A | B | C | D | E | F | G | H |
|---|---|---|---|---|---|---|---|---|---|
| TRIG | EUCLID | ON | DENS | CLU | ROT | TRIG | MODE (LOCK/BOOL) | LSTN | - |
| SYN1 | SHIFT REG | P.MODE (ABS/INT) | LEN | PROB | DLTA | RHO | WIN | ANCH | SEED |
| SYN2 | QUANTIZER | PTCH | SCAL (8 + KBD) | MODE (modal) | RNGE (octaves) | FIFT | KEY (shown) | KBD (shown) | - |
| FLTR | PART n | DENS | LEN | CLU | ROT | INV | LOGIC | SRC (EUC/SR) | EN |
| AMP / LFO | MUTATE / VIEW | placeholders | | | | | | | |

- **FLTR pressed again** (while PART is shown) steps part 1 > 2 > 3 > 4 >
  1; a section opens on its last sub-page (the part is remembered) [V:
  `tests/seqpage08.keys` PNGs part1..part4, part1-again, part2-last; and
  `tests/lock08.keys`, where FLTR FLTR from EUCLID lands on PART 2 and its
  DENS moves part 2 only (livecheck: parts dens `[0, 32, 0, 0]`)].
- **`-`** for a value that does not apply in the track's MODE, and its knob
  does nothing: a part's LEN and EN (LOCK only), LOGIC (BOOL, parts 2-4),
  SRC and LSTN (BOOL only). Part offsets show signed (`+32`, `-2`) [V:
  part2-dens (LOCK: LOGIC/SRC `-`), part2-bool (BOOL: LEN/EN `-`, LOGIC
  NONE, SRC EUC), part1-bool (LOGIC `-` on part 1), euclid-bool (LSTN 1)].
- **Track LEN is gone from the page**: the pattern's track length is used
  (`LP_LEN` stays in the engine for the test presets; not saved/loaded).
- **Track keys**: a short T1-T4 switches the page to that track (the stock
  firmware selects it, `seqp_tick` redraws) [V: euclid-t2 / euclid-t1 PNGs;
  `tests/seqpage-tracks08.keys`: T2 set up from the page plays its own
  engine (livecheck T2: 34 steps, 0 differ), T1 keeps E(5,16) (30 steps, 0
  differ)].
- The parts UX is under redesign by PV (a PRTS 1-4 split knob replacing EN,
  SPLIT/LAYER, a part map): part EN/LEN and the locked default are kept
  minimal on purpose.

## 2. Defaults and the engine

- **MODE LOCKED by default** (`live_init`): four parts one after another,
  equal weight (part LEN 0, EN 1), main DENS 64 / CLU 128: ON with the
  defaults plays a plain Euclid, 4 per 16 [V: host `tools/test_live.py`;
  emulator `tests/lock08.keys` + `tools/livecheck.py` on the factory
  pattern's 64-step track 1: fires 1 5 9 13 ... 61, 249 evaluated steps, 0
  differ; part 2 DENS +32 makes only steps 17-32 denser (17 20 23 25 28
  31); BOOL gives 0.7's behaviour].
- **Old saves load as BOOLEAN**: project data goes to version 2 (`lepd.c`),
  sparse against 0.8's defaults; a version-1 block (0.6/0.7) is applied over
  0.7's defaults (BOOL, SEED 1 + t, SCAL pentatonic), so it plays as it did
  [V: host `check_lepd` on lepd.c itself: a 0.6 block, a 0.7 block with ON
  (no seed rolled, MODE BOOL, the same mask as 0.7's engine), a v2 round
  trip, an unknown version ignored] [O: not loaded in the emulator from a
  real 0.7 save]. 0.7 ignores a version-2 block (it loads version 1 only)
  and starts from its own defaults. LEN, ROOT and BASE are never saved nor
  loaded.
- **Key**: root and octave come from the track's **NOTE** (track_t + 0x3c0,
  the TRIG page's ROOT knob), read in `le_tick` every UI tick
  (`live_set_note`, only a change rebuilds). **SCAL KBD** (the default, an
  extra scale `PITCH_MASK` whose semitones come from a 12-bit mask) follows
  the track's **keyboard setup**: SCALE (track_t + 0x3ce, -1 CHRO, 0..34)
  and ROOT (+0x3cb, a MIDI note): with a keyboard scale the keyboard ROOT's
  pitch class is the root (the octave stays the NOTE's); with a chromatic
  keyboard or one of our 8 scales the NOTE is the root. FIFT adds
  (FIFT x 7) mod 12 semitones on top (pv.wtf's rule). The page's **KEY**
  shows NOTE octave + root + FIFT's shift; **KBD** the keyboard scale's
  name.
- **Keyboard addresses** (`src/dn1_144.h`): ROOT 0x3cb, TRANSP 0x3cc,
  CHORD 0x3cd, SCALE 0x3ce, FOLD 0x3cf [V: a poke of SCALE shows on the
  stock KEYBOARD page (`tests/pitch08.keys` snap kbd-setup-phry) and the
  engine reads it (srcheck: kmask 0x5ab = PHRY, root 7 from ROOT 67)]. The
  firmware's 35 scales (0x401d44b8, 8 x s32 rows, -1 padded) and short
  names (0x40242160) are copied as `live_kbd_mask` and seqpage's `t_kbd`
  [V: `tools/kbdtable.py` reads the firmware's table and the mod's copy
  from emulator memory: 35 of 35 equal; the PHRY run above].
- **Seed**: `LP_SR_SEED` 0 = none yet (the register then runs on 1 + t, as
  0.7). The first ON of a track with no seed takes one from
  `live_set_entropy`'s source: in the mod, DMA timer 0's free-running
  counter DTCN0 (0xfc07000c), `v ^ (v >> 15)`, `% 32767 + 1` [D: the
  firmware reads DTCN0 as a timestamp at 11 places]. It is saved with the
  project; turning SEED (SHIFT REG H) sets a new one (re-seeds). Test
  presets (`LE_TEST`) set fixed seeds. In the emulator a run of the same
  script on the same build takes the same seed (the emulator is
  deterministic); other scripts or builds took others (19609, 11692,
  21668, 16907, 9769) [V: the seed differs when ON comes at another time;
  after a reload it comes from the save, not the counter (seed08 run)].

## 3. Verified on 1.44 (digiemu 0.3.0)

Work folders: fwcheck of each build with `tests/smoke-dn1.keys`; the runs
below on those settled folders (commands under "Reproduce").

| check | result |
|---|---|
| release `dn144-live-euclid.syx` fwcheck | **settled 1400M** (0.7: 1400M); run: only stock's documented 0x12a read |
| test build fwcheck | settled 1550M (0.7: 1500M); run: only 0x12a |
| pitch test build fwcheck | settled 1400M (0.7: 1350M); run: only 0x12a |
| c20 fallback (core 2.0a) fwcheck | settled 1400M; run: only 0x12a; FUNC+TRIG > SEQUENCER opens the 0.8 page (`tests/c20-soundmenu.keys`, [page](seqpage08/c20-page.png)) |
| every section and the 4 PART sub-pages (`tests/seqpage08.keys`, `tools/runkeys.py`, release) | [euclid](seqpage08/euclid.png), [shift reg](seqpage08/shiftreg.png), [quantizer](seqpage08/quantizer.png), [part1](seqpage08/part1.png) [part2](seqpage08/part2.png) [part3](seqpage08/part3.png) [part4](seqpage08/part4.png), FLTR again: [part1-again](seqpage08/part1-again.png); TRIG then FLTR reopens [PART 2](seqpage08/part2-last.png); signed offsets [part2-dens](seqpage08/part2-dens.png); BOOL: [euclid-bool](seqpage08/euclid-bool.png) [part2-bool](seqpage08/part2-bool.png) [part1-bool](seqpage08/part1-bool.png); T2/T1: [t2](seqpage08/euclid-t2.png) [t1](seqpage08/euclid-t1.png); ON takes a seed: [seed](seqpage08/shiftreg-seed.png); SCAL clamps at KBD, RNGE 3 octaves, FIFT -3: KEY C5 -> D#5 ([png](seqpage08/quantizer-rnge-fift.png)) |
| default ON fires as modelled (`tests/lock08.keys`, `tools/livecheck.py`, release, factory track 1, 64 steps) | **249 evaluated steps, 0 differ**: LOCK default = 1 5 9 ... 61 (plain Euclid 4/16); PART 2 DENS +32 (via FLTR FLTR, [page](seqpage08/lock-page-part2.png)): steps 17 20 23 25 28 31 in part 2, the other quarters unchanged; BOOL: 0.7's pattern |
| NOTE, FIFT, SCAL, KBD (`tests/pitch08.keys`, `tools/srcheck.py --pitch`, pitch test build) | **8 loops of the random register MATCH; 182 of 182 generated notes = the model** under the quantizer read at each note; engine root/base/kmask = the NOTE/keyboard rule at every event but one (the note right after the NOTE turn, before the engine's next UI tick: counted apart). Sequence seen: NOTE 60 root 0 -> NOTE 65 ([trig page](seqpage08/pitch-trig-note.png)) root 5 -> FIFT +2 ([page](seqpage08/pitch-page-fift.png)) -> SCAL KBD with CHRO keyboard: chromatic, root 5 ([page](seqpage08/pitch-page-kbd-chro.png)) -> keyboard SCALE poked PHRY: kmask 0x5ab, root 7 = keyboard ROOT G ([KEYBOARD page](seqpage08/pitch-kbd-setup-phry.png), [our page: KEY A5, KBD PHRY](seqpage08/pitch-page-kbd-phry.png)) -> SCAL PENT: root 5 from the NOTE again ([page](seqpage08/pitch-page-pent.png)) |
| keyboard scale table (`tools/kbdtable.py`, release folder) | the firmware's 35 rows at 0x401d44b8 and names at 0x40242160, read from emulator memory, **equal the mod's `live_kbd_mask` (read from its RAM) and seqpage's names: 35 of 35** |
| seed saved (`tests/seed08.keys`, livecheck, release) | ON took seed 11692 ([page](seqpage08/seed-page-seed.png)); PTCH on; a loop: fires 5 9 13 ... 53, notes 72 70 79 91 76 74 87 86 80 78 63 82 60; SAVE PROJECT AS 002; load 001 (factory, no block): OFF, SEED 0 ([png](seqpage08/seed-page-after-001.png)); load 002: **SEED 11692** ([png](seqpage08/seed-page-after-002.png)), **the same fires and the same 13 notes**; 122 steps, 0 differ |
| track keys / per-track engines (`tests/seqpage-tracks08.keys`, test build) | T2 set up from the page (ON, BOOL, LSTN 2, PART 2 SRC SR, [png](seqpage08/tracks-page-t2-sr.png)): T2 plays its register (its own seed, 21668 in this run), 34 steps, 0 differ; T1 keeps E(5,16), 30 steps, 0 differ (`tools/dnfires.py`: T1 5 8 11 14 17 ... unchanged) |
| TRIG REPL/OR/AND/XOR (`tests/trig-combine08.keys`, `tools/trigcheck.py`, test build) | **395 evaluated steps, 0 differ; 120 of 120 notes**: the same result as 0.7 (trig-combine.md) |
| REPL = 0.6 (`tests/live-euclid08.keys`, dnfires) | the same steps on every track in all 7 segments as 0.6's run (`out/p06/v06-fires.txt`), fire times within 5 ms |
| LEDs (`tests/trig-leds08.keys`, `tests/live-leds08.keys`, `tools/ledsnap.py`, test build) | **every row identical to 0.7's**: REPL `#...#.+# ..#..#..`, OR `#...#.## ..#..#..`, AND `#.....+. ........`, XOR `+...#.## ..#..#..` ([repl](seqpage08/leds-rec-repl.png) [or](seqpage08/leds-rec-or.png) [and](seqpage08/leds-rec-and.png) [xor](seqpage08/leds-rec-xor.png)); live-leds: E(5,16), E(6,16) after DENS +2, page 2, T4, play, norec as 0.7 |
| 0.7 save loads (host, `make test` `check_lepd`) | a 0.7 block with ON, DENS and TRIG plays the mask 0.7's engine played (BOOL, seed 1 + t, pentatonic); a 0.6 block likewise; v2 round trip with a rolled seed; LEN/ROOT/BASE entries ignored; v3 ignored [V host only; O emulator] |
| host (`make test`) | all pass (generators, parts, live engine 1500 scenarios with NOTE/keyboard/seed, pitch with PITCH_MASK) |

The test-build runs (tracks, TRIG, LEDs, REPL) and the pitch run used the
same sources as the release (`scripts/mk-test-mods.py` variants).

## Reproduce

```bash
python3 scripts/mk-test-mods.py
for m in live-euclid live-euclid-test live-euclid-pitchtest live-euclid-c20; do TARGET=dn1 scripts/build-mod.sh $m; done
D=$PWD; (cd ref/digiemumac && .venv/bin/python -m emu.fwcheck $D/out/dn144-live-euclid.syx \
   --out $D/out/check-p08r --script $D/tests/smoke-dn1.keys --no-timing)      # likewise -test (p08t), -pitchtest (p08p)
export DNOS=1.44; PY=ref/digiemumac/.venv/bin/python
R=$(echo out/check-p08r/work/build/dn1-*) T=$(echo out/check-p08t/work/build/dn1-*) P=$(echo out/check-p08p/work/build/dn1-*)
$PY tools/runkeys.py $R out/p08c/seqpage tests/seqpage08.keys
$PY tools/livecheck.py $R tests/lock08.keys 1 --png out/p08c/lock
$PY tools/livecheck.py $R tests/seed08.keys 1 --png out/p08c/seed
$PY tools/srcheck.py $P tests/pitch08.keys --pitch --png out/p08c/pitch
$PY tools/kbdtable.py $R
$PY tools/trigcheck.py $T tests/trig-combine08.keys
$PY tools/ledsnap.py $T tests/trig-leds08.keys out/p08c/trig-leds
$PY tools/ledsnap.py $T tests/live-leds08.keys out/p08c/live-leds
$PY tools/livecheck.py $T tests/seqpage-tracks08.keys 2; $PY tools/dnfires.py $T tests/seqpage-tracks08.keys
$PY tools/dnfires.py $T tests/live-euclid08.keys
```

## 4. Size

leuclid 0.8 (1.44): .run 31499, .bss 6660 bytes (0.7: 28776, 6604);
linked with core 2.2: RAM 41536 of 131072. The c20 fallback with core
2.0a: RAM 35904. sha256: `leuclid-0.8-os1.44.elemod`
`fe2e3f99bcd01597d4eb5bdee325f04e43a53bf97481a4151f00fd252ef20961`,
`dn144-live-euclid.syx`
`0bfb344543d4a1582ca2b790b48583c7d61a7cf8dfd17ade92d0b61383dbb51a`;
`leuclid-0.8-c20-os1.44.elemod`
`8a579b1e96f81231660dc4210f5f0a1e1844b1028db555487745980becf57ba5`.

## Open

- [O] Load a project saved by a real 0.7 build in the emulator (host test
  only; the version-1 path is the 0.7 one with defaults applied first).
- [O] The emulator's KEYBOARD page ignores encoder turns, so the keyboard
  scale change is a RAM poke of track_t + 0x3ce (the page shows it); a
  change made with the knob on hardware is not tried.
- [O] Keyboard TRANSP and CHORD (0x3cc/0x3cd) do not apply to generated
  notes; the scale is no lock target.
- [O] DTCN0 as entropy: on hardware the seed depends on when ON is turned;
  not tried on a unit.
- [O] Parts UX (PV): PRTS split knob, SPLIT/LAYER, part map: pending.
- [O] Not run on a real Digitone.
