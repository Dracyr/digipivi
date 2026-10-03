# Phase 1 probe: toggle trig 1 from a key combo (Digitakt mk1 OS 1.54)

`mods/trig1-toggle`: on FUNC+UP (a placeholder combo, PV to choose the real
one), call `setTrig(activeTrack, 0, !current)` and swallow the key.
`mods/t1tog-debug` is the same plus an overlay of its state as pixel bits in
the bottom rows (layout in its source), and a redraw every tick.

## Verified [V]

- Both build and lint clean with core 2.1 (t1tog: RAM 1472 of 131072).
- **The toggle works.** Run headless (`tools/snapcompare.py`, fwcheck's run
  settings) with `tests/trig1-toggle.keys`, the overlay reads:

| snap | step-1 word of track 1 | key events | FUNC+UP matches | setTrig calls |
|---|---|---|---|---|
| main | `0x2281` | 0 | 0 | 0 |
| after FUNC+UP | `0x0280` (bit 0 clear: no trig) | 4 | 2 (press, release) | 1 |
| playing | `0x0280` | 6 | 2 | 1 |
| after FUNC+UP again | `0x0281` (trig) | 12 | 4 | 2 |

- The key path: `ev_key` sees FUNC+UP as id 14 with flags bit 1 set, as the
  findings say; press and release both arrive, and only the fresh press acts.
- The screens are otherwise identical to stock, and nothing halted.

![after the first toggle](phase1/toggled-off-custom.png)

## Found here

- **[V] Re-setting a trig does not restore its old flag word.** `0x2281` came
  back as `0x0281`: `setTrig` clears the override bits 0x800/0x2000/0x4000
  (sequencer findings 2.1). Clearing bit 0 also clears the step's locks
  (`setStepFlags`). So "write a Euclid result over a track" loses locks and
  overrides on every step it turns off, even if a later write turns it back
  on. Phase 3 must leave steps that stay on untouched (call `setTrig` only on
  steps that change), and document the loss on steps that go off.
- **[V] fwcheck's own audio check is vacuous.** Stock and custom both record
  pure silence (RMS 0 for 10.4 s) while the transport plays: the card has
  no factory samples. "Audio identical" in fwcheck output means nothing.
  The sounding setup below fixes that.
- **[V] Re-setting a trig also drops its trig condition.** Step 1 of the
  factory pattern has condition 30 (it sounds on loops 1, 3, ...). After
  off and on it reads -1 (none: the track probability applies) and sounds on
  every loop. Seen two ways: the byte at track+0x200 (`tools/stepfire.py`),
  and the extra hit at +2.4 s in the A/B below. Phase 3 must restore or
  keep the condition, like the locks.

## The trig toggle, heard [V]

Stock and the trig1-toggle build, the same sounding setup on both, then
`tests/trig1-toggle-sounding.keys`: FUNC+UP (step 1 of track 1 off), PLAY
5.4 s, STOP, FUNC+UP (back on), PLAY 5.4 s, STOP. 5.4 s is a little over
two loops: at 98 BPM a 16-step loop is 2.45 s.

**Step fires** (`tools/stepfire.py`: the hook past the `& 1` test, track 1):

| segment | stock: step-1 fires / all | custom: step-1 fires / all | custom step word, cond |
|---|---|---|---|
| play, toggled off | 3 / 18 | **0 / 15** | `0x0280`, -1 |
| play, toggled on | 3 / 18 | 3 / 18 | `0x0281`, **-1** (stock: `0x2281`, 30) |

The 3 are loops 2 and 3 plus one at STOP. The hook sees step 1 of loop 2 at
+2.30 s, about one 16th before it sounds (+2.45 s) [D]; it never sees the
step that starts PLAY (see Open). The fire passes the `& 1` test whatever
the condition says: the condition is tested after it.

**Audio** (`tools/abaudio.py`, emu.fwcompare.audio_diff in 100 ms windows).
The two builds latch PLAY on different audio blocks, so every hit is offset
by a constant per segment: +32 samples (0.67 ms) in the first, -96 (2.0 ms)
in the second, correlation 1.000. Raw, every hit window differs (70 of
390). Aligned on that lag:

| segment (emulated ms) | windows that differ | where (ms into the segment) | RMS stock / custom |
|---|---|---|---|
| setup, 0-24751 | 0 (identical, unaligned) | | |
| play, toggled off, 24751-30351 | 6 | **+0, +100**: step 1, loop 1 | 1866 / **0**, 191 / **0** |
| | | **+4900, +5000**: step 1, loop 3 | 1867 / **0**, 179 / **0** |
| | | +900, +1000 (step 7) | 736 / 736, diff RMS < 0.05 |
| play, toggled on, 32551-38151 | 3 | **+2400..+2600**: step 1, loop 2 | **0** / 1756, 0 / 658, 0 / 16 |

So with the trig off, the two step-1 hits stock plays are gone and nothing
else changes (the +900 windows differ by rounding only). Back on, it plays
again, at the same times as stock, plus once on loop 2, where stock's
condition 30 skips it: that is the dropped condition, not the toggle. The
screens: every snap is pixel-identical (the frame times part at 1.7 s).

![envelopes: off stock, off custom, on stock, on custom; a tick per 16th](phase1/ab-envelope.png)

## Open [O]

- What the step-fire calls for step 1 *while stopped* are: STOP makes one
  (stock and custom), and the toggle back on, made while stopped, four. None
  of them sounds. And the step that starts PLAY does not pass through
  0x4006f52e (the hook misses it, yet it sounds): it is fired another way.
- What trig conditions 30 and 31 are called on the unit. By ear they sound
  on odd and even loops (1:2 and 2:2?).
- Whether the unit also drops the trig condition on a re-set trig (it does
  in the emulator, on the same code).
- What override bit 0x2000 is on the factory pattern's step 1.
- Hardware: calling `setTrig` from `ev_key` while the sequencer runs. It is
  the same task the stock grid handler uses.

## Sounding setup

The emulated +Drive has no `/factory` samples, so the factory pattern plays
silence. This puts our own sample on the card, in the project and on track 1.

1. **The sample.** `tools/make_sounding.py` writes `burst220.wav`: 150 ms of
   220 Hz, 48 kHz 16-bit mono, a 1 ms attack and a 40 ms exponential decay.
   Generated in Python; no third-party audio anywhere.
2. **The card** (`scripts/make-sounding.sh SYX OUT_DIR`). It finds a settled
   fwcheck work folder of the same `.syx` under `out/` (or runs fwcheck once
   to make one), copies it sparsely to OUT_DIR, adds the sample to
   `/incoming` with digiemu's `emu.samples` (what the app's LOAD SAMPLES
   does), and calls `emu.bootstrap.first_run`. The card changed, so it
   rebuilds from the cold boot, where the firmware indexes the card: ladder,
   intro and settle, about 30 s here. [V] the browser lists `burst220` in
   `/incoming`.
3. **The project** (`tests/sounding-setup.keys`, 24 emulated s, a prefix to
   concatenate before any script): GLOBAL, DOWN, YES (SAMPLES browser),
   DOWN, YES (`/incoming`), RIGHT, YES (SELECT ALL), DOWN, DOWN, YES (LOAD
   TO PROJ), YES (confirm: "1 SAMPLE LOADED"), NO ×3, then FLTR, SRC, turn D
   (the slot list opens at track 1's slot 37, empty), hold UP 8 s (to
   0:OFF), DOWN (1:burst220), YES. Turning D does not move in the list; UP
   and DOWN do.

| loaded | slot list | track 1, SAMP 1 |
|---|---|---|
| ![](phase1/sounding-loaded.png) | ![](phase1/sounding-slot-list.png) | ![](phase1/sounding-ready.png) |

**[V] Stock now plays track 1, on its trigs.** PLAY for 5 s after the
setup: the onsets (5 ms RMS windows) fall at 0, 6, 7, 8, 11, 14, 19, 22,
23, 24, 27, 29, 32 sixteenths (153 ms) after PLAY, peak 5127. Track 1's
trigs are steps 0, 3, 6, 7, 8, 11, 13, 14 (the step words), with
condition 30 on 0 and 14 and 31 on 3 and 13: loop 1 plays 0 6 7 8 11 14,
loop 2 plays 3 6 7 8 11 13 (16 + 3 = 19, ..., 16 + 13 = 29). Every onset is
a trig and every trig sounds when its condition says. The other tracks
still point at missing factory samples and stay silent, so the audio is
track 1 alone.

```bash
py=ref/digiemumac/.venv/bin/python
scripts/make-sounding.sh firmware/Digitakt_OS1.54.syx out/sounding/stock
scripts/make-sounding.sh out/dt154-trig1-toggle.syx out/sounding/t1tog
cat tests/sounding-setup.keys tests/trig1-toggle-sounding.keys > out/sounding/ab.keys
$py tools/snapcompare.py out/sounding/stock out/sounding/t1tog out/sounding/ab.keys out/sounding/ab  # ~2.5 min
$py tools/abaudio.py out/sounding/ab play-off:24751:30351 play-on:32551:38151 \
    --png docs/findings/phase1/ab-envelope.png \
    --wav docs/findings/phase1/off-0to1500:play-off:0:1500 \
    --wav docs/findings/phase1/on-2000to3000:play-on:2000:3000
# the step-fire count, one folder at a time (~1 min each)
$py tools/stepfire.py out/sounding/stock out/sounding/fires-stock.json tests/sounding-setup.keys tests/trig1-toggle-sounding.keys
$py tools/stepfire.py out/sounding/t1tog out/sounding/fires-t1tog.json tests/sounding-setup.keys tests/trig1-toggle-sounding.keys
# any script on one folder: PNG per snap, audio.wav, RMS per 0.25 s
$py tools/runkeys.py out/sounding/stock out/sounding/run tests/sounding-setup.keys MORE.keys
```

The segment times passed to `abaudio.py` are the marks `snapcompare.py`
reports for `toggled-off`, `toggled-on` and so on: a different prefix moves
them.
