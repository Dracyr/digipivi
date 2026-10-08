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

### Regrouping SHIFT REG and QUANTIZER [O] (proposal, not built)

PV: some of QUANTIZER belongs on SHIFT REG and the other way round. By what each parameter
shapes:

| parameter | now on | shapes |
|---|---|---|
| LEN, PROB, SEED, KILL (PROB's push) | SHIFT REG | the bits: the register itself, also what pveuclid's SR parts play |
| PTCH (OFF/TRIG/REPL) | QUANTIZER | where the register goes: which trigs take its note |
| P.MODE, DLTA, RHO, WIN, ANCH | SHIFT REG | bits -> scale degree (ABS: the value; WALK: intervals, edges, anchor) |
| SCAL, MODE (modal), RNGE, FIFT, KEY, KBD | QUANTIZER | degree -> note (scale, rotation, range, transpose, key) |

So SHIFT REG mixes the register (3 knobs) with the walk (5), and QUANTIZER holds the
register's routing (PTCH). Proposal, in signal order bits -> degrees -> notes:

- **SHIFT REG** (SYN2): PTCH LEN PROB SEED, the bits strip below (row 2's place, taller).
  Everything that makes or routes bits; KILL stays on PROB's push.
- **WALK** (AMP, a new section key; free today): P.MODE DLTA RHO WIN / ANCH, room for a
  contour preview (the next loop's degrees). Bits -> degrees.
- **QUANTIZER** (FLTR): SCAL MODE RNGE FIFT / KEY KBD. Degrees -> notes.

The variant without a new key: QUANTIZER takes P.MODE DLTA RHO WIN ANCH on two sub-pages
(FLTR again steps them, as SYN1 steps the splits). The AMP key reads better (one job per
key) and keeps every knob one press away. Either way the engine, its parameter numbers and
the saves stay; only the page's slot tables move (`mods/pvturing/sec_turing.c`). Also open
from the review: PROB's value as LOCK/RND/INV words at 256/128/0, and MODE (modal) renamed
so it does not share EUCLID's MODE name.

## Open

- [O] The regrouping above.
- [O] Where the note goes: the second hook where the sequencer reads the firing trig's note
  (ideas.md, "Generators produce rhythm and pitch"), or note locks in freeze mode.
- [O] Displace (octave mutation) if mutation is ported.
