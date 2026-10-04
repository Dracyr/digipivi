# Ideas (not scheduled; record only)

## Generators produce rhythm and pitch

A generator returns a step mask **and** a note per generated trig. Euclid only
makes the mask; pitch then comes from the step's existing note lock (freeze
keeps locks on steps that stay on) or the track's default note.

- DN2 indexes a generated trig's note and locks by its ordinal ("the n-th
  Euclid trig"), not by step, so pitch follows the pulse under rotation
  [D]. Worth copying for a live layer.
- Freeze mode: write a note lock per generated trig. Needs the note-lock
  storage and setter (Digitakt: note lock s8[64] at track_t+0x280 [D];
  Digitone: being located).
- Pitch sources:
  - shift register (Turing-style): see "PV's designs" below.
  - note list cycled by pulse ordinal;
  - random in scale, chord arpeggio.
- The shift register's top bit is also a gate stream: a third mask that
  combines with gen1/gen2 through the same OR/XOR/AND/SUB.
- A mutating register needs live mode: the step-fire hook (live Euclid) plus
  a second hook where the sequencer reads the firing trig's note [O].
- Use our own scale table; do not rely on a stock quantiser.

## Controller modulation layer (Digitone)

PV: breath/aftertouch routing is part of the Sound, so the same sounds must
be used across patterns, which is acceptable. A mod screen per track can then
read and write the stock routing of the current sound: no mod storage, no
pattern-change handling. Pending: dn1-144-sequencer.md "Controller
modulation" (slots, destinations vs LFO, setter, persistence check).

## Density modulation

Needs the live layer: replace the sequencer's trig-bit test with our mask,
then density is a number in RAM that breath/mod wheel/macros can drive.

## PV's designs: pv.wtf

Sources: the post "Dancing around the rhythm space with Euclid"
(https://pv.wtf/posts/euclidean-rhythms, 2025-12-22) and its sequencer
(https://pv.wtf/playground/euclidean-sequencer, readable JS). What it has,
and what each would take here:

| feature (pv.wtf) | what it does | on the Digitone mk1 |
|---|---|---|
| Euclid (Bjorklund) | `euclideanRhythm(k, n)` | have it; **different start than DN2** (below) |
| anti-Euclidean start/end | cluster hits at the start (or mirrored, the end) | pure function: port to C |
| interpolation | move one hit one step at a time from rhythm A towards B (`t` 0..1); "clustering" morphs start-cluster -> Euclid -> end-cluster | pure function: port; a 4th generator parameter |
| fold/cluster experiments, Numeric Repetitor (Noise Engineering's 16-step primes x factor, optional AND mask) | more rhythm sources | pure functions |
| 4 parts, global or per-part length, density as an offset from one main density | perform by turning one knob | maps to tracks; density offset is mod state |
| rotate, invert, force hit/rest | per part | invert = XOR all; force = override mask |
| boolean mode | parts as layers combined with OR/XOR/AND/SUB | same as DN2's ops; SR as a layer too |
| shift register | `srLength` bits; each tick the out bit re-enters as is (p = 1, lock), inverted (p = 0), or random (0.5), with bias between; the pattern view compensates rotation | small integer code; needs a PRNG (xorshift, seeded) |
| contour SR (pitch) | bit 0 = trigger; the low `intervalBits` bits -> 0..1 -> an interval -4..+4 scale degrees, chosen from a distribution shaped by delta (walk <-> hop) and rho (fall <-> rise); then wrap/fold/clamp into a range, anchor back to centre every N beats; scale, modal shift, circle of fifths, root, base note | integer port with a precomputed interval table per (delta, rho) step; our own scale tables |
| Strange-R | autoregressive melody: +delta walk, -delta hop (alternating direction), rho trend; per-note-class rho/delta | float-heavy: fixed point |
| phrase looper | capture loops x/y/z of the pitch contour, play each back with a probability, rho walks an offset through the scale | **this is the "looper" in the brief**; needs live mode |

Notes for the port:
- The ColdFire here has no FPU (the firmware carries soft-float routines),
  so use integers / fixed point; the distribution tables can be built at
  parameter-change time, not per step.
- **Euclid start position.** pv.wtf's Bjorklund and DN2's
  `((i - rot)*k) mod n < k` give the same rhythms but different rotations:
  46 of 152 (k, n) with n <= 16 differ, all rotations (E(5,8): DN2
  `x.x.xx.x`, pv.wtf `x.xx.xx.`). [V] (pv.wtf's JS run in node against
  tools/euclid_ref.py.) The interpolation/anti-Euclid modes are defined from
  Bjorklund's output, so porting them means either carrying Bjorklund for
  those modes or redefining their targets from the DN2 form. PV to choose.
  - Why they differ [V]: DN2's rule puts pulse j at step ceil(j*n/k), the same
    closed form for every length, so the long gap always comes first
    (E(7,8) `x.xxxxxx`). Bjorklund's order falls out of its group merging
    (E(7,8) `xxxxxxx.`). The rotation between them has no rule: E(2,7) 3,
    E(3,7) 4, E(4,7) 0; only k = n-1 is regular (n-2). Over all 496 pairs
    with 0 < k < n <= 32, "pv.wtf = DN2 mirrored" holds for 169 and an offset
    from the inverse of k mod n for 44. Neither is hand-picked; converting
    means carrying both algorithms.
  - **Decision (PV): the DN2 rule everywhere.** It is one multiply and one
    modulo per step, with no buffers, so it can also run per step in a live
    layer. The anti-Euclid start/end rhythms build their positions directly
    (no Bjorklund), and interpolation pairs the onsets of any two rhythms, so
    only the Euclid endpoint changes; some morph midpoints land on other
    rotations than pv.wtf's.
- Pitch (absolute and contour/intervals modes, quantizer) is ported and verified against
  PV's JS: docs/findings/pitch.md, src/pitch.c.
- Frozen vs live: rhythm morphs and a locked SR freeze fine; a mutating SR,
  Strange-R and the looper only make sense live (a new value each loop).

## Euclid parameters as first-class citizens (PV, Digitone)

Goal: PL1/RO1/PL2/RO2/OP/TRO behave like stock parameters (p-lockable,
modulated by LFO and controllers, MIDI CC), so there is no separate mod-only
world to keep in mind.

- **Not as real stock parameters.** The 79 logical parameters per track are a
  fixed descriptor table; values live in the kit's sound_struct; p-locks
  have a slot per parameter; LFO/controller modulation is applied by the
  engine on the second CPU, which knows nothing about the sequencer. Adding
  entries changes the stored formats (projects break on stock) and the
  engine would modulate values nothing reads.
- **Inside the mod, one evaluation path per parameter**, shaped like stock:
  `effective = clamp(base + lock(step) + sum(depth * source))`, evaluated in
  the live layer (step-fire hook, located: dn1-144-sequencer.md 2.4). The
  page shows base and effective; the routing screen mirrors the stock
  MODULATION SETUP layout (4 slots, dest + depth).
  - base: Euclid page; persistence open.
  - lock: stock gesture (hold trig + turn encoder); storage below.
  - breath / mod wheel / aftertouch: live per-track words (found).
  - LFO: read the LFO's current output if exposed in RAM [O].
  - MIDI CC: hook the CC input path [O].
- **Done for three values (leuclid 0.6, core-dn1 2.2):** DENS, CLU and
  PART as stock parameters on AMP 3/3, kit offsets + per-step locks
  ("this step's gate"), docs/findings/plocks.md. Three is the limit the
  Digitone's free Sound slots set (0, 26, 65; 41 is not 0 in factory kits);
  the slot -> target mapping is a table, so each slot can later point at
  any part-model field per track (PV: the parts are the workaround).
- Research to do:
  1. **P-lock slot 80.** (Word 79 of each step is a per-step lock count,
     not free: plocks.md section 2.) Locks are `s16 @ +t*10319 + s*160 + p*2` with p < 79:
     160 bytes = 80 slots per step, so slot 79 may be unused and saved with
     the pattern. A free persistent per-step lock (one s16: a density lock,
     or two packed bytes) [O].
  2. LFO output values in RAM (main CPU or engine SRAM) [O].
  3. MIDI CC input dispatch, for CCs to Euclid parameters [O].
  4. Spare persistent bytes in track_t or the kit for base settings [O].

## Next on the page (PV, 2026-10-04)

- EUCLID section as the parts' section: per-part DENS (A-D) and CLU (E-H)
  offsets for all four parts (today only parts 1-2's density, no part CLU):
  plocks.md section 7.
- Trig combine: **done in leuclid 0.7** (PV: REPL/OR/AND/XOR per track,
  GLOBAL H "TRIG"; docs/findings/trig-combine.md). Possible follow-ups:
  SUB (stored minus generated) and NAND-style modes; TRIG as a lock target
  (it is not a part-model field, so today it is not); a per-part combine
  (a stored-trig layer inside boolean mode instead of after it).

- **PV's page layout: done in leuclid 0.8**, verified in digiemu on 1.44 (docs/findings/seqpage08.md):
  EUCLID / SHIFT REG / QUANTIZER / PART 1-4 on TRIG / SYN1 / SYN2 / FLTR,
  every setting once; MODE LOCKED by default; root and octave from the
  track's NOTE, the scale from the Digitone's own keyboard setup (SCAL KBD,
  all 35 keyboard scales), FIFT on top; a seed per track taken at its first
  ON and saved. Pending (PV): the parts UX (a PRTS 1-4 "split" knob on
  EUCLID instead of per-part EN, 1 = one Euclid over the whole pattern, and
  a visual part map); until then part EN/LEN and the locked default (four
  equal parts) are kept minimal. Possible follow-ups: keyboard TRANSP and
  CHORD (track_t + 0x3cc/0x3cd) for generated notes; a pitch-only "-" for
  DLTA/RHO/WIN/ANCH in ABS mode; the scale as a lock target.

## Priorities (PV, 2026-10-04)

1. **Live Euclid** with interpolation and the shift register (rhythm and
   pitch). Top priority.
2. **Macro page for aftertouch / breath** per track (a mod screen over the
   stock SoundModConf setters), in parallel.
3. First-class Euclid parameters (locks, LFO, CC): nice to have, not
   required. DN2 itself does not offer it. CPU is
   limited.

Both 1 and 2 need the same UI plumbing: a mod page drawn in `ev_draw`,
taking the encoders (`ev_enc`) and keys (`ev_key`) while it is open, opened by
a page-key repeat. Build that once and share it.

## The sequencer page (PV, 2026-10-04)

(Now: the Mod Menu's EUCLID SEQUENCER on core 2.2 builds; the SOUND-menu row
stays in the 2.0a fallback, leuclid 0.5.1.) A new entry in the SOUND menu
(FUNC+TRIG; e.g. "SEQUENCER") opens a mod page
whose sections the six page keys switch, like pv.wtf's control groups
(Global Controls, Parts, Shift Register (Pitch), Quantizer, Mutation,
Pattern Visualization):

| key | section | first cut |
|---|---|---|
| TRIG | Euclid (DN2 layout) | PL1 PL2 LEN EUC / RO1 RO2 TRO OP |
| SYN1 | Global / Parts | density, clustering, rotation, length mode, part offsets |
| SYN2 | Shift register | length, probability, as rhythm source, reseed |
| FLTR | Pitch / Quantizer | mode, base, root, scale, 5ths, range, delta, rho |
| AMP | Mutation | later |
| LFO | View | every track's generated pattern |

Open (PV): each synth track a full instance, or the 4 synth tracks as
pv.wtf's 4 parts (global density/clustering with per-track offsets, boolean
mode across tracks).

## RAM diet (PV: later)

Mods share elekloader's 128 KB DDR reserve (code is copied there at boot).
At leuclid 0.2 + seqp 0.3: engine .run 12.2 KB + .bss 2.0 KB, page 2.6 KB +
0.3 KB, core ~0.5 KB = 17.6 KB.
- `-Os` instead of `-O2`: gen 4964 -> 2672, live 4432 -> 2188, parts 2004 ->
  1254 bytes (11.4 -> 6.1 KB). The gate is a bit test; speed is not the issue.
- State: `int p[]` -> 16-bit fields; synth tracks only (4, not 8); one
  register copy plus a tick count instead of two copies.
- Drop what nothing calls (gen_dn2 is reference-only).

## Pitch page scope (PV, 2026-10-04)

(0.8: superseded by PV's layout, seqpage08.md: SHIFT REG has P.MODE LEN
PROB DLTA RHO WIN ANCH SEED, QUANTIZER PTCH SCAL MODE RNGE FIFT; ROOT and
BASE come from the track's NOTE and keyboard, interval bits stay 6.)

First page only: PTCH, MODE, SCAL, ROOT, BASE, RNGE, DLTA, RHO. The fancier
quantizer parts (modal shift, fifths, interval bits, window, anchor) are
deferred: the engine keeps them at pv.wtf's defaults (0, 0, 6 bits, wrap,
none). If they never get a page, drop them in the RAM diet (and a coarser
delta/rho grid shrinks the 5.2 KB interval table).

## Release checklist (for loading with elekloader)

Already true: format-2 mods, one .elemod per OS (1.43 / 1.44 via `ports`),
`requires: core`, GPL-2.0-or-later, sites never overlap core's; lint and
link clean with core 2.0a on 1.43 and 1.44, and together with digihealth 1.1
on 1.43 (33.5 KB RAM). No upstreaming needed: users install a .elemod from
file in the loader (or `elekloader.patch --mod`); only a listing in the
loader's web shop would need a PR to elekloader's web/catalog.json, pinned
to a release by sha256.

Before a first release:
- drop the dev controls (FUNC+LEFT/RIGHT; they clash with stock trig shift)
  and their `ui:` claims; drop `conflicts: leproto`;
- seqp: category Tests -> Sequencer; decide one mod (engine + page) or two;
- ship only leuclid/seqp (not -test/-srtest/-pitchtest, seqp-bisect, probes);
- a README: install, recovery (FUNC at power-on, send stock .syx), limits
  (0.5.1: settings not saved across power-off; 0.6 saves them but needs
  core-dn1 2.2, not in an elekloader release yet), sha256 per .elemod;
- publish the sources with any shared .elemod (GPL).
