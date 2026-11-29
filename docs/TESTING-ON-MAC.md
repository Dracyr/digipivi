# Trying the PV sequencer mods on a Mac (before the Digitone)

Everything here stays on the Mac: nothing is flashed. You need an Apple
silicon Mac (M1 or later) and the stock Digitone OS file.

**Note (2026-10-15):** section 4 covers pveuclid and pvturing only; pvpunch and pvperform:
docs/findings/punch.md, perform.md.

## 1. The files

| file | what | where from |
|---|---|---|
| `Digitone_and_Digitone_Keys_OS1.44.syx` | stock OS 1.44 (sha256 `d4f200d0…9c659`) | elektron.se, Digitone support downloads |
| `dn144-pv-0.12.syx` | **the easy way**: stock 1.44 + core-dn1 5.4-pv1 + seq-events + the five mods 0.12, already built (`make release`) | sent with this guide |
| `pvbase-0.12.elemod`, `pveuclid-0.12.elemod`, `pvturing-0.12.elemod`, `pvpunch-0.12.elemod`, `pvperform-0.12.elemod` | the mods, for OS 1.44 (need core-dn1 5.4-pv1 and seq-events; the other four each need pvbase, not each other) | sent with this guide (or built: section 6) |
| `core-dn1-5.4-pv1-os1.44.elemod`, `seq-events-0.1-os1.44.elemod` | core-dn1 5.4-pv1 (our fork of elekloader's 5.4: two calls more, so pvbase can open the Mod Menu) and seq-events 0.1 for OS 1.44 (`out/core-5.4-pv1-os1.44.elemod`, renamed; `out/seq-events-0.1-os1.44.elemod`, elekloader ec10b58) | sent with this guide |

The mods:

- **pvbase**: what the others share. On its own it changes nothing (and
  adds no Mod Menu entry).
- **pveuclid** (EUCLID SEQ in the Mod Menu): a live Euclidean rhythm per synth track.
- **pvturing** (TURING MACHINE): a live shift register per track and a
  melody from it in the track's key.
- **pvpunch** (PUNCH FX): 16 performance effects on the trig keys.
- **pvperform** (PERFORM): 8 macros and 16 scenes over the synth tracks'
  sound parameters and the FX.

**Why the core matters.** The mods are built for **core-dn1 5.4-pv1**, our
fork of elekloader's core-dn1 5.4 (project data, the Mod Menu's grid, the
firmware's locations as exports; and two calls more, so pvbase can open the
Mod Menu with FUNC+TRIG) and **seq-events** (the step fire as events).
elekloader 0.4.0 (the current release, Mac app and web) has core-dn1 2.0a
built in, and the mods do not link on it, nor on a plain 5.4. Use the
prebuilt `dn144-pv-0.12.syx` (recommended: go to section 2), or elekloader
with core 5.4-pv1 and seq-events installed from file (section 3).

Check the files against these sha256 before using them (`shasum -a 256
<file>` on the Mac):

```
1e457aae5cca27e8f745f244bcca3a55ae35b174b0a8c6fdb51760668cd81607  pvbase-0.12.elemod
f4bb369a3cca5d685a01eea8ef154d0006cb931b6ffbd439ffe0b9d6958cc382  pvturing-0.12.elemod
1edfa3b249d23997705daa0314a3c001aedb6e5910d1c1dd2f9e399e38b277a2  pveuclid-0.12.elemod
e5e24dc1eb88b4f03cb0704b73987e305d9bf0a7f1231791c1e92a8d29e80be0  pvpunch-0.12.elemod
e05fcab72bb478e358d7dabd07177ceb579318d712f89bc8ed4da05e0be77fe1  pvperform-0.12.elemod
ac1fb705b7d5ff75be9b2b93908a58cea7ed83efa6042062cb74340e5bd35097  dn144-pv-0.12.syx
79b6b941eaf1b48d1b26b0cd02cccb6a602a398240ff61abb86b0b40740dd4af  core-dn1-5.4-pv1-os1.44.elemod (out/core-5.4-pv1-os1.44.elemod, renamed)
bc94d500a81df894a99583d9271300d2e6eaf6103a817e7d9950d2aad7c53b68  seq-events-0.1-os1.44.elemod
```

## 2. digiemu (the emulator)

1. Download `digiemu-macos-arm64-<version>.dmg` (0.3.0 or later) from
   <https://github.com/irpina/digiemu/releases>, open it, drag **digiemu**
   to Applications. It is signed and notarized; macOS asks once whether to
   open it.
2. **Add firmware** -> the stock `Digitone_and_Digitone_Keys_OS1.44.syx`.
   Setup takes about a minute. This is your reference.
3. **Add firmware** -> the custom `.syx` (from section 1 or 3). digiemu
   calls it an *untested release* (it is a custom build): confirm to set it
   up anyway.
4. Select it and **Play**.

On digiemu's panel: click a key to press it; **shift-click latches** a key
for combinations such as FUNC + a knob (Esc releases); turn an encoder with
the mouse wheel or a drag. Turn one detent at a time: a fast spin of many
detents loses some in the firmware's own encoder handling.

## 3. Build the .syx yourself (instead of the shortcut)

1. Download `elekloader-<version>-macos.dmg` (0.4.0 or later) from
   <https://github.com/irpina/elekloader/releases> and install it, or use
   the browser version, <https://irpina.github.io/elekloader/>.
2. The first time, give it the stock OS 1.44 file. **core** is built in and
   ticked: in 0.4.0 that is core-dn1 2.0a.
3. **+ Install from file…** -> `core-dn1-5.4-pv1-os1.44.elemod`. It is listed as
   a second **core**. **Untick the built-in core 2.0a and tick core 5.4-pv1**: a
   build links exactly one core. Then `seq-events-0.1-os1.44.elemod`; tick it.
4. **+ Install from file…** -> each of the five `*-0.12.elemod`; tick pvbase
   and any of the others.
5. Build, and save the `.syx`. Then section 2, step 3.

[D, not tried in the app] elekloader 0.4.0 lists an installed core like any
mod, next to the built-in one, and a mod's `requires: core` is met by
whichever core is ticked. If the build check complains, use the prebuilt
`.syx`; on the command line (section 6) the same link is verified.

## 4. What to try

The mods do nothing until you switch something on, so a fresh boot looks
and sounds stock.

### The SEQUENCER page

Open it: **FUNC+TRIG twice** (hold FUNC, press TRIG: the stock SOUND menu; again: over it) — the
**MOD MENU**, a grid of icons, shows **1 EUCLID SEQ** and **2 TURING MACHINE**
(the arrows move, **YES** or the trig key with the tile's number opens; EUCLID SEQ
opens the page on EUCLID, TURING MACHINE on SHIFT REG). The top shows
the track (`T1`, boxed) and the section's name on a white bar, as the
stock pages do. The section keys are lit while the page is open: the open one
green, the others the mods provide blue. A short press of T1-T4 switches
the page to that track; **NO** closes it; any other key (AMP, LFO, KEYBOARD,
GLOBAL, TEMPO, PTN, ...), and any key with FUNC held (FUNC+PAGE: the length),
closes it and does its own job. PLAY, STOP, RECORD, FUNC, PAGE and the trig
keys (placing trigs in grid recording) work with the page open.

| key | section | A | B | C | D | E | F | G | H |
|---|---|---|---|---|---|---|---|---|---|
| TRIG | EUCLID | EUCL (on/off) | DENS | CLUS | MODE | split 1 CLUS | split 2 CLUS | split 3 CLUS | split 4 CLUS |
| SYN1 | SPLIT n (LAYER n in BOOL) | DENS | LEN | CLUS | ROT | INV | LOGIC | SRC | - |
| SYN2 | SHIFT REG | PTCH (OFF/ABS/WALK/ABS+/WALK+) | LEN | PROB | SPRD (ladder) | WIN | RNGE (octaves) | SEED | DIR (ladder) |

EUCLID and SPLIT come with pveuclid, SHIFT REG with pvturing;
the keys stay put when only one is installed (the others are then the
stock pages' keys). A turned knob shows its full name and value in the
title bar for ~4 s, as a stock parameter does (`Density Split 2=10/32`).

- **EUCLID**: **DENS** shows the hits in a loop (`16/64`) and moves one
  pulse per detent (in SPLT1, the default; in SPLT2-4 the splits move together); a push
  without turning puts it back to 4/16, every split's offset too. Push a
  knob while turning: 4x. **CLUS** is a slider: start cluster, Euclid in
  the middle, end cluster; a push without turning puts it back to Euclid,
  every split's offset too. **MODE**: SPLT1-4 (the loop in 1-4 splits one
  after another) or BOOL1-4 (1-4 layers chained by their LOGIC, the last
  heard). **E-H** turn split 1-4's CLUS (FUNC held: its DENS); a push
  without turning resets both. The pattern below shows the loop (SPLT: the
  splits' bounds; BOOL: a row per layer) and the playhead.
- **SPLIT n** (SYN1, again: the next in play; **LAYER n** in BOOL): what it
  changes from the main values. DENS: the pulses its offset adds (`+2`);
  LEN (SPLT): steps over an even share and its length (`+8(24)`), the next
  length every 3 detents; CLUS: the slider with the main clustering hollow
  and the split's solid; ROT, INV, LOGIC (BOOL, layers 2-4), SRC (BOOL:
  EUC, SR with pvturing, TRK = the track's own trigs). `-` = does not apply
  in this MODE (the knob does nothing).
- **Freeze**: hold FUNC while turning EUCL off: FREEZE TO TRIGS? **YES**
  writes the loop (and its melody) into the track's trigs; EUCL and PTCH
  go OFF, so the trigs play as frozen.
- **SHIFT REG**: the register's bits (newest left) move a step per step
  played. LEN, PROB (256 locked, 128 random, 0 inverting), SEED (taken at
  the first use, saved). Hold **PROB's push** (C): KILL, 0s enter.
  **PTCH**: **ABS**, the register's bits are the note; **WALK**, they move
  it by intervals (**SPRD** how far, 0 mostly holds, 16 mostly leaps ±4;
  **DIR** which way, −8…+8, the share of moves going up; WIN at the range's
  edges), back to the centre as the pattern restarts (normal mode: every
  loop; per-track mode: at the master length; INF: never). With EUCL on the
  generated trigs play the melody, the track's own keep theirs; with EUCL
  off every trig plays it. **ABS+**, **WALK+**: every trig, EUCL or not.
  The key is the track's keyboard setup (KEYBOARD: SCALE and ROOT; the
  factory project's is chromatic), the octave the track's NOTE (TRIG page,
  knob A); **RNGE** the range in octaves. The right-hand column (D and H,
  SPRD and DIR) is a ladder: the intervals −4…+4, +4 at the top, each bar
  its chance; while WALK plays, a mark beside a rung shows the move the
  last step took, and with WIN CLMP the moves the range's edge holds back
  are hollow. Turning D or H shows its value in the title bar.
- **Trig keys** (RECORD, grid): a generated trig is blue, a stored one red,
  a stored trig that stays silent half red.

### Things to try

1. **Play** the factory pattern. FUNC+TRIG twice, YES: **EUCL** (A) on: track 1
   plays the generated pattern.
2. **DENS** a detent at a time, **CLUS**, **MODE** to SPLT2.
3. **SYN1**: SPLIT 1, again: SPLIT 2 (in SPLT2+): its DENS, LEN, ROT.
4. **MODE** BOOL2, LAYER 2 (SYN1 twice) **SRC** SR: layer 2 reads the shift register (SHIFT
   REG: PROB 256 keeps it, 128 changes it, 0 inverts).
5. **SHIFT REG** (SYN2) PTCH WALK: the melody; change the NOTE on the TRIG page or
   the keyboard's SCALE/ROOT: it follows.
6. Without EUCL: SHIFT REG (SYN2) **PTCH WALK** on a pattern of your own: its trigs
   play the register's melody.
7. **Freeze** a loop you like (FUNC + EUCL off, YES).
8. **Saving**: SETTINGS > PROJECT > SAVE, reload: the settings and seeds
   come back (blocks PVEU, PVTU, PVPU and PVPF in the project; a 0.11 PVEU loads with
   0.11's defaults, SPLT4; an older PVTU is not read, nor leuclid 0.6-0.9's
   saves).

A stored trig keeps its own locks whenever it plays, and its own note with
PTCH OFF, or ABS/WALK under EUCL; a step that plays only because the rhythm
hits takes the register's note with PTCH on, else the track's NOTE. The arpeggiator plays
generated trigs like stored ones.

## 5. Check the build (optional)

In digiemu, **Check firmware…** -> the custom `.syx`, compared with the stock
1.44 you set up. With nothing switched on, the mods should look and sound
like stock (verified for pvbase alone, note for note). A read of address
0x12a in the run stage is stock 1.44's own and is not counted against the
build.

## 6. Building from this repository

Needs Python 3.9+, the ColdFire cross compiler (devenv on a Mac), and the
stock OS files:

```bash
scripts/fetch-refs.sh   # elekloader, digiemu, stock OS files, core 4.0, seq-events
make release            # out/dn144-pv-0.12.syx and the five .elemod files, sha256 printed
make test               # host tests (no firmware needed)
make emu                # the emulator suite on the release image
```

## Known limits

- Synth tracks 1-4 only; MIDI tracks are untouched.
- No p-locks of the generator's values (dropped in leuclid 0.9).
- The keyboard's TRANSP and CHORD do not apply to the register's notes.
- Settings are per project, not per pattern (planned: docs/plans/split.md).
- Not yet tried on a real Digitone. Recovery there: hold FUNC while powering
  on for the startup menu, then send the stock .syx.
