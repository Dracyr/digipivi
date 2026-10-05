# P-lockable Euclid parameters on core-dn1 2.2 (leuclid 0.6, DN OS 1.44)

> **0.9: dropped** (PV): the AMP 3/3 page, the three parameter slots and
> plock.c are gone; the engine's offsets and locks stay, unused. A later
> way to lock from the SEQUENCER page itself (a held trig) would use the
> lock table described here; see seqpage09.md.

Status: built and verified in digiemu 0.3.0 on OS 1.44. Tags: [V] verified
twice (two independent checks), [D] read once, [O] open. Evidence PNGs (only
emulator screens) in [plocks/](plocks/).

What PV gets: three stock parameters on **AMP's third page, "Euclid (3/3)"**:
**A DENS**, **B CLU**, **C PART**. Their values live in the kit (so per
pattern, saved with it), take a held-trig p-lock like any stock knob, show
`Name=value` pop-ups, copy/paste with the page. A value is an **offset from
the SEQUENCER page's value** (DENS, CLU: 1 step = 2/256), or for PART the
part heard (`--` = the page's, 1-4). 0 everywhere = no change, and every
factory kit holds 0 there.

![amp3](plocks/amp3.png) ![kit](plocks/kit-dens.png) ![lock](plocks/hold6-lock.png)

## 1. The Sound parameter slots

### 1.1 The parameter array [V]
- **`sound_struct + 0x14 + 2*slot`, s16 8.8, slots 0-78** (sound_struct =
  `*(Sound + 0x10)`, Sound = `KitActive + 0x60 + 0x328*t`, KitActive =
  `Project + 0x250`). Check 1: turning AMP ATK (slot 66) and PAN (slot 71)
  changed exactly bytes +0x98 and +0xa2 of track 1's sound_struct (PAN L29 =
  64-29 = 35 in the high byte). Check 2: turning our DENS knob (id 182,
  record slot 26) changed +0x48 = 0x14 + 2*26 (0 -> 0x0400 = 4.00;
  `tools/plockprobe.py`, `out/p06/plocks-probe.txt`). The array ends at
  +0xb2, where the modulation-routing block (`DN_SND_*`) begins.
- The engine copy: `0x4009bd88(n, src)` copies the 79 slots as s32
  (value << 16) to SRAM `0x800046d4 + 316*n` (per voice), and the render's
  smoothing loop (`0x4009bfbc`/`0x4009bfc6`, MAC) walks all of them [D].

### 1.2 Which slots no synth-track parameter uses [V]
The 182 stock records (`PARAMS` 0x4018d454, 60 bytes: group, slot, min,
max, default, flags, cc, ..., formatter, empty string 0x401ddf9d) dumped
from RAM: the synth groups (0 SYN, 1 Amp, 2 Filter, 3 Portamento, 13 LFO1,
14 LFO2) use slots 1-25, 27-40, 42-64, 66-78. **Unused: 0, 26, 41, 65** —
four of 79 (slot 0 is the "None" destination record's, id 16, group 17, a
placeholder; slot 79 does not exist in the Sound: the array is 79 s16 and
`+0x14 + 158` is the next block). Check 2: the same table in the 1.43 image
(0x4018d104) has identical group/slot fields for all 182 records [D: static].

### 1.3 The engine does not use them [V]
- Check 1 (`tools/slotaudio.py`): poking slots 0, 26, 41 and 65 of all four
  synth Sounds to **+127.00** (0x7f00) before playing the factory pattern
  6.3 s: the audio is **bit-identical** to the unpoked run, although the
  values reached the engine's per-voice SRAM arrays; the same poke on slot
  66 (AMP ATK) changes the audio (control). Run on the earlier core-2.2
  test build (leuclidt22, `out/check-c22pd`), then again:
- Check 2: the same with **-127.00** (0x8100) on the leuclid 0.6 release
  build: identical, control differs (`out/p06/slotaudio-8100.txt`).
- Reads: during play plus turns of every knob on SYN1, SYN2, FLTR, AMP and
  LFO, the only main-CPU readers of slots 0, 26, 41, 65 in the kit are the
  two bulk copies (MEMCPY 0x400fbad8 and 0x4009bda6, which read all 79);
  every used slot also has the UI accessor 0x400203a6 or the portamento
  reader 0x4009be72 [D: one run]. In SRAM all 79 slots are read alike by the
  smoothing loop, so "never read" is literally false; what holds is that
  **no output depends on them** (above).
- A p-lock on slot 26 plays as any lock: the step's locked value goes the
  same way and is equally ignored (the lock run below plays with the lock on
  step 6; nothing else in its audio is attributable) [O: no audio A/B with
  and without a lock on a non-gated track; the fires and the poke tests
  cover it].

### 1.4 What factory kits hold there [V]
Patterns A01-A16 of the factory project, all 64 synth Sounds
(`tools/slotsurvey.py`): **slots 0, 26, 65 = 0 in every Sound** (with 64,
filter env delay, the only slots that are); **slot 41 = 0 or 127.00**
(127.00 in 59 of 64). So 41 cannot carry an
offset ("0 = no change" would not hold for stock kits). Second check: the
fwcheck'ed test build's kit (track 1, A01) reads 0/0/0 at boot
(`plocks-probe.txt`, start).

**Choice: A = slot 26, B = slot 65, C = slot 0** (`mods/live-euclid/plock.h`,
a table `plock_snd[]`).

## 2. The lock storage [V]
`s16 @ pattern_t + 0x1e80 + t*10319 + step*160 + slot*2`, -1 = none, value
8.8 like the kit's. Holding trig 6 (grid recording) and turning A wrote
exactly `step 6 (index 5), slot 26` = 0x0b00 (11.00) in one run and 0x0d00
(13.00) in another, every other step/slot of ours stayed -1 (two runs:
`plx1`, `plocks.keys`). Word 79 of each step (`+158`) is not a lock: it
went 0 -> 1 on the locked step, a per-step count/flag of locks [D].
The firmware placed a note trig on step 6 at the press (grid recording, as
stock).

## 3. The mod's side

### 3.1 Parameters and page (core 2.2 resources)
- `param:182/183/184` (`core_params`): records group 1 (Amp), slots 26, 65,
  0; DENS and CLU -127..127, PART 0..4; flags 0 (no LFO/controller
  destination), cc -1 (no MIDI CC; a free CC could be added), look 0
  (PTIM's plain knob). Formatters `le_fmt_a/b/c(value8.8, buf)` show the
  value in the target's units (`+8` = DENS +8/256) or `--`/`1`-`4`.
- `page:27` (`core_pages`): after page 9 (AMP 2/2) -> "Euclid (3/3)",
  knobs A-C, the rest empty. [V]: screens `amp3.png` (title, labels), the
  pop-up "Euclid Density=+8" (`kit-dens.png`), the locked knob shown
  highlighted with its value (`hold6-lock.png`).

### 3.2 Engine (src/live.c) and semantics
- `LIVE_KN` = 3 offsets per track, each with a **target** (a table:
  `tr->target[k]`, `live_set_target`), default **DENS, CLU, LISTEN** (PV:
  density and the clustering morph matter most; ROT dropped from the
  default set). Allowed targets: the part model's fields (main DENS, CLU,
  ROT, LISTEN; each part's DENS, LEN, CLU, ROT). A later build can make the
  target selectable per track without touching the slots.
- Units: DENS/CLU 2 (of 256), ROT 1, part LEN 10 (of 1280). LISTEN is an
  override, not an offset: v > 0 = hear part v.
- Part densities scale with the main density and part clusterings add to
  it (parts.c), so **a DENS or CLU offset or lock moves every part
  together** [V: tools/test_live.py `check_moves_parts`, 300 random
  part configurations: an offset d == the main value moved by 2d].
- **Kit value**: moves the whole track. **Lock on step s replaces the kit
  value for step s only**: step s fires iff the pattern built with step s's
  values has a hit at s (the stock meaning of a lock: the value the knob
  shows while the trig is held is the value the step uses; base + lock, not
  base + kit + lock). Unlocked slots of that step keep the kit value.
- `live_tick` (UI task) builds this into the two mask buffers, so the gate
  stays a bit test. Cost: one `parts_pattern` for the kit's values, plus one
  per distinct locked value set (cached, 16 entries; beyond that, per step);
  only when something changed.
- Notes: the register's melody is per step and independent of the mask, so
  a step that fires through a lock plays that step's note; LEDs read the
  same masks (`live_current_mask`).

### 3.3 Glue (mods/live-euclid/plock.c), and idle cost
`le_plock_tick` (from `le_tick`) reads, **for gated tracks only**, the kit
value of each slot and the 64-step lock column, compares inline with the
engine's copy and calls `live_set_offset`/`live_set_lock` only on a change.
`lepd.c` repacks the project data only when `live_gen` changed.

Why it matters [V]: the first version polled all four tracks through calls
every tick and packed the project data every tick; the test build then did
**not settle** in fwcheck (3000M budget, "+Drive overlay still drawn"): the
first-boot "INITIALIZING +DRIVE" pages end ~6 s after the UI is live either
way, but fwcheck's fast-idle stepping skips only truly idle time, and our
ticks (~1.45M instructions/s in mod code) kept the UI busy. With the fix:
test build settles at 1500M, release at 1350M (stock 1400M).

## 4. Verified on 1.44 (digiemu 0.3.0)

| check | result |
|---|---|
| release `dn144-live-euclid.syx` fwcheck | **settled 1350M**; run: only stock's 0x12a read |
| test build fwcheck | settled 1500M; run: only 0x12a |
| release vs stock 1.44 (`tests/plocks-stock-compare.keys`, `tools/snapcompare.py`) | **every screen identical** (play, LFO page, LFO1 DEST scrolled 8 entries: [stock](plocks/lfo-dest-stock.png) = [0.6](plocks/lfo-dest-leuclid06.png), MIDI view, stopped); audio = stock shifted by one 32-sample block (cross-correlation 1.000 at lag 32 from 1.2 s on): PLAY lands one block later, as core documents for its own builds |
| kit offset (`tests/plocks.keys`, `tools/dnfires.py`) | track 1 E(5,16) fires 5 8 11 14 17 21 24 27; DENS +4 on Euclid (3/3): from the next step 31 33 36 39 41 44 47 49 52 55 57 60 63 = the model's DENS 88 mask (`plocks-probe`: engine koff [4,0,0]) |
| DENS lock on step 6 (hold trig 6 + A, lock 13 = DENS 106) | after it: fires 1 4 **6** 7 9 12 15 17 20 23 25: step 6 (which has a stored trig the base pattern skips) fires, every other step stays on DENS 88, and steps 22/38/54 (same loop position, no lock) do not fire |
| a stock kit plays as before (`tests/live-euclid-v06.keys`) | E(5,16) 5 8 11 14 17 21 24 27 30 33 36, page DENS +2 -> 39 41 44 47 49 52 (E(6,16)): the 0.5 numbers ([dn144-emulator.md](dn144-emulator.md)) |
| trig LEDs (`tests/plocks-leds.keys`, `tools/ledsnap.py`) | base `#...#.+# ..#..#..`, kit `#..#..#. #..#..#.`, locked `#..#.##. #..#..#.` ([base](plocks/leds-rec-base.png), [kit](plocks/leds-rec-kit.png), [locked](plocks/leds-rec-locked.png)); a just-released key is dark for ~1 s, as on stock (same script on stock 1.44) |
| LEDs unchanged (`tests/live-leds-v06.keys`) | all 72 LEDs of all 10 snaps identical to the 0.4 dumps ([leds/dn144](leds/dn144/)) |
| slots unused | section 1.3 (two pokes, two builds) |
| pitch (`live-euclid-pitchtest`, `tools/srcheck.py --pitch`) | settles 1400M; every loop matches the model, 78 of 78 notes |
| 2.0a fallback (`dn144c20-live-euclid-c20.syx`) | settles 1400M; SOUND menu > SEQUENCER opens the page ([menu](plocks/c20-sound-menu.png), [page](plocks/c20-page-global.png)); 0.6 does not lint with core 2.0a (it adds to five tables 2.0a lacks) |

## 5. Risks

- **Slot clashes with other mods**: the three `param:` ids are all core 2.2
  has; any other mod that wants one conflicts with leuclid (the loader
  refuses). A mod using Sound slots 26/65/0 for something else would share
  the values.
- **A future OS** could use slot 0, 26 or 65 (Elektron added parameters
  before); the slots are checked for 1.43/1.44 only.
- **Kits from elsewhere** (a Sound pack made with another mod using these
  slots) would come with non-zero offsets.
- Locks on our slots go through the stock lock path to the engine, which
  ignores them (1.3); they count toward the step's lock count (word 79).
- No LFO/controller modulation of these values (flags 0); no MIDI CC yet.
- The knob look is PTIM's (a unipolar arc for a bipolar value); a bipolar
  stock look (e.g. id 20, micro timing) is untested.

## 6. More than three lockable parameters? (PV's question)

**Sound slots are the hard limit** [V]: a parameter's value and its lock
live in its Sound slot (0-78); a synth Sound has **4** slots no stock
parameter uses (0, 26, 41, 65) and only **3** of them are 0 in every
factory kit (41 holds 0 or 127.00). So 8 lockable values backed by the kit
are not possible; 4 with slot 41 only with a non-offset meaning that
ignores what factory kits hold there (not recommended).

**Raising core-dn1's SLOTS** (ids beyond 184) [D, static, OS 1.44]:
- The records must stay contiguous at `PARAMS + 60*id`: after
  PARAM_FREE (0x4018fefc) + 228 comes another table (0x4018ffe0, read by
  0x400081a6 and bounds at 0x4000821a). More ids mean **moving the whole
  record table** (182+N x 60 bytes) into mod RAM and repointing its 54
  absolute references (`lea 0x4018d454` and `addil` forms), plus core's
  existing 58 id bounds (48 `#182`, 16 `#181` compares in the image) raised
  to 182+N.
- UI records (UIRECS 0x4136c9fc, 84 bytes/id, 4 references) are already
  redirected by core (`core_param_ui`, one 84-byte record per slot): grows
  with N.
- Page records hold eight 32-bit ids: no limit there. Other per-id tables
  [O] (MIDI CC map by CC number, not id; copy/paste buffers are per page).
- So more ids are feasible for core (a day or two of porting and checking),
  but useless for kit-backed locks beyond the free Sound slots.
- Alternatives: (a) the per-track target table (done: each of the 3 slots
  can point at any part-model field per track, PV's "parts as the
  workaround"); (b) our own per-step lock storage (word 79 is taken; the
  track_t has no free 64-byte array we know of [O]) edited from our page
  instead of the stock gesture; (c) MIDI CC into our page's values (the CC
  input path is [O]).

## 7. The SEQUENCER page (PV's questions)

**Track keys** [V] (`tests/seqpage-tracks.keys`): with the page open (Mod
Menu), a short press of T2 switches it to track 2 (header `T2`, its values;
the page stays open), T1 back, T2 again ([T1](plocks/tracks-page-t1.png),
[T2](plocks/tracks-page-t2.png), [T2 SR on](plocks/tracks-page-t2-sr.png),
[T1 again](plocks/tracks-page-t1-again.png)). Before 0.6 the page swallowed
T1-T4 (it takes every key but PLAY/STOP/RECORD); now they go to the
firmware, which selects the track, and `seqp_tick` redraws when the active
track changes. Holding a track key over the page still keeps the page
(`le_hold`). Each track runs its own engine: T2 switched on with part 2 from
its register (SRC2 1, LSTN 1, seed 2) fires 5 7 12 14 16 | 5 7 12 14, the
model's pattern, while T1 keeps E(5,16) (5 8 11 14 17 21 24 27 30)
(`tools/dnfires.py`). While stopped, each change re-arms T2 once (it
fires step 1 at the change: the documented STOP preparation).

**Per-part DENS and CLU on the page** (report only, layout unchanged):
- EUCLID (TRIG): PL1, RO1, PL2, RO2 / OP, TRO, LEN, ON: part 1 and 2
  density offsets (x8 per step) and rotations; **no part clustering, and
  parts 3-4 are not reachable** anywhere.
- GLOBAL (SYN1): MODE, LSTN, DENS, CLU / ROT, LEN, ON: the main values.
- Part CLU offsets (`LPP_CLU`) and parts 3-4's DENS have no knob; MUTATE
  (AMP key) is an empty placeholder section.
- Proposal: make EUCLID the parts' section: A-D = DENS offset of parts
  1-4, E-H = CLU offset of parts 1-4 (rotation, OP, TRO, LEN, ON move to
  GLOBAL/MUTATE), so with the mod page's DENS/CLU (which move every part)
  and PART (which part a step hears) the parts become the "more than three
  locks" workaround PV describes. Cheap: a table change in seqpage.c
  (`bound[]`, `slot_name[]`).

## 8. Size

leuclid 0.6 (1.44): .run 28299, .bss 6564 bytes; linked with core 2.2:
RAM 38240 of 131072. The engine (live.c, parts.c, pitch.c, gen.c, ColdFire
-O2): text 23066, bss 5468 (live.c 8530, of which offsets/locks ~3.7 KB;
locks 192 bytes per track). leuclid 0.5.1 (2.0a fallback): .run 26532, .bss
5848, RAM 32908.

## Open

- [O] An audio A/B for a lock on slot 26 on a non-gated track (expected
  silent, as the pokes).
- [O] MIDI CC for the three parameters; a bipolar knob look.
- [O] Copy/paste of the Euclid page, and kit save/load round trip of the
  slot values (stock paths; not exercised).
- [O] PART locks and CLU locks in the emulator (host-tested only; the DENS
  path covers the code shared by all three).
