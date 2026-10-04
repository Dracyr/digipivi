# Pitch: PV's shift-register pitch generator in integer C

Port of the pitch side of PV's pv.wtf euclidean sequencer (docs/ideas.md, "PV's designs")
for the Digitone mk1 live layer. Host-tested only; nothing runs on hardware yet.

| file | what |
|---|---|
| `src/pitch.h`, `src/pitch.c` | the C port (freestanding: no libc, no float, no struct assignment) |
| `src/pitch_table.h` | generated interval table (do not edit) |
| `tools/pitch_ref.py` | integer Python reference; `--write-table` regenerates the table |
| `tools/test_pitch.py` | C vs PV's vectors and vs Python, plus the ColdFire size report |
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
  `intervalBits` bits pick an interval of -4..+4 degrees from the delta/rho distribution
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
  `src/pitch_table.h` holds, per (delta, rho), the 9 cumulative probabilities of PV's own
  `generateIntervalProbs` (taken from the vectors, i.e. computed by V8, so `pow`/`exp`
  rounding is PV's) as thresholds in units of 1/9765. 9765 = lcm(2^k - 1, k = 1..6), so each
  `bitsToNormalized` value v/(2^k-1) is a whole number j of units, and the threshold is the
  least j with `float(j/9765) >= cumulative`. Because j/9765 and v/(2^k-1) are the same
  rational, hence the same double, this reproduces pv.wtf's float comparison exactly,
  including ties (uniform delta 0 gives cumulative k/9 against v/63) and the cumulative sum
  ending just under 1, where the top value falls through to pv.wtf's "stay" (0). Table:
  17 x 17 x 9 u16 = 5202 bytes.

## Verification

| check | count | result |
|---|---|---|
| interval lookup vs PV, every grid point, every value of 1..6 bits | 36414 | all match [V] |
| absolute notes vs PV (random registers, quantizers, lengths 1..32, invert/stretch) | 6000 | all match [V] |
| intervals-mode sequences vs PV (48..64 beats each, random prob/window/anchor/deltas) | 700 seq, 39623 notes | all match [V] |
| standalone `createContourSR`/`tickContourSR` vs PV (Python only) | 300 seq | all match |
| C vs PV vectors (all of the above except tickContourSR) | same | all match [V] |
| C vs Python, random configs beyond PV's ranges (range 1..120, modal -60..60, contour out of range) | 120000 | all match |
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

- Interval bits 1..6 (pv.wtf's sequencer fixes 6; the standalone helper defaults to 4).
- A range with 0 scale degrees counts as 1 (pv.wtf's contour loops forever there; its UI
  never gets there).
- Anchor counts our loops. pv.wtf's `cycleIndex` is 0 whenever no mutation mode is on,
  so there any anchor > 0 resets every cycle; with a mutation on it counts cycles, as here.
  N is exact up to 12 (the counter wraps at lcm(1..12)).
- `pitch_note` returns the raw note like pv.wtf (it can leave 0..127: base 72 + 4 octaves);
  `pitch_loop` clamps to 0..127.
- The standalone `tickContourSR` (not called by the sequencer) differs from the sequencer:
  its anchor counts beats and skips that beat's interval, and fifths add 7 semitones per
  step without mod 12. Verified in pitch_ref.py (`legacy_run`), not ported to C.

## API (src/pitch.h)

```c
struct pitch_cfg {            /* signed chars */
    scale, root, base, modal, fifths, range,   /* quantizer; range in semitones */
    mode,                                      /* PITCH_ABSOLUTE / PITCH_INTERVALS */
    ibits, delta, rho, window, anchor,         /* intervals: 1..6, 0..16, 0..16, wrap/fold/clamp, loops */
    invert, stretch;                           /* mutation deltas */
};
struct pitch_contour { short pitch, cycle; };

int  pitch_degrees(const struct pitch_cfg *q);
int  pitch_interval(int delta, int rho, int ibits, unsigned bits);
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

ColdFire (`-mcpu=54455 -O2 -ffreestanding`): text 7568 bytes, of which 5306 rodata
(interval table 5202, scales 104), so about 2.3 KB of code; no data or bss; the only
undefined symbol is `gen_sr_tick` (gen.c).

## Open

- [O] Where the note goes: the second hook where the sequencer reads the firing trig's note
  (ideas.md, "Generators produce rhythm and pitch"), or note locks in freeze mode.
- [O] Displace (octave mutation) if mutation is ported.
- [O] Whether the 5 KB table fits the mod's budget; a 9-delta x 9-rho grid would be 1.5 KB.
