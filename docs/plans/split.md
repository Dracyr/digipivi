# Plan: split leuclid into pvbase, pveuclid (rhythm) and pvturing (pitch)

Status: plan (2026-10-05); steps 1-2 done (2026-10-06, see "Order of work"). PV: worth doing; the parts must keep
working together: generated trigs get the register's pitch, and set trigs
(with their p-locks) stay distinct from overlaid ones.

## Why

- The pitch side (shift register + quantizer) is useful on plain sequences
  without the Euclidean generator; the generator without the melody.
- Smaller units with explicit interfaces: easier to test, version and port.
- A side effect worth having anyway: the rhythm no longer rebuilds when the
  register changes (PROB, SEED, KILL).

## Constraints (checked)

- **One owner per patch point.** elekloader refuses two mods touching the
  same bytes (FORMAT.md "Checks"). Our five: the step-word test (gate,
  0x40094580; also the **step clock**: it runs for every step of every synth
  track, firing or not), the fire path's second read (0x400945f2), the note
  choice (0x4009461e; only for steps that fire), the trig-LED test
  (0x40048954) and the key-LED frame (0x40018332).
- **Tables.** Any mod may declare a table (`collections`) and others add
  entries (`contribute`); entries are sorted by order, then mod id, and end
  in a zero entry; the table is `NAME` and its count `NAME_n`. An empty table
  = nobody provides it.
- **Weak imports** resolve to `core_zero`, 16 bytes of zeros: never read an
  array through one. Optional interfaces therefore go through tables of
  pointers to small descriptors (null-terminated), not weak arrays.
- **Interrupt level.** The gate and the note choice run in the sequencer's
  interrupt: lookups and a few operations only, no firmware calls; all
  building happens ahead in the UI task (`ev_tick`), double-buffered by loop.
- **Unicorn**: every mod's build runs `tools/ucbug.py` (seqpage09.md).

## Shape: three mods

| mod (working name) | owns | provides |
|---|---|---|
| **pvbase** (required by both) | the 3 step-fire sites, offered as the events `ev_step_gate` / `ev_step_note` (shaped as core events: see "Upstream"); the step clock (per track: last step, loop parity); the key-LED frame; the page frame (open/close, keys, encoders, section LEDs, draw dispatch, Mod Menu entry); the Unicorn-safe helpers (`gen_low`) | the two events; table `pv_sections` (page sections); the clock as exported data |
| **pveuclid** (rhythm) | the trig-LED site (blue/half red); EUCLID and PART sections; freeze; its project data | a gate entry; a "rhythm" descriptor: display mask, hits, part rows, generated mask |
| **pvturing** (pitch: register + quantizer) | SHIFT REG, QUANTIZER and VIEW sections; KILL; its project data | a note entry; a "register" descriptor: bits per step for this loop and the next, notes per step, length, change counter |

Without pvbase neither loads (`requires`). With pvbase alone: the page with
no sections (or no Mod Menu entry). Any combination of the other two works:

| installed | behaviour |
|---|---|
| base + rhythm | generated trigs play the track's NOTE (today's PTCH OFF); SRC SR shows "-" |
| base + pitch | every trig is a set trig: the register melody on plain sequences (modes: off / all trigs) |
| all three | as today: PTCH OFF / generated only / all trigs (TRIG / REPL), SRC SR available |

## Interfaces

**Clock (pvbase, exported data).** Per synth track: `last` step,
`parity` (flips on a wrap), the track length the clock assumes. The gate site
updates it (today's `live_gate` parity/last logic, moved). Both engines key
their double buffers by this parity, so they always agree on which loop is
current. Engines catch up from it in their own `ev_tick` (today's `catch_up`).

**Gate (event `ev_step_gate`; the rhythm subscribes).** At the step-word
test, pvbase calls each handler `int gate(t, step, first, word)` in order
until one returns other than -1: -1 (leave the stored trig), 0, 1, as
today's `live_gate`. pvbase records per track whether this step fires
*because of* a handler: `generated = decision == 1 && !(word & 1)`.

**Note (event `ev_step_note`; pitch subscribes).** At the note choice,
pvbase calls each handler `note(t, step, word, generated, track_t*)` until
one returns an 8-note list (0 = stock notes; today's `le_notes_for`). `generated` is what lets pitch treat overlaid trigs
differently from set ones (and keep set trigs' notes and p-locks), without
importing anything from the rhythm mod.

**Register descriptor (pitch; reached through a table, null if absent).**
`bits[t][2][64]` (the register as each step plays, per loop buffer by clock
parity), `notes[t][2][64]`, `len[t]`, `gen` (bumped on any change). The pitch
mod precomputes both loops in its `ev_tick`, as `rebuild` does today for the
notes, so the rest of the loop and the next are always ready.

**SR parts at the gate (rhythm).** Today SR parts are folded into the
prebuilt mask, so a PROB/SEED change rebuilds the rhythm. Instead the rhythm
prebuilds each part's row for non-SR parts only; at the gate, for a track
with an SR part, it reads the register bit at the part's tap from
`bits[t][parity][step]` and runs the logic chain for that one step (<= 4
parts: a few dozen instructions). Display (LEDs, pattern view, DENS hits,
freeze) composes the same per frame from the descriptor's predicted bits:
never stale, no cross-mod rebuild. Without the pitch mod, SR parts are off.

**Rhythm descriptor (rhythm; through a table).** For VIEW and freeze notes:
`display_mask(t)`, `generated(t)`. The pitch mod's VIEW shows the loop when
present.

**Sections (`pv_sections` table).** Each entry: page key (TRIG..LFO), name,
8 slots (name, format, get/set callbacks, applies()), `draw(bmp)`,
key/encoder hooks (FUNC + EUCL off, KILL, E-H resets), whether it redraws per
step. Today's `seqpage.c` becomes the frame plus generic slot code; the
`bound[][]` tables move into the mods as section descriptors.

## Saved settings

- Today one 'LEUC' block (v2, both halves). Split: rhythm keeps 'LEUC' (v3:
  its fields only), pitch gets its own tag. Both stay project-level until the
  per-pattern research (docs/findings/dn1-pattern-storage.md, in progress)
  says otherwise; each mod keeps its fields behind one pack/unpack so the
  storage can change later.
- **No compatibility** (PV, 2026-10-05: only run in the emulator so far):
  old blocks are not read; the v1/v2 loaders and their defaults go; each
  mod starts a fresh version-1 block of its own tag.

## Per-pattern settings (pvbase service, later)

Research: docs/findings/dn1-pattern-storage.md. The RAM pattern has no free
bytes; the saved pattern/kit do (187 B after PatternSettings, 128 B in lock
column 79, 242 B per kit), never touched by stock 1.44, but stock saves
zeros there and never reads them, so a mod must write after a pattern save
and read after a pattern load.

- **`pv_patdata` (pvbase)**: pvbase owns the per-pattern converter hooks
  (save 0x400091a0, load 0x40009022 exits; FUNC+NO: index from the pattern_t
  pointer) and pattern copy/paste (0x4002882a / 0x40028012, RAM memcpy).
  Mods contribute descriptors shaped as `core_projdata`'s: tag, size, RAM
  data, `loaded(found)`. pvbase packs the blocks into the free areas behind
  a small directory (tag, size); zeros (stock, or a mod absent) = none, the
  mod starts from its defaults. Copy/paste carries the blocks.
- **Seeds**: pvbase keeps a project seed (u16, rolled once per project) in
  its project block; per pattern each track stores an 8-bit variation (SEED
  on the page; rolled at the first EUCL on so patterns differ);
  `pv_seed(track, variation)` = a hash of (project seed, track, variation).
  Copies play the same register; a pattern moved to another project does
  not (another project seed).
- **Packing** at the page's step sizes (DENS/CLUS/PROB by 8, part DENS/CLUS
  by 8, LEN weight by 64, RNGE in octaves): ~26 B per track (~18 rhythm,
  ~8 pitch with the 8-bit variation), ~104 B per pattern for 4 tracks, ~208
  for 8 (MIDI tracks later: their own step fire, 0x400948c0). A version
  byte per record.
- **Upstream**: with the step events, a candidate for core-dn1 as
  `core_patdata`; pvbase would then shrink to the page frame.

## Order of work (each step shippable, the suite green at each)

Status (2026-10-06): steps 1 and 2 done (docs/findings/split.md); the
suite is `make emu` (goldens per feature + model checks, release build).

1. **Refactor inside the one mod, no behaviour change.** Split `live.c` into
   `clock` (gate parity/last), `rhythm` (parts, masks, rows, freeze snapshot)
   and `register` (register + contour lookahead, notes); the gate evaluates SR
   parts per step from the register's bits; the rhythm stops rebuilding on
   register changes. Oracle: `tools/live_ref.py` (the combined model) must
   still match every step and note of the 1500 scenarios; plus a profile of
   the gate (interrupt cost) and of a PROB turn (should drop to the
   register's rebuild alone).
2. **Page frame + section descriptors**, still one mod. Screens unchanged
   (compare PNGs with today's per script).
3. **Spike: a table across two mods.** A minimal pair of test mods (one
   declares a table and calls its entries at a site, the other contributes)
   through `scripts/build-mod.sh` and fwcheck: confirms ordering, the empty
   table, exports/imports as we intend before moving real code.
4. **Split the build**: three `mod.json`, the sites, tables and exports;
   `build-mod.sh` building a set (`--with`), `mk-test-mods.py` variants per
   mod; project data split (fresh blocks, no migration).
5. **Verify every combination**: host tests per engine (rhythm vs
   `parts_ref`, register vs `pitch_ref`) and combined vs `live_ref`;
   emulator: livecheck, srcheck (--pitch/--repl), freezecheck, trigcheck,
   arpprobe, ledsnap for base+rhythm, base+pitch, all three; screens.
6. **Docs and versions**: findings, AGENTS.md, mod descriptions; versions
   (pvbase 1.0, pveuclid 0.10 continuing leuclid, pvturing 0.1, or as PV prefers).

## Risks and open points

- Interrupt cost of per-step SR evaluation: measure in step 1 (expected
  tens of instructions; today's gate executes ~90-190 bytes of code per call,
  measured in the CLUS-lag profile).
- `ev_tick` order: register before rhythm (`order`), so a wrap's buffers are
  built in order; the clock parity makes the read side safe either way.
- VIEW needs both halves: it belongs to pitch and shows the rhythm's loop
  only when the rhythm descriptor is present.
- The c20 fallback (core 2.0a) has no project data or Mod Menu: drop it for
  the split, or keep it frozen at 0.9.
- **Upstream** (PV will open a PR or discussion): see below. pvbase
  implements the events exactly as proposed, so the switch is local to it.
- Per-pattern storage (in research) would change where each mod keeps its
  settings, not the split.

## Defaults taken (PV may change them)

- No save compatibility at all (PV). Names (PV): pvbase / pveuclid / pvturing. The c20 fallback stays
  frozen at 0.9.

## Upstream: step events for core-dn1 (draft for a PR or discussion)

**Problem.** Mods that change what the sequencer plays (generators,
probability, ratchets, melody) all need the same few instructions of the
synth-track step fire (1.44 0x4009451e). elekloader refuses two mods on the
same bytes, so today only one such mod can exist, and mods that should
cooperate (a rhythm generator and a melody generator) cannot be separate.

**Proposal.** core-dn1 owns those sites and offers two events, like
`ev_tick`, with mods subscribing as usual (`subscribe`). Both run at
interrupt level (the sequencer's step fire): handlers must be short and call
no firmware; this is new for core events and should be stated in the docs.

| event | site (1.44 / 1.43) | handler | result |
|---|---|---|---|
| `ev_step_gate` | the trig test's read of the step word, 0x40094580 / 0x40094560 (`move.w (a3,d0.l*2),d0; and.l d0,d1`), and the fire path's second read, 0x400945f2 / 0x400945d2 | `int fn(int track, int step, int first, unsigned word)`; `first` = 1 on the test's read, 0 on the second | -1 = no opinion; 0 = the step does not fire; 1 = it fires (bit 0 of the word set/cleared for the rest of the fire). The first handler (by order) not returning -1 decides. |
| `ev_step_note` | where the fire reads the step's 8 notes, 0x4009461e / 0x400945fe (`lea (a3,d0.l),a1; clr.l d0`) | `void *fn(int track, int step, unsigned word, int forced, const void *track_t)`; `forced` = a gate handler made it fire with no stored note trig | an 8-byte note list to play instead, or 0. The first non-zero wins. |

Optionally core exports, per synth track, the last step seen and a parity
that flips on each wrap (a smaller step than the last), so mods agree on
which loop is playing without each tracking it.

**Evidence and reference.** A working implementation (the sites, the
assembly that redoes the displaced instructions and keeps the registers the
stock code needs, the dispatch) is in this repo: mods/live-euclid/le.s and
src/live.c `live_gate`, verified in digiemu (docs/findings/live-euclid.md,
trig-combine.md, seqpage09.md; every evaluated step against a model). pvbase
will hold the same as a standalone mod with exactly these events, so mods
written against it work unchanged on a core that has them.
