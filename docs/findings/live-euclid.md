# Live Euclid on the Digitone mk1: a step-fire gate (OS 1.43, ported to 1.44)

Status: in progress (checkpoint; the emulator evidence is pending). Tags:
**[V]** verified two ways, **[D]** read once in disassembly, **[O]** open.
1.44 addresses: the whole step fire is the same code 0x20 higher in 1.44
(instruction by instruction, only three absolute operands differ: the table
0x401a8ec4 and the two condition/probability calls) [D].

## 1. The gate: the step fire's trig test

Synth-track step fire `0x400944fe` (1.44 `0x4009451e`), called from the
sequencer ISR at 0x40094d4e and 0x40095b28 for t ≤ 3. At the test: d4 =
track, d3 = step, a3 = pattern_t, d2 = 488·t, d0 = 488·t + step, d1 = 3.

| 1.43 | 1.44 | instruction | |
|---|---|---|---|
| 0x40094560 | 0x40094580 | `move.w (a3,d0.l*2),d0` | the step word |
| 0x40094564 | 0x40094584 | `and.l d0,d1` | d1 = word & 3 |
| 0x40094566 | 0x40094586 | `move.w d0,ccr` | Z := bit 2 of the word |
| 0x40094568 | 0x40094588 | `bne.s +6` | bit 2 clear: go on |
| 0x4009456a | 0x4009458a | `clr.l d0; bra.w return` | **skip** (also the target of five later skips) |
| 0x40094570 | 0x40094590 | `tst.w d1; beq.s skip` | no note/lock trig: skip |
| 0x40094574 | 0x40094594 | | first instruction past the test |

A step passes when `(word & 4) == 0 && (word & 3) != 0` [D]: bit 2 is a
third "do not fire" bit [O what sets it].

Then: condition (track+0x140+step, −1 = none, then the track probability
+0x3c8) [D], and **the fire path re-reads the stored word** at 0x400945d2
(1.44 0x400945f2): `add.l d3,d2; move.w (a3,d2.l*2),d2`. Bit 0 of that read
makes the event a note trig (`ori.l #0x30000`), and a note trig with no
valid note is dropped at 0x40094638 (`word & 1 && notes == 0` → skip). So a
gate that only fakes the first read cannot force a fire.

## 2. What a fire reads (all per step, track_t = pattern_t + 976·t) [D]

| what | where | read at (1.43) | into |
|---|---|---|---|
| step word | +0x000 + 2·step | 0x40094560, again 0x400945d4 | test; event flags d2 → event +40 |
| condition | +0x140 + step (−1: probability +0x3c8) | 0x40094588 / 0x400945be | 0x400fdab4 / 0x400fda6c decide |
| **notes** (up to 8) | **+0x1c0 + 8·step + i**, byte 0 = note, 1..7 = more notes (0 = none) | loop 0x40094604..0x40094630 (a1 = track_t + 8·step, set at **0x400945fe**) | list on the stack (sp+60, count d6), copied to event +18.. (count +20) at 0x400947dc |
| **velocity** | +0x080 + step, −1 → default +0x3c1 | 0x40094648 / 0x40094656 | sp+48 → event +16 (`<< 8`, word) at 0x40094808 |
| length | +0x0c0 + step, −1 → default +0x3c2 | 0x40094668 / 0x40094674 | a4 → table 0x401ac2c8[len+1] → event +52 |
| micro timing | +0x100 + step (and swing: step-word bit 4, 0x10, adds via 0x40093c24) | 0x400946fc | event delay (d7·1500) |
| p-locks | pattern_t + 0x1e80 + 10319·t | 0x400947a6 (`0x400944ac`) | event |

The step reset a new trig gets (`0x4003666c`) [D]: note byte 0 := track
default note +0x3c0 (or −1), bytes 1..7 := 0, velocity/length/condition := −1,
micro := 0, word &= ~0x6000. So +0x3c0 is the track's default note, +0x3c1
default velocity, +0x3c2 default length (the [D] guesses of the sequencer
findings, now read in the fire path).

**Pitch substitution site (shift-register melodies):** 0x400945fe (1.44
0x4009461e), `lea (a3,d0.l),a1; clr.l d0` (6 bytes, whole instructions).
Pointing a1 at `buffer − 0x1c0` makes the fire read up to 8 notes from a mod
buffer instead of the step's own. The prototype uses exactly this. A
velocity site: 0x400947ea `move.l sp@(48),d0; moveq #1,d1` (6 bytes), d0 =
the velocity (in the routine, sp+52) [D, not built].

(work in progress: the prototype and evidence follow)
