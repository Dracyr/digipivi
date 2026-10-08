# Plan: split leuclid into pvbase, pveuclid (rhythm) and pvturing (pitch)

Status: plan (2026-10-05); done (2026-10-06, see "Order of work"). PV: worth doing; the parts must keep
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

Status (2026-10-06): all six steps done (docs/findings/split.md); the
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

## Upstream: step-fire events for core-dn1 (draft for a PR or discussion)

Status (2026-10-08): elekloader is at core-dn1 3.0 (69707b3, unreleased;
2.3 a pre-release). Neither has a step-fire event; no core site and no
shop mod (digihealth 1.1, digitables 1.3, both 1.43 only) overlaps ours.
3.0's `fw_*` exports are data and routines, not sites: they cannot change
what the stock fire plays.

**Problem.** Mods that change what the sequencer plays (generators,
probability, ratchets, melody, performance effects) all need the same
instructions of the step fire. elekloader refuses two mods on one site, so
the first such mod locks out the rest, and mods that should cooperate (a
rhythm, a melody, effects over both) cannot be separate.

**Proposal.** One owner of the step fire offers it as events: either
core-dn1, like `ev_tick`, or a shared mod that owns the sites and declares
the tables, as machine-pages does on the Digitakt (core 3.0, #57,
`ev_render_voices`). pvbase is that mod today. Handlers run at interrupt
level (the sequencer's step fire): short, no firmware calls; new for core
events and to be stated in the docs.

Two kinds of event, tables sorted by `order`:

- **Decisions** (synth tracks 0-3; the first answer decides).
- **Filters** (every track: synth 0-3, MIDI 4-7; each handler gets what the
  one before returned, the first what the stock step and the decisions
  made). A filter wraps the decisions: generators answer for the step it
  reads, effects change what they decided.

| event | handler -> result | sites (1.44) |
|---|---|---|
| `ev_step_gate` | `int (t, step, first, word)` -> -1 no opinion, 0 no fire, 1 fire | 0x40094580 (trig test), 0x400945f2 (fire path) |
| `ev_step_note` | `const s8 *(t, step, word, generated, trk)` -> 8 notes, or 0 | 0x4009461e |
| `ev_fire_step` | `int (t, step, len)` -> the step to read | 0x40094532 synth, 0x400948d4 MIDI |
| `ev_fire_word` | `unsigned (t, step, first, word)` -> bits 0-1 (note, lock trig) | as `ev_step_gate`; MIDI 0x40094926, 0x4009499c |
| `ev_fire_cond` | `int (t, step, pass)` -> 1, 0, or -1 (the probability decides) | 0x400945d4, 0x400945de synth; 0x4009497a, 0x40094984 MIDI |
| `ev_fire_notes` | `const s8 *(t, step, notes, trk)` -> 8 notes | 0x4009461e synth, 0x400949c4 MIDI |
| `ev_fire_vel` | `int (t, step, vel)` -> 0..127 | 0x4009480a synth, 0x40094bc2 MIDI |
| `ev_fire_locks` | `int (t, step, struct pv_lock *out, room)` -> entries written | 0x400947ce synth |
| `ev_key_leds` | `void (mgr)`, UI task, before the stock views (first setter wins) | 0x40018332 (1.43: same address) |

The owner keeps the firmware's layouts: a lock filter returns (slot, 8.8)
pairs and the owner writes the event's list; a word answer is masked to
bits 0-1, a step outside 0..len-1 ignored, velocity clamped. A fire with no
stored note trig (a generated one) plays the track's NOTE, MIDI too.
Handler types, as built: src/pv.h.

Optionally the owner exports, per track:

- **a step clock** (`struct live_clock`: the last step and a parity that
  flips on a wrap), advanced by the real step before the filters, so mods
  agree on which loop plays and a remap moves no loop;
- **the pattern's per-track data** (`core_patdata`: length, NOTE, keyboard
  scale and root, stored note trigs), read each UI tick.

**Open.** The 1.43 addresses of the filter sites (the decision sites were
0x40094560 / 0x400945d2 / 0x400945fe; the rest not looked up).

**Evidence.** pvbase 0.11 (mods/pvbase, commit 0a8c332d) owns all 16
sites; pveuclid, pvturing and pvpunch use the events and patch nothing of
the fire. With none installed the fires play as stock (the base set's
goldens unchanged); `tools/abicheck.py` checks every site keeps the
registers, SR and stack its caller relies on; `tools/punchcheck.py`,
livecheck and srcheck check the fires against models
(docs/findings/punch.md, split.md).
