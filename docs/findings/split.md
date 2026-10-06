# The split: leuclid as pvbase, pveuclid and pvturing 0.10 (DN OS 1.44)

Status: all six steps of [docs/plans/split.md](../plans/split.md) done: three mods (leuclid 0.9, core-dn1 2.2). Tags as in
[seqpage08.md](seqpage08.md).

## Step 1: clock, register and rhythm modules (586bb0c)

The emulator suite was still running at step 1's commit; it is closed here,
on the step-1 release build (`dn144-live-euclid.syx` 43ea31d7, which also
has the DENS pulse step, 2beb96a) and the pitch-test build of the same code.

| check | result |
|---|---|
| fwcheck (release, test, pitch-test, and the pre-split 51a8a10 baseline) | boot pass; run: only stock's documented 0x12a read |
| livecheck clus09, partsview09, lock09, dens09, prob09 | 66, 66, 325, 64, 41 steps, 0 differ **[V]** |
| freezecheck freeze09 | OK (mask = stored trigs) |
| srcheck pitch08 --pitch, pitch-repl09 --repl (pitch-test build) | 8 loops MATCH, 186 notes; 58 notes **[V]** |
| arpprobe arp09, ledsnap (seqpage09, page-rec09, live-leds08) | as 0.9's findings |

**Cost** (`tools/costprobe.py`, executed code bytes per call of the mod's own
code; `tests/cost-s1.keys`: BOOL with part 1 on SRC SR, PTCH TRIG, playing,
then PROB and DENS turned) **[D]**:

| | pre-split (51a8a10) | step 1 |
|---|---|---|
| `live_gate`, per call | mean 71, max 138 | mean 195, max 582 (SR parts evaluated at the gate) |
| `live_tick` playing, idle | mean 1462, max 2798 | mean 2434, max 3766 |
| `live_tick`, PROB turns | max 225560 | max 194386, **0 rhythm rebuilds** |
| `live_tick`, DENS turns | max 210996 | max 62196 |

The gate costs ~4x more but stays under 600 bytes (tens of instructions per
part); a register change no longer rebuilds the rhythm (counted by writes to
`live_rhythm_builds`).

## Step 2: the page frame and section descriptors

`seqpage.c` is now the frame only: open/close, key routing, encoders (the
4-count detent, the push's 4x), the section-key LEDs, the per-step redraw,
the title bar and the generic slot drawing (name over value: number,
signed, text, note, switch, a/b, CLUS slider). It knows nothing of the
engine's settings. Each section is a `struct pv_section` (seqpage.h):
its 8 slots, `get`/`add`/`applies`, and optional `label`, `title`, `draw`,
`key` (first refusal), `turn`, `push` (to the section the encoder was pushed
on), `again`, `close`, `tick` and `per_step`.

- `sec_euclid.c`: EUCLID and PART (the split, part pages, E-H, the pattern,
  freeze and its YES/NO).
- `sec_turing.c`: SHIFT REG (KILL), QUANTIZER and VIEW.
- MUTATE stays the frame's placeholder.

The table `pv_sections[6]` is what step 4 turns into a cross-mod table.
Gone with it: the page's debug counters (they were drawn only in the test
builds).

Check: every script of step 1's suite on the step-2 release build, and each
screen and LED frame compared with step 1's.

| | result |
|---|---|
| model checks (livecheck x5, freeze, srcheck pitch/repl/sr, arp) | all pass, as step 1 **[V]** |
| screens, LED frames | identical, except where the register's seed or an encoder's timing differs (below) |
| cost | `seqp_enc` per turn 704-714 bytes (step 1: 1108-1116); gate and tick unchanged |

Two things made builds look different when they were not:

- **The seed.** A track's first ON takes its seed from a hardware counter
  (`le_entropy`); its value moves with the code's timing, so every screen
  showing the register differed (seed 5700 vs 26646). `tests/fixed-seed.keys`
  sets the seed first; with it seqpage09, encpush09 and the LED frames are
  identical.
- **Encoder timing.** The same key script turned single detents into
  different results on two builds of the same engine: on step 1 euclid-view09's
  `turn G +1` / `turn F +1` on PART 4 were lost (SRC stayed EUC), on step 2
  they landed; prob09's snap 30 ms after an 8-detent turn showed PROB 136 on
  one and 200 on the other (the same 1.5 s later). The firmware's encoder
  driver has a dead zone with a time-based recovery (digiemu's
  devices/digitone.toml), so where a turn falls against it depends on the
  code before it. **[D]** Scripts must give a turn time to land and snap
  after it settles.

Also: some 0.9 scripts no longer test what they name: seqpage09 turns E for
MODE (MODE is D since the E-H part knobs), so its "split2" screen shows
SPLT4 with part 1's DENS changed.

## Testing: the release build only

The emulator test builds (test, srtest, pitchtest: `-DLE_TEST` presets at
boot) are gone. A key script presets the engine itself
(`tools/keyscript.py`): `set T NAME V` / `setpart T K NAME V` run the mod's
own `live_set` / `live_set_part` on the emulated CPU at its next UI tick
(the arguments pushed, a return to `le_tick`, the stack restored there), so
derived state follows as for a knob. Every tool takes such scripts.
Checked: srcheck pitch08 on the release build with the preset as set lines:
the same 8 loops and 186 notes as the pitch-test build **[V]**. (Setting the
preset on top of the pitch-test build's own one re-seeds a running register
and fails, as it should.)

One boot per round instead of three: fwcheck's first-boot settle is ~150 s
of a ~200 s check per build, and a check script runs at about a third of
real time, one emulator at a time.

## Goldens per feature

`make emu` (`scripts/emu-suite.sh`): build, boot (skipped for a build
already booted), then
- **goldens**, `tests/golden/*.keys`: page, euclid, split, bool, register,
  melody, freeze, leds, arp, each written as what a user does, with a fixed
  seed. Per snap `tools/golden.py` records the screen, the key LEDs and the
  steps fired with their notes, and compares with
  `tests/golden/NAME/golden.json` (PNGs beside it, for review);
- **model checks**: livecheck (lock09, clus09, partsview09, dens09, prob09),
  freezecheck (freeze09), srcheck (sr, pitch08, pitch-repl09).

Recorded on the final build of this change, then replayed **[V]**:

| replay | result |
|---|---|
| the same build again | 9 features, 88 snaps: all the same (a run is deterministic) |
| the step-2 build | all the same but the TEMPO LED (blinks on the beat; left out of the compare) |
| the step-1 build | all the same |

So step 2 (the frame and descriptors) and the counters' removal change
nothing a user sees or hears. Each golden's PNGs were read: every story
does what it says (the first draft of two did not: euclid ran in SPLT4,
where a DENS detent moves all four parts, and register's fast turns lost
detents; both fixed). The 0.4-0.8 scripts, the 0.9 screen scripts the
goldens replace and the stock-firmware probes are gone (git history keeps
them; the findings that cite them describe their versions).

## Step 3: a table across two mods (spike)

elekloader already has what step 4 needs: any mod may declare a table
(`"collections": {"name": entry_size}`), others fill it (`contribute`, or
`subscribe` for function tables); the linker sorts the entries by (order,
mod id), ends them with a zero entry and defines `NAME` and `NAME_n` (the
count, as the symbol's value). The spike, `mods/spike-base` (declares
`spk_tab`, one entry at order 15, walks the table every UI tick, exports a
function and data) and `mods/spike-sec` (entries at orders 10 and 20, calls
and reads the base's exports, a weak import nobody provides), plus
`mods/spike-empty` (the base with no entry), each booted on core 2.2 / DN
1.44 and read by symbol after 2 s **[V]**:

| | result |
|---|---|
| boot (fwcheck), all three | pass; run: only stock's 0x12a read |
| base + sec: the table | sec's 10, base's 15, sec's 20, then 0; `spk_tab_n` 3; walked in that order every tick (index 0 and 2 for sec's entries) |
| exports | sec calls the base's `spk_bump` (sum 798506 = 7906 ticks x 101) and reads its `spk_ticks` (equal) |
| weak import with no provider | resolves to `core_zero`: reads 0 |
| empty table | `spk_tab_n` 0, only the zero entry; the walk does nothing |
| base alone | its own entry only (count 1) |
| sec without base | refused at the lint: "spksec 0.1 requires spkbase" |

So pvbase can declare `pv_sections` and the step events and the other mods
contribute to them, with no change to elekloader. Rebuild:
`TARGET=dn1 scripts/build-mod.sh spike-base`, then
`TARGET=dn1 scripts/build-mod.sh spike-sec out/spkbase-0.1-os1.44.elemod`.

## Test speed

A round went from ~30 min (three builds booted, one emulator at a time) to
**~4 min** (`make emu`, a fresh boot; ~2.5 min for a build already booted)
**[V]**. What it took, measured:

| | |
|---|---|
| where the time went | digiemu's `Session` builds with `fast_idle=False`: each pass of the firmware's idle spin was a Python call (`longrun.do_halt`, 23.7M calls per 4 s of device time, ~60% of the wall time). `hle` made no difference (49 vs 51 s, one story) |
| `fast_idle` (as digiemu's own window runs) | patched in by `tools/snapcompare.py` (`DIGIEMU_EXACT=1`: off): a story 49 s -> 18 s; all goldens the same but register's `kill-held` LEDs (the playhead's key a frame apart); goldens re-recorded with it |
| parallel sessions | sessions never write the work folder (the +Drive's writes stay in memory: `Card.close` does not flush), so they share it: 8 at a time on an 11-core M3 Pro (~4.4 cores busy) |
| the boot | fwcheck `--no-boot-strict`: 74 s instead of ~200 s; the snapshot runs every golden the same |

`make emu-full` keeps what the fast round drops: strict mode in the boot and
the timed run (the render margin: 40.9% at 250 MHz for this build), plus the
cost probe; ~8 min.

## Step 4: three mods

**4a, the engine in two** (still one mod): `src/euc.c` (the rhythm: its
parameters EP_*, parts, masks, the live chain, the gate's decision) and
`src/tur.c` (the register, melody, key and seed: TP_*), each reading the
caller's step clocks; an SR part reads the register through `struct
euc_reg` (none: silent). `src/live.c` became a facade with 0.9's API (LP_*
= EP_* then TP_*) over both, keeping 0.9's behaviour exactly: test_live's
1500 scenarios, every step and note, unchanged; the goldens and model
checks on the leuclid build too. `gen.c` lost its register half to
`gensr.c` (each engine its own symbols: a mod exports every global).

**4b, the mods** (on core 2.2; interface `src/pv.h`, tables pvbase declares):

| mod | owns | contributes |
|---|---|---|
| pvbase 0.1 | the step sites (gate, second read, notes, key-LED frame; pvbase.s), the step clocks (every synth track, every step), the pattern's per-track data (length, NOTE, keyboard, stored trigs) each tick, re-arm (once per tick, after the engines), the page frame (sections by page key from `pv_sections`; a key nobody fills: NOT INSTALLED; MUTATE its placeholder), the Mod Menu, ev_hold, TRIG twice | declares `ev_step_gate`, `ev_step_note`, `pv_sections`, `pv_register`, `pv_rhythm` |
| pvturing 0.1 | tur.c, sreg.c, pitch.c; SHIFT REG (KILL), QUANTIZER, VIEW; the seed source; block 'PVTU' | a note handler, three sections, the register |
| pveuclid 0.1 | euc.c, parts.c; EUCLID, PART, freeze; the trig-key LEDs (its site); block 'PVEU' | a gate handler, two sections, the rhythm |

Together: RAM 62284 of 131072 bytes (leuclid 0.9: 58128). Project blocks
are new (version 1, sparse, `src/pdblock.h`; no old block is read, as
agreed); the register's loads first.

Behaviour, all three installed, against leuclid 0.9 **[V]**:

| check | result |
|---|---|
| model checks (livecheck x5, freezecheck, srcheck sr/pitch/repl) | all pass |
| goldens | 8 of 9 the same: screens, LEDs, every fired step and note |
| page | SHIFT REG and VIEW with EUCL off show the register one tick on: by design (below); re-recorded |
| project blocks (host, test_live check_pd_split) | sparse, never EP_LEN/TP_P_ROOT/TP_P_BASE, the seed rolled at ON in 'PVTU', a round trip restores both, another version is not read |

Changes by design:

- **The clock runs for every step of every synth track** (0.9: only with
  EUCL on), so the register ticks whatever the rhythm does, including the
  step the stopped sequencer prepares. The melody works without a rhythm.
- **PTCH REPL plays the register's note on every trig that fires, with or
  without a rhythm** (0.9: only with EUCL on); TRIG still means the
  generated trigs (a rhythm's).
- A generated trig with no note handler plays the track's NOTE (pvbase).

Found on the way: both engines asked for a re-arm in the same tick, and two
re-arms made the stopped sequencer prepare step 0 twice (an extra fire in
the goldens); pvbase now re-arms once per tick, after the engines.

## Step 5: every combination

`EMU_SET=base|rhythm|pitch|pv make emu`; each set its own goldens
(`tests/golden-base/`, `-rhythm/`, `-pitch/`, `tests/golden/` for all
three), the stories shared **[V]**:

| installed | result |
|---|---|
| pvbase alone | plays the factory pattern exactly as the stock firmware: `plain` recorded on stock 1.44 equals pvbase's (fires, notes, screens, LEDs); no Mod Menu entry, the page cannot open |
| base + pveuclid | euclid, split, leds, plain as with all three (but for the fixed seed's own re-arm: with pvturing, setting the seed re-arms, an extra prepared step 0); SRC skips SR; freeze keeps the steps' notes; model checks (livecheck x5, freezecheck) pass |
| base + pvturing | the melody on the track's own trigs (PTCH REPL; `plainpitch`): the same notes as with all three |
| all three | as step 4 |

Changes with it (PV): the **Mod Menu** has an entry per mod (pveuclid:
EUCLID SEQUENCER, on EUCLID; pvturing: TURING MACHINE, on SHIFT REG), none
for pvbase; **VIEW and MUTATE are gone** (each section draws its own
picture); a section key no installed mod fills is the stock page's (it
closes ours), and the title counts the installed sections (EUCLID 1/4,
1/2 with pveuclid alone).

## Goldens that do not depend on timing

The same build always gave the same run; a different one could differ
where the code's timing decides. What it was, and what the goldens do:

| cause | handling |
|---|---|
| the TEMPO LED blinks on the beat | left out of the compare |
| the register's seed comes from a hardware counter at the first ON | `include tests/golden/_open.keys` sets it |
| a snap or key near a step boundary lands on one step or the next | while playing, stories wait in steps (`steps N`: N steps of track 1, then the middle of the next); `golden.py` keeps any event or snap between a quarter and three quarters of a step (else moves it to a middle) and warns near three quarters |
| a fast many-detent turn loses detents in the firmware's encoder dead zone | one detent at a time; values in place by `set` lines |
| a story that reaches a section through a page another set lacks | `set` lines, skipped where the engine is missing |

Check: every golden of every set replayed with digiemu's exact timing
(`DIGIEMU_EXACT=1`: no fast_idle, all timings shift) is the same.

## Step 6: versions, the page keys, the old parts

PV, after step 5:

- **Versions**: all three 0.10, continuing leuclid 0.9's numbering as one
  release line. **One release image**: `make release` builds core 2.2 +
  pvbase + pvturing + pveuclid into `out/dn144-pv-0.10.syx` (the .elemod
  files beside it); `make emu` tests that image, the other sets only on
  request (`EMU_SET`), so a round boots one image.
- **TRIG pressed twice no longer opens the page** (pvbase's trigkey.c): each
  mod's Mod Menu entry does, and the stock TRIG key is left alone.
- **Section-key LEDs**: while the page is open, the open section's key is
  green, the other installed sections' blue, a key no mod fills dark (0.9:
  the open one red, the rest dark).
- **Gone**: leuclid 0.9 (mods/live-euclid) and its core 2.0a fallback
  (live-euclid-c20, scripts/mk-test-mods.py, core 2.0a in fetch-refs and
  build-mod), lepd.c and its test; the prototypes and probes
  (live-euclid-proto, trig1-toggle, dn-trig1-toggle, t1tog-debug), the
  step-3 spike mods, and the research tools nothing ran (stepfire,
  gatefire, ramdiff, slotsurvey, slotaudio, storageprobe, overlay, abaudio,
  dnfires). Git history keeps them; the findings that cite them describe
  their versions. `src/live.c` stays: the host tests drive the engines
  through it. The Digitakt smoke (make smoke) stays.

## The section keys (PV)

The rhythm's two sections first, then the register's: TRIG EUCLID, SYN1
PART (again: the next part), SYN2 SHIFT REG, FLTR QUANTIZER (was SYN1 SHIFT
REG, SYN2 QUANTIZER, FLTR PART). A section's key is its descriptor's
`page`; the keys stay put when one mod is missing (pveuclid alone: TRIG and
SYN1, pvturing alone: SYN2 and FLTR; the rest are the stock pages').
TURING MACHINE opens the page on SHIFT REG.

## The top (PV's frame)

As the stock pages: rows 55-63 hold the track in a rounded box (x 0-13,
white outline, `T1` white) and the section's title black on a white bar (x
15/16-127, the right end rounded); the bar is drawn as white text on black
and inverted (fillRect with a negative colour). The n/n count is gone. The
sections draw below as before (titles centre on `PV_TITLE_X`, 72).
