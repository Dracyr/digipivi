# The Digitakt mk1's step fire, for seq-events (OS 1.54 and 1.53)

Where seq-events would hook the Digitakt mk1's fire, stage for stage as on the Digitone
(pvbase.s, seq-events-dn1), and what its API must abstract. Tags as AGENTS.md: [V] two
independent checks, [D] read once, [O] open.

Images: `emu.extract` of the stock 1.54 and 1.53 `.syx`; main OS sha256 `5c58bf9e…` and
`4b47a950…`, as elekloader's profile has them; in the gitignored `out/`. Evidence:
disassembly, and code hooks at every site in digiemu on stock 1.54's settled first boot
(`emu.fwcheck`), the factory pattern played 3 s, once as it is and once with trigs written on
track 9 (MIDI): steps 0, 4, 8, 12, note 2 = +4 at step 4.

## The fires

| what | 1.54 = 1.53 | tag |
|---|---|---|
| audio-track fire `(t, pattern_t*, ?, step, event or 0, &time)` | `0x4006f4be` | [V] |
| MIDI-track fire, the same arguments | `0x4006f846` | [V] |
| the tick ISR's calls: audio for t ≤ 7, MIDI for t 8-15; the step from the track's playhead byte; the pattern from `0x4199ec38` (current) or `0x4199ec40` (the next, at a switch) | `0x4007099c`, `0x400709b0` | [V] code; [D] which pattern when |
| re-arm `void (int t)`: prepares each track's first step while stopped, t > 15 all 16 (the Digitone's `REARM_AT` with 7 and 8) | `0x4006fb82` | [V] code, and a call seen with 0xffffffff |

Audio fire registers: d5 = t, a3 = pattern_t, d3 = 911 t, d4 = step, a2 = the event (arg 5,
or one allocated), a4 = the note, a5 = the lock list. MIDI fire: d6 = t, a2 = pattern_t,
d3 = 911 t, d4 = step, a3 = the event.

## Sites (15, as the Digitone's)

Each covers whole instructions, no branch lands inside one [V: every branch target in the
two fires listed], and each ran in the emulator where the Digitone's does: the step load and
trig test at every step of every track (176 calls each in 3 s, 8 tracks), the second read,
notes, locks and velocity only for steps that fire, the condition also for steps whose
condition fails. 1.53: the same bytes at the same addresses; the fire region
(`0x4006f46e-0x4006fd86`, 2328 bytes) differs only in absolute addresses inside it.

| site | 1.54 = 1.53 | over | in, at the site | DN 1.44 |
|---|---|---|---|---|
| sread | `0x4006f4dc` | `move.l 76(sp),d4; movea.l 80(sp),a2` (8) | d5 t; 76(sp) step | 0x40094532 |
| gate | `0x4006f51a` | `move.w (a3,d0.l),d0; and.l d0,d1` | d0 = 2 step + 911 t; d1 = 1 | 0x40094580 |
| scond | `0x4006f564` | `lea 16(sp),sp; tst.l d0` (after 0x400ead38) | d0 0 passes | 0x400945d4 |
| sprob | `0x4006f56e` | `mvs.b 908(a0),d0; move.l d0,-(sp)` | a0 = track_t; +0x38c probability | 0x400945de |
| word | `0x4006f582` | `add.l d3,d2; move.w (a3,d2.l),d1` | d2 = 2 step | 0x400945f2 |
| notes | `0x4006f5be` | `lea (a3,d3.l),a0; moveq #-1,d6` | a4 = the note; d2 bit 16 set when locked | 0x4009461e |
| slocks | `0x4006f750` | `move.l #1500,d0` (after the resolve 0x4006f46e) | a5 = the list, or 0 | 0x400947ce |
| svel | `0x4006f772` | `move.l 48(sp),d0; adda.l d4,a3` | d0 = velocity | 0x4009480a |
| mread | `0x4006f864` | `move.l 84(sp),d4; movea.l 88(sp),a3` (8) | d6 t | 0x400948d4 |
| mgate | `0x4006f8a4` | `move.w (a2,d0.l),d0; and.l d0,d1` | as gate | 0x40094926 |
| mcond | `0x4006f8ee` | `lea 16(sp),sp; tst.l d0` | as scond | 0x4009497a |
| mprob | `0x4006f8f8` | `mvs.b 908(a0),d1; move.l d1,-(sp)` | as sprob | 0x40094984 |
| mword | `0x4006f90c` | `add.l d3,d2; move.w (a2,d2.l),d2` | as word | 0x4009499c |
| mnotes | `0x4006f98a` | `lea (a2,d3.l),a0; moveq #-1,d1` | d7 notes as longs at 52(sp) | 0x400949c4 |
| mvel | `0x4006f9a6` | `lea (a2,d3.l),a0; moveq #-1,d1` | a5 = velocity | 0x40094bc2 |

Seen in the run [V]: `notes` gave track 5 (index 4) 67, 60, 63, 62 at its steps; `mnotes`
gave `[60, 64]` at track 9's step 4 and `[60]` elsewhere; `svel` and `mvel` 100;
`sprob`/`mprob` 100; `scond` 1 on a failing condition.

What the fires call, moved in 1.53, each the same code there [V: port143.py, or the two
listings compared]: `0x400ead38` -> `0x400eab10` (trig condition), `0x400eacf0` ->
`0x400eaac8` (probability), `0x400ee25e` -> `0x400ee036`, `0x400ee20e` -> `0x400edfe6`,
`0x400e0c3c` -> `0x400e0a14`, `0x400e0cb0` -> `0x400e0a88` (-0x228); tables `0x4018ed20` ->
`0x4018ea20`, `0x40191590` -> `0x40191290` (-0x300); DDR RAM -0x1000 (`0x4199ec38` ->
`0x4199dc38`, as dt1-154-sequencer.md's transport and step words).

**No overlap** [V]: core 2.1/3.0's 39 sites and machine-pages' 20, on 1.53 and 1.54, are all
outside `0x4006e000-0x40071500`. The shop's other Digitakt machine mods [O]: not checked.

## What the API must abstract

| | Digitone mk1 | Digitakt mk1 | tag |
|---|---|---|---|
| tracks | 4 synth + 4 MIDI | 8 audio (0-7) + 8 MIDI (8-15) | [V] |
| notes a step plays | 8: note, then intervals (0 none) | audio: 1 (a4), from note lock 1 (+0x280) or NOTE (+0x384); MIDI: up to 4, note 1 absolute, locks 2-4 relative to it with 64 = none, gathered as absolute longs, count in d7 | [V] |
| a generated trig's note | NOTE | NOTE (+0x384): an empty step's note lock is not -1 (60 seen), so the owner must not read it | [V] |
| fires at all | step word bit 0 | bit 0, and not bit 2 (0x0004): the trig test moves the word to CCR and branches on Z | [D]; no 0x0004 in the factory pattern |
| lock trig | word bit 1 | no bit of its own: bit 0 with the SYN trig (0x80, or the track default 0x382 unless 0x800 overrides) clear, as FUNC + trig writes 0x6801 | [D] dt1-154-sequencer.md |
| other per-trig bits | none | SYN, FLTR, LFO trig 0x80/0x200/0x400 with overrides 0x800/0x2000/0x4000 | [D] |
| lock slots | 79 | 53 (`moveq #53` in the resolve) | [V] |
| the lock list at the fire | count +8, {u16 slot, s16 value} from +0x14, 8 apart | audio: the same | [V] |
| MIDI locks | none at the fire | a CC list, count +0, pairs from +8, 4 apart (`0x4006f7fa`) | [D] |
| velocity | 0-127, lock or default | the same: lock +0x080 (-1 none) or +0x380 | [V] |
| length | per track or the master | per track +0x388 in per-track mode (PatternSettings +0x19 = 1), else +0x14 | [D] |
| keyboard scale and root | +0x3ce, +0x3cb | none found in track_t | [O] |
| pattern pointer | `0x4138f214` (1.44) | `0x4199ec38`, the next `0x4199ec40` | [V] / [D] |

**Gaps in upstream.md's seq.h:**

1. `SQ_NOTES` 4 on the Digitakt, and the audio tracks play one: `notes[1..]` mean nothing
   there. The owner converts MIDI's relative locks; a chord on an audio track cannot be said.
2. `SQ_LOCK` maps to "bit 0 with no SYN trig" on the Digitakt; setting `SQ_TRIG` must also
   make the SYN trig effective (0x80 with its override 0x800). The FLTR and LFO trig bits have
   no place in the API: keep them as stored.
3. `sq_track_info`'s `root`/`scale` have no Digitakt source: the API needs a "none" (scale -1
   and root 0, or a flag).
4. At a pattern switch the fire may read the next pattern (`0x4199ec40`), while a live read of
   the current pattern gives the old one's facts for that step. Whether the Digitone does the
   same [O].
5. Bit 2 (0x0004) vetoes a fire before any handler sees it [D]: a limit, below.

## Limits (for seq-events' docs)

- **A step whose word has 0x0004 set does not fire on the Digitakt mk1, whatever a handler
  answers.** The trig test moves the word to the condition codes and skips the step on that bit
  before it tests the trig bit; the handlers' answer is the word's bits 0-1, which cannot undo
  it. What sets 0x0004 is not known [O]: no step of the factory pattern has it.
- **An audio track plays one note**: `notes[1..]` are ignored there. A changed note is applied
  as a locked one (the fire's bit 16 set) [O: heard].
- **A lock trig is a trig without the SYN trig**: turning one into the other changes the SYN
  trig's override on that step's fired copy (never the stored pattern); the FLTR and LFO trigs
  stay as stored.

## The port (elekloader seq-events, b471ed5)

`mods/seq-events-dt1`: these sites with the shared seq.c. Run in digiemu (1.54, the factory pattern
4 s, track 9 given MIDI trigs and a chord; fires recorded at the fires' ends, `0x4006f7ee` and
`0x4006fb72`, the event's track at +8: the audio fire's d5 is no longer the track there):

- [V] seq-events alone: the 54 fires (track, step, notes, velocity) of core alone.
- [V] EUCLID on track 1: its pulses fire; T1's steps 0 and 13 hold trig conditions 30 and 31,
  which fail with core alone too. The steps it adds play NOTE: with NOTE set to 62 they play 62,
  where their stale note locks hold 60.
- [V] A test mod's handlers: track 1's notes (generated 72, an effect +12), track 9's chord
  `[60, 64]` -> `[72, 76]`, velocity 50 on tracks 5 and 9, a lock (slot 5) added beside a step's
  own in the audio lock list, slot 60 dropped.
- [D] The pattern at a switch: the layer keeps each track's fire pattern and serves a track's facts
  from it while it is the next pattern (`0x4199ec40`); not run through a switch.

The trig mapping needs the track's default SYN trig without a track argument: the sites and
`dev_step_word` OR it in as bit 20, above the 16 bits the fire gets back.

## Open [O]

- What bit 0x0004 is (dt1-154-sequencer.md lists it as unknown); set it on a step and watch.
- The fire's arguments 3 (`0x4199ec44`) and 5.
- A 1.53 run in the emulator (the sites rest on the same bytes at the same addresses).
- The other Digitakt mods in the shop: whether any patches the fire.
