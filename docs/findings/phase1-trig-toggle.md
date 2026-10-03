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
- **[V] The audio check is vacuous for now.** Stock and custom both record
  pure silence (RMS 0 for 10.4 s) while the transport plays: the card has
  no factory samples. "Audio identical" in fwcheck output means nothing
  until our own sample is loaded.

## Open [O]

- That the toggled trig *plays*: needs a sounding setup (our WAV on the
  card, loaded into the project, on track 1), or a count of the step-fire
  path for step 1 of track 1 during PLAY.
- What override bit 0x2000 is on the factory pattern's step 1.
- Hardware: calling `setTrig` from `ev_key` while the sequencer runs. It is
  the same task the stock grid handler uses.
