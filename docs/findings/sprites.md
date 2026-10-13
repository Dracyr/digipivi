# The firmware's sprites (DN mk1 OS 1.44)

Status: a survey (2026-10-13), from a settled digiemu boot of the base image (RAM) and the
Ghidra project (code). Only the dial is **[V]** (called on the emulated CPU, frames compared,
drawn in golden `performmacro`: perform.md, "The setup page"); everything else is **[D]**,
read once. No sprite data is kept in the repo (rule 1): a mod blits them from RAM at run time.
Tags: **[V]** two independent checks, **[D]** read once, **[O]** open.

## What a sprite is

- [V] A 28-byte object `{vt 0x401ccd7c, w, h, stride (32-bit words a column), data, mask, 0}`,
  1 bit a pixel, column by column (column x at `data + 4 * stride * x`), the most significant
  bit the bottom row (y grows upward, as the panel's). The mask is a bitmap of the same shape.
- [V] Drawn by `fw_blit(dst, sprite, x, y, centre)` (core3.h; 0x400de4c0, 1.43 0x400de24c):
  `dst ^= (dst ^ src) & mask`, clipped; centre 1 subtracts w/2 and h/2. A mask of all ones
  (the dials') clears the whole box.
- [D] Built once at boot by the static constructor at 0x40118a98 (a call per sprite) and freed
  only by the exit-time destructors (0x4012a...-0x4012bd...): stable for the whole run.
- [D] Two kinds, both in .bss at 0x419ee3ac-0x419f0c7c:
  - **103 `std::vector<Sprite>`** headers (begin, end, capacity; the frames on the heap at
    0x419f6220-0x41a0adfc). Frame i is `*(char **)vec + 28 * i`; the count is
    `(end - begin) / 28`.
  - **327 standalone sprites.**
  - Not sprites to use: 62 stale boot-time copies at 0x41377b7c (among return addresses);
    by-value copies of the 9x9 menu icons inside heap UI objects (0x41a37460-0x41a6a200).
- [D] 1.43: every sprite and vector is 0x1000 lower in RAM (all 1268 references matched; the
  dial's vector 0x419ee410). Code does not move uniformly: see the table below.

## Picking a frame

[D] (code read; arithmetic from the disassembly):

- `0x400de822(vec *, v, range, flags)`: n frames; range 0 takes v as the index (clamped);
  flags 0: `(v (n - 1) + range / 2) / range`; other flags other modes.
- `0x400de96c(vec *, v, ranged)`: the above with range 0x7f00 (ranged) or 0.
- `0x400de990(vec *, v, flags)`: range 0x8000. The fader helpers pass 6: frame 0 only at
  v <= 0, the last only above 0x7eff, the rest spread between.

**Helpers**: `f(void *unused, s32 v, dst, x, y)` picks a frame and tail-calls
`fw_blit(dst, sprite, x, y, 0)` (top-left). They are `std::function` targets in parameter
descriptors (0x4136bd84-0x4136d3b0, set up near 0x40165dac-0x40167190; which parameter each
serves is [O]). Stateless; the first argument is unused (pass 0).

| helper | vector | v -> frame |
|---|---|---|
| 0x400859da | dial 0x419ef410 | `(72 v + 0x3f80) / 0x7f00 + 12`, -135 to +135 degrees [V] |
| 0x40085cda | dial 0x419ef410 | the same over 0..0x7800 |
| 0x40085d42 | dial 0x419ef410 | `(72 v + 0x2000) >> 14 + 12`, over 0..0x4000 |
| 0x40085c48 | ticked dial 0x419f09c8 | as 0x400859da for v > 0; else the dotted "off" dial 0x419eea00 at y + 1 |
| 0x40085b16, b62, bae, dae, dfa, fd8 | 0x419f06b8, f0820, f0c1c, ef2dc, ef030, eed08 | v 0..0x7f00 over all frames |
| 0x40085a42, bfa, e46, e94, f8a, 0x40086024 | 0x419f0b78, f08a8, f0c10, f0470, f0464, f028c | `v >> 8` the index |
| 0x40085ee2, f34 | pill toggle 0x419ee444 | `v >> 8`, `(v >> 8) - 0x3f`; drawn at (x + 1, y + 4) |
| 0x40085a90 | 0x419f0940 | `((v - 0x2500) 52 + 0x1a00) / 0x3400`, snapped near the centre |
| 0x400882aa, 82f6, 8344, 8392, 83de, 842a | 0x419ef890 (twice), ef584, ef7e0, ef660, ee8a4 | `0x400de990(..., 6)` |
| 0x40088478 | 0x419ee570 | `v >> 8` |
| 0x40086072, 0x400860f0 | standalone 0x419f0794, 0x419f06c4 (19x19 "A", "C" tab boxes) | the box, then the value through the text box 0x400de32c |

1.43 (each a unique signature match): the helpers -0x20 (0x400859da -> 0x400859ba,
byte-identical); 0x400de822 -> 0x400de5ae, 0x400de96c -> 0x400de6f8, 0x400de990 -> 0x400de71c.

## The vectors

Address: the vector's header (1.44). "ctor only": no reference found beyond the constructor
(used through a base and an offset, not chased).

| address | frames | w x h | depicts | used by |
|---|---|---|---|---|
| **Dials** | | | | |
| 0x419ef410 | 96 | 19x17 | dial, 3.75 degrees a frame (a full turn) | MODULATION SETUP 0x400c79b0, 0x40051390, helpers; pvperform's setup [V] |
| 0x419ef2b4 | 96 | 19x17 | dial, another variant | ctor only |
| 0x419f09c8 | 96 | 19x17 | dial with growing tick marks | 0x40085c48 |
| 0x419ee6b8 | 96 | 19x15 | flatter dial | ctor only |
| 0x419ee97c, 0x419eeda0 | 80, 80 | 15x15, 15x13 | dial in an inverted square | ctor only |
| 0x419eff98 | 74 | 19x17 | dial with a shaded arc | ctor only |
| 0x419ef3cc | 62 | 15x12 | half-circle gauge | ctor only |
| 0x419ef638, 0x419ef310 | 40, 33 | 11x11 | small dials | ef310: 0x40165be6 |
| **Meters, faders, sliders** | | | | |
| 0x419eeab4, 0x419ef17c | 16, 15 | 15x17 | level meter, unipolar / bipolar | MODULATION SETUP; pvperform's setup (unipolar) |
| 0x419ef890 | 14 | 19x17 | vertical fader in a ticked slot | 0x400882aa |
| 0x419ef584 | 14 | 11x17 | vertical bar | helper |
| 0x419ee7c0 | 10 | 11x13 | vertical bar | ctor only |
| 0x419eefec | 13 | 19x17 | horizontal bar in a box | ctor only |
| 0x419ee52c | 49 | 57x12 | ruler with a sliding pointer | ctor only |
| 0x419f0c1c | 15 | 19x17 | X-Y balance slider | 0x40085bae |
| 0x419efd3c | 18 | 19x17 | DRY/CMP mix bars | ctor only |
| 0x419ee620 | 19 | 23x20 | VU needle meter | ctor only |
| 0x419ef7e0, 0x419ef6a4, 0x419ee8a4 | 13 each | | cone, cylinder, cube filling | helpers |
| 0x419ef660, 0x419f06b8, 0x419efdd4, 0x419ef030 | 13, 32, 81, 12 | | ring and diamond "amount" icons | helpers |
| **Switches, selectors** | | | | |
| 0x419ee988 | 2 | 9x9 | checkbox, empty / ticked | many: 0x400535c0, 0x40069394, 0x4006b966, 0x40078666, 0x400c3b00, 0x400c52da-0x400c5974, 0x400c88f6 |
| 0x419ee444, 0x419ee7cc, 0x419ef884 | 2 each | 17x9, 17x9, 11x9 | on/off pills | VOICE STEALING 0x40083846, helpers |
| 0x419ef354, 0x419ee570 | 3 each | 17x9, 11x9 | 3-position pills | 0x40088478 (ee570) |
| 0x419ef280, ef28c, eeb30, ef360 | 2, 3, 4, 5 | 11x11 | segmented N-way selectors | ctor only |
| 0x419ee9b0 | 4 | 11x9 | 0-3 columns filled | ctor only |
| 0x419ee3e4 | 3 | 17x17 | vertical 3-way selector, an arrow | ctor only |
| 0x419efec8, 0x419ef7d4 | 2 each | 11x9 | "on"/"off", 0/1 | ctor only |
| 0x419eedb8 | 2 | 13x11 | BEF / AFT | ctor only |
| 0x419efdfc | 2 | 19x17 | PRE FLTR / POST FLTR | ctor only |
| 0x419f08a8 | 5 | 19x17 | OFF / ALL / C / A+B / A+B2 | 0x40085bfa |
| **LFO waves** | | | | |
| 0x419efafc, 0x419efbf4, 0x419f0c10 | 7 each | 13x11, 21x13, 19x17 (boxed) | TRI, SIN, SQR, SAW, EXP, RMP, RND | f0c10: 0x40085e46 |
| 0x419ef304, ef73c, efa64, ef90c, ee4e8, ee88c, ee614 | 4 each | 28x15 | a vector a wave, 4 polarity/phase variants | LFO page 0x400b1ea6 (from 0x400b22d8) |
| **Envelopes, curves, filters** | | | | |
| 0x419ef4e0 | 17 | 17x17 | decay/release curve, the last infinite | ctor only |
| 0x419eedac | 16 | 17x17 | attack slope | ctor only |
| 0x419eed08 | 13 | 19x17 | AD peak moving right | 0x40085fd8 |
| 0x419efca4 | 15 | 19x17 | decay curve with a level mark | ctor only |
| 0x419f0248, f0864, efe24, eee18, ef934 | 27, 58, 101, 41, 41 | | shape morphs (ramp-hold-fall, pulse width) | f0864: 0x40086ac2 |
| 0x419ef2dc | 12 | 19x17 | square to S curve | 0x40085dae |
| 0x419ef1a4 | 4 | 9x9 | curve types | 0x4007e7ae |
| 0x419ee4c0 | 8 | 19x17 | ratio curves 1.5-20 | ctor only |
| 0x419efbb0, 0x419ee91c | 8 each | 21x13, 13x11 | filter types LP, HP, BP, BS, PK... | ctor only |
| 0x419f028c | 4 | 19x17 | OFF / LP2 / HP / LP4 | 0x40086024 |
| 0x419ef36c, 0x419efc7c | 2 each | 17x13, 11x9 | peak / notch | efc7c: 0x40088520 |
| **FM, synth** | | | | |
| 0x419f0734 | 8 | 32x51 | FM algorithms 1-8 (operators, outputs X/Y) | 0x4004c078, from the RATIO OFFSET page 0x4004c12c |
| 0x419f0b78 | 8 | 19x17 | boxed digits 1-8 | 0x40085a42 |
| 0x419f0940 | 53 | 19x17 | waveform A-B morph | 0x40085a90 |
| **Other** | | | | |
| 0x419ef23c | 10 | 19x22 | big digits 0-9 | ctor only |
| 0x419f010c | 10 | 8x15 | digits 0-9 | GLOBAL / ROW SWING 0x400809be, 0x400d7b48 |
| 0x419f0204 | 8 | 34x15 | a swung three-note figure | the same pages |
| 0x419f0658 | 16 | 15x24 | boxed labels | song page 0x4003e096 |
| 0x419ef0ac, 0x419eee84 | 10 each | 8x8, 5x5 | busy spinners | ef0ac: 0x4003e096 |
| 0x419ee848 | 16 | 11x11 | a dot orbiting a circle (phase) | ctor only |
| 0x419f0464 | 4 | 19x17 | play direction: forward, back, loops | 0x40085f8a |
| 0x419f01a4 | 2 | 13x15 | TAP! | ctor only |
| 0x419f0968 | 62 | 72x46 | an animation | 0x40090e56 |
| 0x419ee9bc | 7 | 71x16 | a routing graphic | ctor only |
| 0x419f00d8 | 20 | 9x9 | circled letters and numbers | ctor only |

Smaller ones not tabled: 0x419ee608 (spread), ee898 (noise), eea54 (dot grid), eeb3c and ef9e8
(OFF, pulses, step, 5th), f03b0 (stereo width), f00e4 (jaggedness), and others.

## The standalone sprites

[D] 327, grouped by size:

- **The front panel's keys**, mapped by two rodata tables (0x401a8654, 0x401a8730, key index
  to sprite): trig keys 1-16 (47x47), 12 of 46x31 (MIDI, PTN, BANK, PAGE, PLAY, STOP, REC,
  FUNC, ...), 29 of 34x34 (SRC, the arrows, OCT, SYN1/2, AMP, LFO, FLTR, T1-T4, YES/NO, TRIG),
  2 of 31x31.
- **Menu icons**: 26 of 35x35, 34 of 27x27, 15 of 26x26, 58 of 9x9 (settings, MIDI, USB,
  metronome, project, save, sample, keyboard, gear, folder, ...).
- **Others**: 19 of 17x17 (filter shapes, YES, gear, floppy, ...), 7 of 19x19 (the A, B, C,
  BI, BII tab boxes), arrows, a lock, play/pause, notes, kit.
- **Large**: a 190x22 strip of big digits (0x419eeadc), "Elektron" 114x16 (0x419ef204), a
  128x53 dither fill (0x419ee5d0), a 156x13 strip (0x419ee82c), a 122x14 bar (0x419efc44), a
  90x64 logo, DEMO MODE, the instrument drawing, an about-box picture.

## For our pages

- **Knobs**: the dial 0x419ef410 (in use), the ticked dial 0x419f09c8 (with an "off" state),
  the small dials 0x419ef638 and 0x419ef310.
- **Faders, meters**: 0x419ef890, 0x419ef584, the meters 0x419eeab4 (in use) and 0x419ef17c,
  the ruler 0x419ee52c, the balance 0x419f0c1c, the VU meter 0x419ee620.
- **Switches**: the checkbox 0x419ee988, the pills 0x419ee444 and 0x419ef354, the N-way
  selectors 0x419ef280 / ef28c / eeb30 / ef360: SEQUENCER page switches (seqpage.md draws
  its own).
- **Shapes**: the LFO waves (0x419efafc and siblings, in stock's order), the envelopes
  0x419ef4e0, 0x419eedac, 0x419eed08, play direction 0x419f0464.
- **Mod Menu icons**: the 26-35 px menu icons or the 34x34 key caps.

Each is one RAM address per OS that core3.h does not export (pvperform passes its two as
cflags, `DIALS_AT`, `METERS_AT`). The clean way is elekloader exporting the vectors core
pages would use, as it exports `fw_font5`: an upstream item beside `fw-exports`.

## Open

- [O] Every vector but the dial checked once only; the frame counts and shapes from contact
  sheets of one boot.
- [O] Which stock parameter each helper's descriptor serves.
- [O] The "ctor only" vectors' users (indirect, not chased).
