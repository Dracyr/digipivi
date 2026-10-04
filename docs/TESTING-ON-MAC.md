# Trying Live Euclid on a Mac (before the Digitone)

Everything here stays on the Mac: nothing is flashed. You need an Apple
silicon Mac (M1 or later) and the stock Digitone OS file.

## 1. The files

| file | what | where from |
|---|---|---|
| `Digitone_and_Digitone_Keys_OS1.44.syx` | stock OS 1.44 (sha256 `d4f200d0…9c659`) | elektron.se, Digitone support downloads |
| `dn144-live-euclid.syx` | **the easy way**: stock 1.44 + core-dn1 2.2 + Live Euclid 0.8, already built | sent with this guide |
| `leuclid-0.8-os1.44.elemod` | the mod, for OS 1.44 (needs core-dn1 2.2) | sent with this guide (or built: section 6) |
| `core-dn1-2.2-os1.44.elemod` | core-dn1 2.2 for OS 1.44, built from elekloader's source (`out/core-2.2-os1.44.elemod`, renamed) | sent with this guide |
| `leuclid-0.8-c20-os1.44.elemod` | fallback: Live Euclid 0.8's engine and page without saving, p-locks or Mod Menu, for the core-dn1 2.0a elekloader 0.4.0 has built in; its page opens from FUNC+TRIG (SOUND menu) > SEQUENCER | sent on request (`live-euclid-c20`; sha256 `8a579b1e96f81231660dc4210f5f0a1e1844b1028db555487745980becf57ba5`; the earlier 0.5.1 fallback: sha256 `a8c6edd8381b12993385db10882e5b161f82834812e4549f9a50cacf8a675052`) |

**Why the core matters.** Live Euclid 0.8 is built for **core-dn1 2.2**
(parameter slots, mod pages, project data, the Mod Menu). elekloader 0.4.0
(the current release, Mac app and web) has **core-dn1 2.0a** built in; 0.8
does not link on it (the build check says so: it contributes to tables 2.0a
does not have). Until an elekloader release carries 2.2, use one of:

1. **The prebuilt `dn144-live-euclid.syx`** (recommended): nothing to build,
   go to section 2.
2. **elekloader with core 2.2 installed from file** (section 3).

Check the files against the sha256 given with them before using them
(`shasum -a 256 <file>` on the Mac). For the 0.8 build:

```
fe2e3f99bcd01597d4eb5bdee325f04e43a53bf97481a4151f00fd252ef20961  leuclid-0.8-os1.44.elemod
0bfb344543d4a1582ca2b790b48583c7d61a7cf8dfd17ade92d0b61383dbb51a  dn144-live-euclid.syx
5f3ac58c8fce082b525d1050769a8fc48adba49d29772b35c5dce16b33d0d6b3  core-dn1-2.2-os1.44.elemod (out/core-2.2-os1.44.elemod, renamed)
```

## 2. digiemu (the emulator)

1. Download `digiemu-macos-arm64-<version>.dmg` (0.3.0 or later) from
   <https://github.com/irpina/digiemu/releases>, open it, drag **digiemu**
   to Applications. It is signed and notarized; macOS asks once whether to
   open it.
2. **Add firmware** -> the stock `Digitone_and_Digitone_Keys_OS1.44.syx`.
   Setup takes about a minute. This is your reference.
3. **Add firmware** -> the custom `.syx` (from section 1 or 3). digiemu
   calls it an *untested release* (it is a custom build, 144x): confirm to
   set it up anyway.
4. Select it and **Play**.

The digiemu README notes that playing a firmware in the *Mac* app had not
been tested by its author at 0.3.0 (it passes its self-test). Everything
in this project was tested with the same emulator from source on Linux.

## 3. Build the .syx yourself (instead of the shortcut)

1. Download `elekloader-<version>-macos.dmg` (0.4.0 or later) from
   <https://github.com/irpina/elekloader/releases> and install it. Or use
   the browser version, <https://irpina.github.io/elekloader/>: nothing to
   install.
2. The first time, give it the stock OS 1.44 file. **core** is built in and
   ticked: in 0.4.0 that is core-dn1 **2.0a**.
3. **+ Install from file…** -> `core-dn1-2.2-os1.44.elemod`. It is listed as
   a second **core**. **Untick the built-in core 2.0a and tick core 2.2**: a
   build links exactly one core.
4. **+ Install from file…** -> `leuclid-0.8-os1.44.elemod`, tick it.
5. Build, and save the `.syx`. Then section 2, step 3.

What is known about step 3 [D, not tried in the app]: elekloader 0.4.0's
source (`elekloader/gui.py`, `web/app.js`) lists an installed `.elemod`
whose id is `core` like any mod, next to the built-in one; a mod's
`requires: core` is met by whichever core is ticked, and when none is ticked
the loader picks the last core file by name (`core-dn1-2.2…` sorts after
`core-dn1-2.0a…`). Nothing in it stops you replacing the built-in core.
Not tested: the Mac app's or the web page's build with it; if the build
check complains, use the prebuilt `.syx`. On the command line (section 6)
the same link is `scripts/build-mod.sh`'s default and is verified.

## 4. What to try

Live Euclid does nothing until you switch a track on, so a fresh boot
looks and sounds stock.

On digiemu's panel: click a key to press it; **shift-click latches** a key
for combinations such as FUNC + TRIG (Esc releases); turn an encoder with
the mouse wheel or a drag.

### The SEQUENCER page (0.8 layout)

Open it: **hold a track key** (T1-T4, about half a second) on its own: the
**MOD MENU** opens; **1 EUCLID SEQUENCER** is selected, **YES** opens it (or
press **TRIG twice** on the TRIG page). The header shows the track (`T1`),
the section and `n/6`. A short press of T1-T4 switches the page to that
track; **NO** closes it. Every setting is on the page once:

| key | section | A | B | C | D | E | F | G | H |
|---|---|---|---|---|---|---|---|---|---|
| TRIG | EUCLID | ON | DENS | CLU | ROT | TRIG (REPL/OR/AND/XOR) | MODE (LOCK/BOOL) | LSTN | - |
| SYN1 | SHIFT REG | P.MODE (ABS/INT) | LEN | PROB | DLTA | RHO | WIN (WRAP/FOLD/CLMP) | ANCH | SEED |
| SYN2 | QUANTIZER | PTCH | SCAL | MODE (modal) | RNGE (octaves) | FIFT | KEY (shown) | KBD (shown) | - |
| FLTR | PART n | DENS | LEN | CLU | ROT | INV | LOGIC | SRC (EUC/SR) | EN |

- **FLTR again** while PART is shown steps part 1 > 2 > 3 > 4 > 1 (header
  `PART 2/4`). Each section opens on its last sub-page.
- `-` = does not apply in this MODE (and the knob does nothing): a part's
  LEN and EN only in LOCK, LOGIC only in BOOL for parts 2-4, SRC and LSTN
  only in BOOL. Part offsets show signed (`+16`, `-8`).
- **MODE is LOCK by default** (PV's habit): the four parts split the
  pattern one after another, equal weight, so ON with the defaults plays a
  plain Euclid (4 hits per 16 steps), and each part's DENS/CLU/ROT then
  shapes its own quarter. **BOOL** is 0.7's mode (every part spans the
  pattern, LOGIC combines them, LSTN picks the part heard).
- **The key**: the melody's octave is the track's **NOTE** (TRIG page,
  knob A); **SCAL KBD** (the default) follows the track's **keyboard**
  setup (KEYBOARD key: SCALE and ROOT; all 35 keyboard scales), with the
  keyboard's ROOT as the key; with a chromatic keyboard, or one of our own
  scales (CHRO MAJ HMIN MMIN PENT BLUE WHOL DIM), the NOTE is the key.
  **FIFT** (-6..+6) moves the key round the circle of fifths on top (up
  by FIFT x 7 semitones, folded into one octave). **KEY** shows the key the
  melody is in (NOTE's octave, root, FIFT included), **KBD** the keyboard's
  scale. RNGE is in octaves (1-5).
- **SEED**: a track gets its own random seed the first time it is switched
  ON (shown on SHIFT REG H), saved with the project; turning SEED sets it.
- The track's LEN is gone from the page: the pattern/track length is used.

### Things to try

1. **Play** the factory pattern (PLAY). Open the page, **ON** (A) to 1:
   track 1 plays the generated pattern (LOCK, 4 hits per 16).
2. **DENS** (B), **CLU** (C: 0 clustered at the start, 128 Euclid, 256 at
   the end), **ROT** (D). Changes are heard from the next step.
3. **FLTR**: PART 1. **FLTR** again: PART 2; **DENS** +4: only the second
   quarter of the pattern gets denser. **CLU**/**ROT** likewise per part.
4. **TRIG** key, **MODE** (F) to BOOL; **LSTN** (G) picks the part heard;
   on PART 2 set **SRC** (G) to SR: part 2 is the shift register (SHIFT
   REG: **PROB** 256 locks it, 128 changes it every loop, 0 inverts it).
5. **QUANTIZER**: **PTCH** (A) to 1: generated trigs play the register's
   melody in the track's key. Change the **NOTE** on the TRIG page: the
   melody follows. On the **KEYBOARD** page set a SCALE and ROOT: with SCAL
   KBD the melody follows them (in digiemu the KEYBOARD page did not take
   knob turns in our runs). **FIFT** transposes by
   fifths; **KEY** shows the result.
6. **TRIG** (EUCLID E): REPL (only the generated pattern), OR (the stored
   trigs too), AND (stored trigs the generator also hits), XOR. With
   RECORD (grid) on, the trig keys show what fires (half red = a stored
   trig that stays silent).
7. **P-locks**: AMP until **Euclid (3/3)**: A DENS, B CLU (offsets, every
   part together), C PART (`--` or 1-4: the part heard). Hold a trig and
   turn: only that step's gate follows the lock.
8. **Saving**: SETTINGS > PROJECT > SAVE: the page's settings and each
   track's seed are saved with the project; reload it and it plays the
   same. Projects saved with 0.6/0.7 load as they played there (BOOL,
   their seed, pentatonic); a project saved with 0.8 loads in 0.7 with
   0.7's defaults (0.7 ignores the newer block).

Stored trigs keep their own note and p-locks whenever they play (any TRIG
mode); a step that plays only because the generator hits takes the shift
register's note when PTCH is on, else the track's NOTE.

## 5. Check the build (optional)

In digiemu, **Check firmware…** -> the custom `.syx`, compared with the stock
1.44 you set up. It boots both under a stricter emulator and compares every
screen and sample; with nothing switched on, the mod should look and sound
like stock. (A read of address 0x12a in the run stage is stock 1.44's own and
is not counted against the build.)

## 6. Building the mod from this repository

Needs Python 3.9+, `m68k` binutils and gcc (ColdFire), and the stock OS
files:

```bash
scripts/fetch-refs.sh                         # elekloader, digiemu, stock OS files
TARGET=dn1 scripts/build-mod.sh live-euclid   # core 2.2: out/leuclid-0.8-os1.44.elemod, out/dn144-live-euclid.syx
TARGET=dn1 scripts/build-mod.sh live-euclid-c20   # core 2.0a fallback: out/leuclid-0.8-c20-os1.44.elemod, out/dn144c20-live-euclid-c20.syx
make test                                     # host tests (no firmware needed)
```

On a Mac the cross compiler is the hard part (Homebrew has no stock
ColdFire gcc); building in a Linux VM or container is the easy way.

## Known limits

- Saved with the project only on core 2.2 builds (0.6-0.8); the c20
  fallback forgets them at power-off.
- Three lockable values only (DENS, CLU, PART): the Digitone has just
  three free Sound parameter slots (docs/findings/plocks.md).
- Synth tracks 1-4 only; MIDI tracks are untouched.
- MUTATE and VIEW are placeholders. The parts UX may still change (PV:
  a PRTS split knob and a part map).
- The keyboard's TRANSP and CHORD do not apply to generated notes.
- Not yet tried on a real Digitone. Recovery there: hold FUNC while powering
  on for the startup menu, then send the stock .syx.
