# Live Euclid on the Digitone mk1: a step-fire gate (OS 1.43, ported to 1.44)

Status: **the live gate works in the emulator (1.43)**: a jsr site in the step
fire both fires steps with no stored trig and skips steps that have one,
from a mask in mod RAM. Prototype: `mods/live-euclid-proto` (id `leproto`).
Tags:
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
| **notes** (up to 8) | **+0x1c0 + 8·step + i**, byte 0 = note, 1..7 = more notes (0 = none) | loop 0x40094604..0x40094630 (a1 = track_t + 8·step, set at **0x400945fe**) | list on the stack (sp+60, count d6), copied to event +0x18.. (count at +20) at 0x400947dc |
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

## 3. The first step after PLAY: prepared at STOP [V]

The step fire runs one step ahead: at PLAY the first call is for step 1
(stock, track 1: entries at +0, +175, ... ms for steps 1, 2, ...), and step
0 of the next PLAY is built **at STOP** (an entry and a pass for step 0 at
the STOP tap, in every run, stock and mod). A read watch on track 1's step
words over PLAY start saw no read at all: the event PLAY plays first was
built earlier, through the same function, so **the gate covers it** — with
the mask as it was at STOP (or at the last re-arm).

Re-arm: `0x40094bc2(int track)` (1.44 `0x40094be2`) [D]: t ≤ 7 rebuilds
track t's next event, anything else (−1) all eight. The stop path
(0x40094eea) and pattern load (0x40094f36) call it with −1; UI code calls it
for one track (0x40024626, 0x40025c10, 0x40047eca/0x40047f0e) — which is why
a trig edit while stopped shows one fire. **A mask change while stopped
must be followed by a re-arm of that track** (from ev_tick, as the UI does;
[O] not built or tested), or the first step of the next PLAY follows the old
mask. While playing, no re-arm is needed: the next step reads the new mask.
At power-on the prepared step-0 events predate the mod's first ev_tick
(harmless in the prototype: step 0 is on in both).

## 4. The prototype: `mods/live-euclid-proto` (leproto 0.2)

Track 1 (t = 0) plays E(5,16) (`gen_euclid(5,16)` from src/gen.c, repeated
over 64 steps) whatever its stored trigs say; other tracks untouched. Masks:
`u32 leproto_mask[8][2]` (bit s of word s>>5 = step s) and `leproto_on`
(bit t = track gated), in .bss, written once from ev_tick; the hooks only
test a bit.

Three jsr sites, each 6 bytes over whole instructions (no core site nearby):

| 1.43 | 1.44 | stock | routine: displaced work, then |
|---|---|---|---|
| 0x40094560 | 0x40094580 | `move.w (a3,d0.l*2),d0; and.l d0,d1` | `leproto_gate`: bit 0 of the word := mask bit (gated track), d1 = word & 3. The stock `move ccr / bne / tst / beq` that follow then fire or skip |
| 0x400945d2 | 0x400945f2 | `add.l d3,d2; move.w (a3,d2.l*2),d2` | `leproto_word`: the same change on the second read, so the event is a note trig |
| 0x400945fe | 0x4009461e | `lea (a3,d0.l),a1; clr.l d0` | `leproto_notes`: a forced fire (no stored note trig) reads its note list from a mod buffer: {track default note +0x3c0, 0...} |

Each keeps every register the stock code still uses (d0/d1 are the only
outputs; a0 is saved). Mask off clears bit 0 only, so a stored lock (trigless)
trig still fires as one. Bit 2 (unknown) still blocks. The 1.44 sites have
the same stock bytes [D: built and linted for 1.44 with core 2.0a-os1.44;
1.44 does not settle in digiemu].

Interrupt level (the sequencer ISR 0x40095518): the routines call nothing,
take no lock, touch only their own .bss and the pattern data the stock code
already reads. Mask words are aligned 32-bit stores from the UI task, read
once per step: a change lands between steps. A 64-step mask is two words, so
an update can mix old and new halves for one step [O: double-buffer + index
flip if that matters]. Do not call gen_* or firmware routines from the hook.

## 5. Evidence (emulator, 1.43, factory pattern A01) [V]

`tests/live-euclid.keys`: PLAY 5 s, STOP, PLAY 3 s, STOP.
`tools/gatefire.py` hooks the step fire past the test (0x40094574), at entry
(0x400944fe) and where the event is built (0x400947ea: notes at event+0x18,
velocity sp+48, length index a4). Both builds settled by fwcheck (`run FAIL`
is only stock's documented 0x12a read).

Track 1's stored trigs: steps 0, 6, 16, 28 (words 0x0001; 0x0010 = swing
steps), notes 86/84/91, empty steps have note byte −1 and velocity, length
and condition −1. Track defaults (+0x3c0..2): note 60, velocity 100, length 14.

| track 1 (t=0) | stock | leproto |
|---|---|---|
| PLAY 1, steps passing the gate | 6 16 28 (+0 at STOP) | **4 7 10 13 16 20 23 26 29** (+0 at STOP) |
| PLAY 2 | 6 16 (+0) | **4 7 10 13 16 20** (+0) |
| events | 7 | 17: every forced one note 60, vel 100, len 14 (the defaults); 16 and 0 keep their stored note 91 / 86 and locks |

The numbers are from leproto 0.1 (inline generator); 0.2 (gen_euclid from
src/gen.c, same asm) was settled again and gives the same 17 track-1 events,
note for note. Every leproto fire is ≡ {0, 4, 7, 10, 13} (mod 16) = E(5,16); stored 6 and
28 are skipped. Tracks 2-4, same runs without solo: identical passing steps
(track 4: 8 16 30 0 8 16 0 on both; ≤ 6 ms apart, the PLAY-latch jitter),
identical events, and 53 step-fire entries per track on both.

Audio (`SOLO=0`: the emulator skips tracks 2-4 at the test on both builds):
track 1's sound is a long pad, so plain onsets are unclear; but forced fires
play note 60 and the stored ones 84-91, so the 261.6 Hz energy (Goertzel,
40 ms) tells them apart: mean level after the first 1.5 s, stock 4.4 / mod
98.2 (PLAY 1) and 4.6 / 114.7 (PLAY 2), and every forced fire is followed by
a rise 2-9x the mean rise ~500 ms later (the pad's attack).

![note-60 energy: PLAY 1 stock, mod; PLAY 2 stock, mod (shared scale per pair); ticks = track-1 events](live/envelope.png)

No screen change (the mod draws nothing).

## 6. CPU [D: static, emu/cftiming tables]

Per call, from `emu.cftiming.static_cost` over the routines' own bytes, plus
jsr and 1-9 cycles per branch/rts (predicted/mispredicted):

| path | cycles |
|---|---|
| gate, ungated track | 24-48 |
| gate, gated, mask on/off | 40-75 |
| word (fired steps only) | 47-79 |
| notes: forced / stored note trig / lock trig | 36-68 / 26-58 / 9-25 |

Worst per fired step ≈ 220 cycles (< 1 µs at 250 MHz); per step per track
the gate alone is ≤ 75. Four synth tracks at ~6 steps/s: ~6k cycles/s
(0.002 %). Worst burst (4 tracks on one tick) ≈ 0.9k cycles ≈ 3.5 µs inside
the sequencer ISR. The fwcheck timing run (render margin vs stock) was not
run [O]; at this size it would not show above noise.

## 7. Pitch and velocity for later mods

- Notes: point a1 at 0x400945fe (above) for any step, not only forced ones:
  up to 8 notes, byte 0 the note, 0 ends the list. Shift-register melodies
  write that buffer from the hook's own state (per step, interrupt level) or
  from ev_tick ahead of time.
- Velocity: 0x400947ea `move.l sp@(48),d0; moveq #1,d1` (1.44 0x4009480a),
  d0 = velocity [D, not built]. Length: a4 at 0x400947f6 (table index) [D].

## Open

- [O] Re-arm after a mask change while stopped (0x40094bc2(t)), from ev_tick.
- [O] Bit 2 of the step word (blocks a fire).
- [O] MIDI tracks: the same test at 0x40094906 (1.44 0x40094926), registers
  a2 = pattern, d2 = step; the fire path differs. Not built.
- [O] Timing run; hardware; 1.44 at run time.

## Reproduce

```bash
TARGET=dn143 scripts/build-mod.sh live-euclid-proto   # and TARGET=dn1 for 1.44
(cd ref/digiemumac && .venv/bin/python -m emu.fwcheck ../../out/dn143-live-euclid-proto.syx \
   --out ../../out/check-leproto2 --script ../../tests/live-euclid.keys --no-timing)
py=ref/digiemumac/.venv/bin/python
SOLO=0 $py tools/gatefire.py out/check-dn143/work/build/dn1-c5a54cc05b /tmp/x/stock tests/live-euclid.keys
SOLO=0 $py tools/gatefire.py out/check-leproto2/work/build/dn1-*/ /tmp/x/mod tests/live-euclid.keys
```
