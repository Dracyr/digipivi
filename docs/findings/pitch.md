# Pitch: PV's shift-register pitch generator in integer C

Port of the pitch side of PV's pv.wtf euclidean sequencer (docs/ideas.md, "PV's designs")
for the Digitone mk1 live layer. Host-tested only; nothing runs on hardware yet.

| file | what |
|---|---|
| `src/pitch.h`, `src/pitch.c` | the C port (freestanding: no libc, no float, no struct assignment) |
| `src/pitch_table.h` | generated interval table (do not edit) |
| `tools/pitch_ref.py` | integer Python reference; `--write-table` regenerates the table |
| `tools/test_pitch.py` | C vs Python, absolute mode vs PV's vectors, plus the ColdFire size report |
| `tests/gen_pvwtf_pitch_vectors.sh`, `tests/pvwtf_pitch_harness.js` | ground truth: PV's JS run in node |
| `tests/pvwtf_pitch_vectors.json` | the vectors (690 KB) |

All four run from `make test`.

## What was ported

- `SCALES` (the 8 prime forms in `SCALE_KEYS`; the aliases are modes of these),
  `getRotatedScale` (modal shift), and the note formula shared by `_getStandardPitch` and
  `_getContourPitch`: base + root + 12*octave + rotated scale step + (fifths*7 mod 12).
- **Absolute mode** (`_getStandardPitch`): the register's low `length` bits as a number
  0..2^length-1, scaled onto the range's scale degrees.
- **Intervals mode** (`_updateContourPitch` + `_getContourPitch`): after every tick the low
  6 bits (`intervalBits`, as pv.wtf's sequencer fixes it) pick an interval of -4..+4 degrees from the delta/rho distribution
  (`generateIntervalProbs`, `mapNumberToInterval`, `bitsToNormalized`), then wrap, fold or
  clamp into the range.
- The **anchor** as the sequencer does it (`scheduleNote`): reset the contour to degree 0 at
  a loop start every N loops, *before* that step's tick (so the step plays 0 + interval).
- The mutation pitch deltas that change the formula: **invert** and **stretch** (-7..7).
  Transpose, fifths and modal deltas are plain additions to the config fields.
- Semantics of "the note a hit plays" [V]: per step pv.wtf ticks the register (and moves
  the contour) first, then reads `SR.getPitch`; the note is computed every step, hit or not,
  so the contour also moves on rests. `pitch_step` does exactly that.

Not ported: displace (octave jumps on a morph sub-pattern; mutation), `rangeMultiplier`
(always 1 in pv.wtf), beat mapping/pitch buffers, mutation/bloom/grammar, MIDI output.

## Integer units

- **Absolute degree**: pv.wtf `floor((value / (2^L-1)) * degrees)` becomes the exact
  `floor(value * degrees / (2^L-1))`, done in 32-bit operations (a direct divide up to
  L = 25, a bit-serial long division above). Invert uses `2^L-1 - value`.
- **Degrees in range**: `floor((range/12) * notes)` = `range * notes / 12`, identical for every
  range 1..120 and scale size [V] (pitch_ref.py checks both float forms).
- **delta, rho**: a 17-step grid, index 0..16 = (index - 8)/8, i.e. -1..+1 in eighths.
  The low 6 register bits are one of 64 rungs, rung k at k/63 (`bitsToNormalized`), and a
  rung takes the interval whose share of 0..1 (`generateIntervalProbs`) holds it
  (`mapNumberToInterval`). Defined symmetric (2026-10-07, PV: intent over bit-exactness),
  as the formula is: rho and -rho give mirror-image intervals rung for rung, and a rung
  exactly on a boundary goes to the interval nearer 0. `src/pitch_table.h` stores rho >= 0
  only, per (delta, rho) the rungs below each of the 8 upper boundaries: 17 x 9 x 8 u8 =
  1224 bytes, computed by `tools/pitch_ref.py` from the formula (in
  `../blog: src/posts/assets/euclidean-rhythms/lib/rhythm-core.js`).
- [V] Why not pv.wtf's exact floats: they are not symmetric. Its rounded cumulative sums
  leaned by a unit of 1/9765 even at rho 0 (16 of 17 rows), and its tie rule gave a flat
  distribution's extra rung to +1 (7,7,7,7,7,8,7,7,7 rungs for -4..+4; now the 8 are on 0).
  253 of the 18496 six-bit lookups changed (1.4%): a melody saved under 0.10 in intervals
  mode can take another interval at those steps, and its contour from there until the
  next anchor.
- Interval bits 1..5 are gone: pv.wtf's sequencer and our page both fix 6, and fewer bits
  only coarsen the distribution. `TP_P_IBITS` keeps its number (saves are by field) and
  reads 6.

## Verification

| check | count | result |
|---|---|---|
| intervals: rho 0 is its own mirror; each interval's rungs within one of its share | 18496 lookups | all hold |
| absolute notes vs PV (random registers, quantizers, lengths 1..32, invert/stretch) | 6000 | all match [V] |
| C vs Python: every interval lookup; random configs beyond PV's ranges (range 1..120, modal -60..60, contour out of range) | 18496 + 120000 | all match |
| C `pitch_loop` through `gen_sr` vs gen_ref.SR + pitch_ref, 3 loops each | 1500 | all match |

Where exact integers and pv.wtf's floats can differ [V]: only absolute mode, only at the
register values where value * degrees / (2^L-1) is a whole number (anywhere else the
product is at least 2^-32 from an integer, far beyond rounding error), so pitch_ref.py
enumerates all of them. There pv.wtf's double sometimes lands just under the integer and
gives one degree lower:

| case | values that differ / tie values (all L 1..32, all scales) |
|---|---|
| plain, range in whole octaves (pv.wtf's UI) | 0 / 3774 |
| plain, range 1..48 not whole octaves | 41 / 36886 |
| invert, whole octaves | 48 / 3774 (e.g. pentatonic, L 4, value 12) |
| invert, other ranges | 1404 / 36886 |

So with PV's controls the only difference is with the invert mutation, on a few register
values per configuration (out of 2^L). Not worth emulating doubles; the port is exact.

The grid is a quantization, not an error: snapping pv.wtf's 1/100 slider steps to eighths
changes the chosen interval for 9.2% of (delta, rho, 6-bit value) triples (measured in node).
A 33-step grid would double the resolution for 4x the table (21 KB).

## Differences from pv.wtf (deliberate)

- Intervals: symmetric (above), 6 bits.
- **Interval shares: our own curve, DLTA even** (0.12; PV: "why such a big difference between
  delta 7 and 8?"). pv.wtf's `generateIntervalProbs` weighs interval s by (1 - |s|/4)^e below
  the centre and (|s|/4)^e above it, e = |delta|^0.7 * 8: steepest next to 0, and above 0 a
  hold weighs 0 at once. The mean step size per DLTA went 0.28 0.34 0.50 0.75 1.00 | 2.19 |
  3.31 3.56 3.75 3.91 (0 2 4 6 7 | 8 | 9 10 12 16): half the knob did little, 7-9 nearly
  everything. Ours (`tools/pitch_ref.py` `interval_probs`): s weighs exp(size * |s|),
  continuous through size 0 (all even), size +-2.2 at the ends (about pv.wtf's shares there:
  hold 81% at DLTA 0, +-4 88% at 16), and DLTA's 17 points spaced evenly in the mean step
  size (`grid_delta`): 0.22 to 3.88, about 0.23 a step. Rungs are
  read at their middles, (k + 1/2) / 64 (pv.wtf: k / 63, which gave rungs 0 and 63 the -4
  and +4 at every DLTA: a 1-in-64 leap even at DLTA 0). [V] host: `pitch_ref.py` (mirrored,
  each interval within a rung of its share, every DLTA step within half of the even step),
  `test_pitch.py` (C = the table); emulator: `pitch08`, `repl09` (the model), goldens
  re-recorded (`melody`, `arp`, `freeze`, `plainpitch`, `punchrhythm`; exact replay).
- **RHO even too**: pv.wtf's weighs s by exp(bias * s / 4), bias = |rho|^1.5 * 4, so its pull
  grew with DLTA (full RHO at DLTA 2 moved the mean step +1.6 degrees, half RHO at DLTA 14
  +3.1) and it changed how far the walk went (the hold's share too). Ours only splits each
  step size between up and down: RHO is the share of moves going up, 2.5% to 97.5% in even
  steps (`grid_up`), the hold and each size keeping their shares, so SPRD sets how far and
  DIR which way, apart. Rounded to 64 rungs: at SPRD 0 only 12 values move, so DIR's ends
  move all one way and some DIR steps change the rungs by none. [V] host: `pitch_ref.py` (the sizes' shares the same at every RHO).
- A range with 0 scale degrees counts as 1 (pv.wtf's contour loops forever there; its UI
  never gets there).
- Anchor counts our loops. pv.wtf's `cycleIndex` is 0 whenever no mutation mode is on,
  so there any anchor > 0 resets every cycle; with a mutation on it counts cycles, as here.
  N is exact up to 12 (the counter wraps at lcm(1..12)).
- `pitch_note` returns the raw note like pv.wtf (it can leave 0..127: base 72 + 4 octaves);
  `pitch_loop` clamps to 0..127.

## API (src/pitch.h)

```c
struct pitch_cfg {            /* signed chars */
    scale, root, base, modal, fifths, range,   /* quantizer; range in semitones */
    mode,                                      /* PITCH_ABSOLUTE / PITCH_INTERVALS */
    delta, rho, window, anchor,                /* intervals: 0..16, 0..16, wrap/fold/clamp, loops */
    invert, stretch;                           /* mutation deltas */
};
struct pitch_contour { short pitch, cycle; };

int  pitch_degrees(const struct pitch_cfg *q);
int  pitch_interval(int delta, int rho, unsigned bits);
void pitch_contour_reset(struct pitch_contour *c);
void pitch_contour_cycle(const struct pitch_cfg *q, struct pitch_contour *c); /* at a loop start */
void pitch_contour_tick(const struct pitch_cfg *q, struct pitch_contour *c, unsigned bits);
int  pitch_note(const struct pitch_cfg *q, unsigned bits, int length, const struct pitch_contour *c);
int  pitch_step(const struct pitch_cfg *q, struct gen_sr *sr, struct pitch_contour *c);
void pitch_loop(const struct pitch_cfg *q, struct gen_sr *sr, struct pitch_contour *c,
                int n, unsigned char *notes);  /* one loop; sr, c end at the next loop's start */
```

The UI task can call `pitch_loop` once per loop on a copy of the loop's start state (copy
the fields; no struct assignment) to get one note per step.

ColdFire (`-mcpu=54455 -O2 -ffreestanding`): text 3426 bytes, of which 1328 rodata
(interval table 1224, scales 104), so about 2.1 KB of code; no data or bss; the only
undefined symbol is `gen_sr_tick` (gen.c).

## Defaults and the page (0.12, after the UX review)

PV's decisions on `../digipivi-ux/docs/findings/ux-review.md` (TURING 2/5), 2026-10-08:

- **SCAL KBD over a chromatic keyboard** plays the keyboard's **minor pentatonic** (PNMI,
  `TUR_KBD_FALLBACK`) on its ROOT. The factory project's keyboard is chromatic, so the default
  melody was chromatic (fires 85, 82, 85, 77 ...). Why PNMI: no semitones, so a random walk
  never lands a half step from the root or from another melody note; its b3 and b7 sit under
  minor and dominant chords, the commonest harmony here, where a major pentatonic's 3rd
  clashes with a minor chord; and it is the keyboard's own scale, so the root stays the
  keyboard's ROOT and turning the keyboard to a real scale replaces it. QUANTIZER's KBD slot
  reads `CHRO>` over `PNMI` while the fallback plays. [V] host: `test_live.py` (every note of
  8 loops on G minor pentatonic; 1500 scenarios C vs model with the fallback).
- **SCAL lists KBD first**, so the first turn right leaves it (it was last: a dead knob).
  Only the page's order: the engine's numbers (and the saves) keep `PITCH_MASK` = 8.
- **P.MODE INT is WALK**: the intervals mode walks the note, so a locked register (PROB 256)
  transposes every cycle by design. **ANCH counts steps, 64 by default** (0.11: loops, 0
  never): `pitch_contour_anchor` puts the contour back to the centre before every 64th step's
  tick, so a locked register of LEN L repeats its melody every 64 steps when L divides 64,
  whatever the track's length (a loop count would give 64 steps only on a 16-step track).
  `pitch_loop`/`pitch_contour_cycle` (the pv.wtf port) keep loops. ANCH 0..64, 0 never.
  [V] host: the 64-step period with ANCH 64 and the drift with ANCH 0 (`test_live.py`).
- **Saves**: blocks are version 2; a version 1 block (0.11) loads onto 0.11's defaults (ANCH
  0, MODE SPLT4 in pveuclid) and its ANCH, in loops, as 16 steps each (`pd_prior`,
  `src/pdblock.h`). [V] host (`check_pd_split`).
- **Full names** (the parameter popup, docs/findings/seqpage.md): SHIFT REG Pitch Mode,
  Register Length, Probability, Interval Size (DLTA), Direction (RHO), Range Edge (WIN),
  Anchor Steps, Seed; QUANTIZER Pitch Trigs, Scale, Modal Shift, Range Octaves, Fifths (KEY
  and KBD are read only: no popup).

## One section: SHIFT REG takes the quantizer (0.12)

PV: one page; PTCH holds the mode; the anchor and the key come from the pattern and the
keyboard, so they need no knobs; the rest goes, FIFT to pvpunch (Camelot) and a richer
quantizer to a mod of its own. Supersedes the bullets above on SCAL, FIFT, ANCH, the
fallback, the saves and the full names, and the regrouping proposal.

- **SHIFT REG** (SYN2): PTCH LEN PROB SPRD / WIN RNGE SEED DIR; QUANTIZER is gone (FLTR is
  the stock page's again). Full names: Pitch Mode, Register Length, Probability, Spread,
  Range Edge, Range Octaves, Seed, Direction (DIR -8..+8 in the popup). DLTA became SPRD
  (PV: STEP is overloaded), RHO DIR.
- **The ladder** (column D/H, SPRD and DIR's cells: `PV_F_DRAWN`, a slot pvbase leaves to the
  section's draw): rungs -4..+4, +4 at the top, each bar its share of the 64 register values
  (counted once per SPRD/DIR change), the longest full width; while WALK plays, a mark beside
  the rung of the move the last step took (taken once per step, under the SPRD and DIR it
  played with); WIN CLMP, playing, draws the bars the range's edge holds back hollow (not
  stopped: the pitch is stale until PLAY anchors); in ABS or OFF thin bars and no mark. The
  bars come off the table's thresholds (`pitch_counts`), about 25 draw calls a redraw. Chosen from sketches
  (a needle, bars, a walk preview, ...) for showing the hits best; PV dropped the trail of
  the steps before and a mark for the note (they read as notes, and they are moves). [V] emulator: goldens `melody` (playing, CLMP, ABS),
  `ladder` (CLMP at the bottom edge: the moves down dotted, a held landing), `register`,
  `page`.
- **PTCH** OFF / ABS / WALK / ABS+ / WALK+ (`enum tur_pitch`); setting it sets `pq.mode`.
  Which trigs play the note: ABS and WALK, a rhythm's generated trigs when one plays the
  track (`pv_rhythm`, pveuclid's EUCL), else every trig; ABS+ and WALK+ every trig. So 0.11's
  TRIG is ABS/WALK under a rhythm, its REPL ABS+/WALK+, and its TRIG without a rhythm (no
  note at all) is OFF: nothing is lost.
- **The key** is always the keyboard's: SCALE (chromatic too: no PNMI fallback; PV:
  "atonal might be cool"), ROOT's pitch class; the octave the NOTE's. Lost: our 8 scales
  (all but chromatic are keyboard scales too), MODE (a mode is a keyboard scale), FIFT (the
  ROOT, or pvpunch's Camelot live), a scale apart from the keyboard's.
- **The anchor** (WALK back to the centre) is at a loop's start every ceil(master /
  length) loops, `master` the steps after which the pattern restarts (`pv_master`: normal
  mode the length, per-track mode the master length, INF 0: never). Counted in sreg
  (`sreg_track.anchor`, `pc_now.cycle` in loops); a stop resets the count, so PLAY anchors
  (`tur_stop`). Lost: periods apart from the pattern's, drift on a finite pattern.
- **A freeze** writes the melody into the trigs and turns PTCH OFF (`pv_register.baked`):
  with EUCL off, ABS/WALK would replay the live register over the frozen notes (seen in
  `freeze09` before the fix).
- **Saves**: 'PVTU' version 3; older blocks are not read (PV: no backwards compatibility).
- [V] host: `test_live.py` (1500 scenarios, two seeds: the five PTCH values, a random master
  incl. INF, a stop mid-loop; NOTE and keyboard vs the model; the blocks). Emulator: `sr`,
  `pitch08` (NOTE, a PHRY keyboard, PTCH to ABS), `repl09` (WALK+: stored trigs too),
  `freeze09`, goldens `melody`, `plainpitch` (no rhythm: the track's trigs play it),
  `freeze`, `register`, `page`.
- [O] Per-track mode: whether tracks restart at the master length (the count assumes so);
  with a length that does not divide it the anchor lands on the nearest loop start. A
  pattern switch does not reset the count (`DN_MASTER_COUNT` going to 0 could say when, but
  step 0 has fired by the next tick). The count ignores a track's speed (`DN_TR_SCALE`).
- [O] A 1-step track: its clock flips on every fire, the re-arm after STOP too, so it starts
  one step past the centre. Any re-arm while stopped advances it a step (older than 0.12;
  the rhythm's buffers too).
- [O] Hardware: PV to try the five values.

## Open

- [O] Where the note goes: the second hook where the sequencer reads the firing trig's note
  (ideas.md, "Generators produce rhythm and pitch"), or note locks in freeze mode.
- [O] Displace (octave mutation) if mutation is ported.
