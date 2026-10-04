# Live Euclid 0.1 on the Digitone mk1 (1.43 verified, 1.44 builds)

`mods/live-euclid` = `src/live.c` (engine) + `src/gen.c` (generators) +
`le.s` (the prototype's three step-fire sites, decisions in C) + `le.c`
(glue). `mods/live-euclid-test` is the same with track 1 preset to E(5,16).

## Verified [V]

- Host: `make test` (generators vs PV's pv.wtf code and DN2; the engine vs
  `tools/live_ref.py` at every step of 1500 scenarios).
- Emulator, 1.43 (`tests/live-euclid-v01.keys`, fires counted by
  `tools/dnfires.py` at the step-fire gate; steps 0-based):

| segment | track 1 fires | expected | track 4 |
|---|---|---|---|
| boot preset E(5,16) | 4 7 10 13 16 | E(5,16) = 0 4 7 10 13, repeated every 16 | 8 16 (as stock) |
| FUNC+RIGHT: pulses 6 | 19 22 24 27 30 32 35 | E(6,16) = 0 3 6 8 11 14, repeated | 30 32 (as stock) |
| STOP | step 0 prepared | as stock | as stock |

  Stock plays track 1 on 6, 16, 28, 32 over the same span. The pulses change
  is heard from the next step. Track 1 is 64 steps long in factory A01; the
  16-step pattern repeats over it (LEN = 16 in the test preset).

## Found on the way

- **ev_tick runs during boot.** The first build called the pattern/track
  methods from ev_tick and crashed the boot (a virtual call through a garbage
  Track pointer, pc 0). The glue now reads track lengths as data from the
  active pattern buffer (per-track length, or the master length unless the
  scale mode is per-track), range-checks every pointer, and makes no firmware
  call on the first build. [V]
- A struct assignment compiled to `memcpy`, which a mod does not have; the
  engine copies fields by hand. [V]
- `track_t + 0x3c0` is the default note (60), `+0x3c1` velocity, `+0x3c2`
  length; dn1_144.h had +0x3c0 as velocity. [V, live-euclid.md]

## Open [O]

- The first step after PLAY is prepared at STOP (or boot) and is not seen by
  the gate counter; a mask change while stopped re-arms the track
  (0x40094bc2(t)), not yet exercised in a test.
- The shift register's per-loop evolution in the emulator (host-tested only).
- MIDI tracks (5-8): not gated.
- 1.44: builds and lints; cannot be run (digiemu does not settle 1.44).
- CPU: no timed fwcheck run yet.

## 0.2: the part model (each track a full pv.wtf sequencer)

- Same emulator test, preset now boolean mode / part 1 / density 80/256
  (= 5 of 16), FUNC+RIGHT = density +16 (6 of 16): track 1 fires exactly as
  0.1 (4 7 10 13 16, then 19 22 24 27 30 32 35); track 4 as stock. [V]
- At STOP track 1's step 0 was prepared twice (stock: once): 0.2 reported
  every loop wrap as a mask change, so the glue re-armed the track while
  stopped. Now a wrap counts as a change only when the new mask differs
  (an evolving shift register). [V] Emulator re-check: step 0 prepared
  once at STOP, as stock; both play segments unchanged.

## 0.3: shift-register rhythm and pitch on the device [V]

`mods/live-euclid-srtest` / `-pitchtest`: track 1 hears part 2, whose
source is a 16-bit register (seed 12345, probability 128) over the 64-step
track; the pitch test also plays the register's contour melody (pv.wtf
defaults). `tools/srcheck.py` compares the emulator with `tools/live_ref.py`:

- rhythm: every loop fired exactly the model's steps, 3 full loops (each a
  different pattern) plus the one cut by STOP;
- pitch: 78 of 78 generated trigs played the model's note (stored-trig steps
  0 6 16 28 32 38 48 56 60 keep their own notes and are left out).
